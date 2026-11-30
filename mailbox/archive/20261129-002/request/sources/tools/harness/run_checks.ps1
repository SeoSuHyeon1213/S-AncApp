<#
  ANC Lab 자동 검사 실행기.
  C++ 측정 회귀 테스트, JVM 기록 회귀 테스트, Python FxLMS 시뮬레이션을 실행하고
  (선택) Debug APK 빌드와 16KB ELF/ZIP 정렬 검사를 한다.
  결과: build\harness\checks\<시각>\ 에 검사별 .log 와 checks.json.
  GPT 검수 시 원본 근거로 쓰이므로 로그를 편집하지 않는다.

  사용: powershell -ExecutionPolicy Bypass -File tools\harness\run_checks.ps1 [-Apk] [-Only cpp,jvm,sim]
#>
param(
    [switch]$Apk,
    [string[]]$Only = @(),
    [string]$JavaHome = "$env:USERPROFILE\.jdks\jbr-21.0.11",
    [string]$Sdk = "$env:LOCALAPPDATA\Android\Sdk",
    [string]$OutDir = ''
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
if (-not $OutDir) { $OutDir = Join-Path $root ('build\harness\checks\' + (Get-Date -Format 'yyyyMMdd-HHmmss')) }
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$utf8 = New-Object System.Text.UTF8Encoding $false

function Write-Utf8([string]$Path, [string]$Text) { [System.IO.File]::WriteAllText($Path, $Text, $utf8) }

# cmd 배치 파일로 실행해 표준출력/표준오류를 한 로그로 받고 종료 코드를 돌려준다.
function Invoke-Logged([string]$Name, [string[]]$Lines) {
    $cmdFile = Join-Path $OutDir "$Name.cmd"
    $log = Join-Path $OutDir "$Name.log"
    $body = @('@echo off', "call :main > `"$log`" 2>&1", 'exit /b %ERRORLEVEL%', ':main') + $Lines
    [System.IO.File]::WriteAllLines($cmdFile, $body, [System.Text.Encoding]::Default)
    $start = Get-Date
    & cmd.exe /d /c "`"$cmdFile`""
    $code = $LASTEXITCODE
    [pscustomobject]@{ code = $code; log = $log; seconds = [math]::Round(((Get-Date) - $start).TotalSeconds, 1) }
}

function Get-LogText([string]$Path) { if (Test-Path $Path) { [System.IO.File]::ReadAllText($Path, [System.Text.Encoding]::Default) } else { '' } }

function New-Result($Name, $Run, [string]$Note = '') {
    $text = Get-LogText $Run.log
    $pass = ([regex]::Matches($text, '(?m)^PASS:')).Count
    $fail = ([regex]::Matches($text, '(?m)^FAIL:')).Count
    $status = if ($Run.code -eq 0 -and $fail -eq 0) { 'pass' } else { 'fail' }
    [ordered]@{ name = $Name; status = $status; exit_code = $Run.code; passed = $pass; failed = $fail
                seconds = $Run.seconds; log = (Split-Path $Run.log -Leaf); note = $Note }
}
function Skip-Result($Name, [string]$Note) {
    [ordered]@{ name = $Name; status = 'skipped'; exit_code = $null; passed = 0; failed = 0; seconds = 0; log = $null; note = $Note }
}
function Want([string]$Key) { ($Only.Count -eq 0) -or ($Only -contains $Key) }

# 요청한 검사 목록: 이 중 하나라도 없거나 pass가 아니면 전체 fail (skipped·누락도 통과로 치지 않는다).
$required = @()
if (Want 'cpp') { $required += 'cpp_measurement_tests' }
if (Want 'jvm') { $required += 'jvm_recording_tests' }
if (Want 'sim') { $required += 'fxlms_sim' }
if ($Apk) { $required += @('apk_debug_build', 'apk_16kb_alignment') }
if ($required.Count -eq 0) { throw 'no checks requested' }

# 검사 시작·종료 시점의 작업본 지문. 검사 도중 소스가 바뀌면 전체 fail.
. (Join-Path $PSScriptRoot 'fingerprint.ps1')
$fpStart = Get-WorkTreeFingerprint $root

$results = @()

# 1. C++ 측정 회귀 테스트 (MSVC). Android SDK의 CMake 3.22는 VS 18 생성기를 몰라 cl을 직접 호출한다.
if (Want 'cpp') {
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    $vs = if (Test-Path $vswhere) { & $vswhere -latest -products * -property installationPath } else { $null }
    $vcvars = if ($vs) { Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat' } else { $null }
    if (-not $vcvars -or -not (Test-Path $vcvars)) {
        $results += Skip-Result 'cpp_measurement_tests' 'MSVC vcvars64.bat not found'
    } else {
        $obj = Join-Path $OutDir 'cpp_obj'; New-Item -ItemType Directory -Force -Path $obj | Out-Null
        $exe = Join-Path $OutDir 'measurement_tests.exe'
        $t = "$root\tools\measurement_tests"; $c = "$root\app\src\main\cpp"
        $run = Invoke-Logged 'cpp_measurement_tests' @(
            "call `"$vcvars`" >nul",
            'if errorlevel 1 exit /b 90',
            "cl /nologo /EHsc /std:c++17 /utf-8 /O2 /W3 /I`"$c`" /Fo`"$obj\\`" /Fe`"$exe`" `"$t\main.cpp`" `"$t\p0_tests.cpp`" `"$t\read_guard_tests.cpp`" `"$c\AncProcessor.cpp`" `"$c\AdaptiveFilter.cpp`"",
            'if errorlevel 1 exit /b 91',
            "`"$exe`"")
        $note = switch ($run.code) { 90 { 'vcvars failed' } 91 { 'compile failed' } default { 'synthetic-signal tests; not an acoustic test' } }
        $results += New-Result 'cpp_measurement_tests' $run $note
    }
}

# 2. JVM 기록·CSV 회귀 테스트
if (Want 'jvm') {
    if (-not (Test-Path (Join-Path $JavaHome 'bin\java.exe'))) {
        $results += Skip-Result 'jvm_recording_tests' "java.exe not found under $JavaHome"
    } else {
        $run = Invoke-Logged 'jvm_recording_tests' @(
            "powershell -NoProfile -ExecutionPolicy Bypass -File `"$root\tools\recording_tests\run.ps1`" -JavaHome `"$JavaHome`"")
        $results += New-Result 'jvm_recording_tests' $run 'JVM only; Android file picker needs device test'
    }
}

# 3. Python FxLMS 시뮬레이션 (단정문 없음: 수치를 검수자가 확인)
if (Want 'sim') {
    $py = Join-Path $root '.venv\Scripts\python.exe'
    if (-not (Test-Path $py)) {
        $results += Skip-Result 'fxlms_sim' '.venv python not found'
    } else {
        $run = Invoke-Logged 'fxlms_sim' @("`"$py`" -I `"$root\tools\fxlms_sim.py`"")
        $r = New-Result 'fxlms_sim' $run 'no assertions; ideal linear path + periodic tones; reviewer checks printed dB values'
        if ($r.status -eq 'pass' -and (Get-LogText $run.log) -match 'diverged') { $r.status = 'fail'; $r.note = 'simulation diverged' }
        $results += $r
    }
}

# 4. (선택) Debug APK 빌드 + 16KB 정렬 검사
if ($Apk) {
    $gradle = Get-ChildItem "$env:USERPROFILE\.gradle\wrapper\dists\gradle-8.14.6-bin" -Recurse -Filter gradle.bat -ErrorAction SilentlyContinue |
        Select-Object -First 1 -ExpandProperty FullName
    if (-not $gradle) {
        $results += Skip-Result 'apk_debug_build' 'Gradle 8.14.6 distribution not found; build in Android Studio'
    } else {
        $run = Invoke-Logged 'apk_debug_build' @(
            "set `"JAVA_HOME=$JavaHome`"",
            "call `"$gradle`" -p `"$root`" --console=plain assembleDebug")
        $results += New-Result 'apk_debug_build' $run 'Debug APK for device testing only'
        $apkPath = Join-Path $root 'app\build\outputs\apk\debug\app-debug.apk'
        if ($run.code -eq 0 -and (Test-Path $apkPath)) {
            $hash = (Get-FileHash $apkPath -Algorithm SHA256).Hash
            $zipalign = Get-ChildItem "$Sdk\build-tools" -Recurse -Filter zipalign.exe | Sort-Object FullName -Descending | Select-Object -First 1 -ExpandProperty FullName
            $readelf = Get-ChildItem "$Sdk\ndk" -Recurse -Filter llvm-readelf.exe -ErrorAction SilentlyContinue | Sort-Object FullName -Descending | Select-Object -First 1 -ExpandProperty FullName
            $alignLog = Join-Path $OutDir 'apk_alignment.log'
            $lines = New-Object System.Collections.Generic.List[string]
            $ok = $true
            $lines.Add("APK: $apkPath"); $lines.Add("SHA-256: $hash")
            if ($zipalign) {
                $null = & $zipalign -c -P 16 4 $apkPath
                $lines.Add("zipalign -c -P 16 4 exit=$LASTEXITCODE"); if ($LASTEXITCODE -ne 0) { $ok = $false }
            } else { $lines.Add('zipalign not found'); $ok = $false }
            if ($readelf) {
                Add-Type -AssemblyName System.IO.Compression.FileSystem
                $tmp = Join-Path $OutDir 'apk_libs'; New-Item -ItemType Directory -Force -Path $tmp | Out-Null
                $zip = [System.IO.Compression.ZipFile]::OpenRead($apkPath)
                try {
                    # 16 KB 페이지 요건은 64비트 ABI에만 적용된다. 32비트 라이브러리는 범위 밖임을 로그에 명시한다.
                    $lines.Add('ELF 16KB LOAD check scope: 64-bit ABIs (arm64-v8a, x86_64) only; 32-bit ABIs listed as INFO, not checked')
                    foreach ($e in $zip.Entries | Where-Object { $_.FullName -match '^lib/(armeabi-v7a|x86)/.+\.so$' }) { $lines.Add("$($e.FullName) INFO 32-bit, out of 16KB scope") }
                    $elf64 = @($zip.Entries | Where-Object { $_.FullName -match '^lib/(arm64-v8a|x86_64)/.+\.so$' })
                    if ($elf64.Count -eq 0) { $lines.Add('no 64-bit native libraries found in APK'); $ok = $false }
                    foreach ($e in $elf64) {
                        $dest = Join-Path $tmp ($e.FullName -replace '/', '_')
                        [System.IO.Compression.ZipFileExtensions]::ExtractToFile($e, $dest, $true)
                        $elfOut = & $readelf -lW $dest
                        $elfCode = $LASTEXITCODE
                        $aligns = @($elfOut | Where-Object { $_ -match '^\s*LOAD\s' } | ForEach-Object { ($_ -split '\s+')[-1] })
                        $bad = @($aligns | Where-Object { $_ -notmatch '^0x[0-9a-fA-F]+$' -or [Convert]::ToInt64($_, 16) -lt 0x4000 })
                        $pass = ($elfCode -eq 0) -and ($aligns.Count -gt 0) -and ($bad.Count -eq 0)
                        $lines.Add("$($e.FullName) readelf_exit=$elfCode LOAD align=[$($aligns -join ',')] " + $(if ($pass) { 'PASS' } else { 'FAIL' }))
                        if (-not $pass) { $ok = $false }
                    }
                } finally { $zip.Dispose() }
            } else { $lines.Add('llvm-readelf not found'); $ok = $false }
            Write-Utf8 $alignLog (($lines -join "`r`n") + "`r`n")
            $results += [ordered]@{ name = 'apk_16kb_alignment'; status = $(if ($ok) { 'pass' } else { 'fail' }); exit_code = $(if ($ok) { 0 } else { 1 })
                                    passed = 0; failed = 0; seconds = 0; log = 'apk_alignment.log'; note = "apk sha256 $hash" }
        }
    }
} else {
    $results += Skip-Result 'apk_debug_build' 'not requested (use -Apk)'
}

$fpEnd = Get-WorkTreeFingerprint $root
$commit = (& git -C $root rev-parse HEAD)
$dirty = @(& git -C $root status --porcelain).Count
$reasons = @()
foreach ($name in $required) {
    $r = @($results | Where-Object { $_.name -eq $name })
    if ($r.Count -eq 0) { $reasons += "$name missing (requested but produced no result)" }
    elseif ($r[0].status -ne 'pass') { $reasons += "$name $($r[0].status)" }
}
foreach ($r in $results) { if ($r.status -eq 'fail' -and $required -notcontains $r.name) { $reasons += "$($r.name) fail" } }
if ($fpStart -ne $fpEnd) { $reasons += 'work tree changed during checks (fingerprint start != end)' }
$summary = [ordered]@{
    created_at = (Get-Date).ToString('yyyy-MM-ddTHH:mm:sszzz')
    commit = $commit; uncommitted_paths = $dirty
    fingerprint_start = $fpStart; fingerprint_end = $fpEnd
    required = $required
    overall = $(if ($reasons.Count) { 'fail' } else { 'pass' })
    overall_reasons = $reasons
    checks = $results
}
Write-Utf8 (Join-Path $OutDir 'checks.json') ($summary | ConvertTo-Json -Depth 5)

foreach ($r in $results) { '{0,-24} {1,-8} exit={2} pass={3} fail={4} {5}' -f $r.name, $r.status, $r.exit_code, $r.passed, $r.failed, $r.note }
foreach ($x in $reasons) { "reason:  $x" }
"fingerprint: $fpEnd"
"overall: $($summary.overall)"
"output:  $OutDir"
if ($summary.overall -ne 'pass') { exit 1 }
