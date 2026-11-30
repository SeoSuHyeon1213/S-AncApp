<#
  GPT 검수 요청을 우편함에 만든다.
  1) 생성: new_request.ps1 -Title "제목" [-Checks <checks 폴더>] [-Sources a.cpp,b.kt] [-Data a.csv] [-Supersedes 20261129-001]
     → mailbox\requests\<번호>\ 에 request.md(빈칸 포함), changes.diff, checks.json, logs\, sources\, fingerprint.json, data\ 를 만든다.
     - 현재 작업본 지문이 checks.json의 검사 종료 지문과 다르면 거부한다(검사한 소스와 검수할 소스가 다름). -AllowStale 로만 우회하며 request.md에 표시된다.
     - sources\ 에는 변경·추가된 파일과 -Sources 로 지정한 파일의 전체 내용을 원래 경로대로 넣는다(저장소를 못 보는 검수자용).
  2) request.md의 TODO 빈칸을 채운다.
  3) 확정: new_request.ps1 -Finalize -Job <번호>
     → TODO가 없고 작업본 지문이 생성 시점과 같은지 확인한 뒤 마지막으로 ready.json 을 만든다(이후 수정 금지).
#>
param(
    [string]$Title = '',
    [string]$Checks = '',
    [string[]]$Sources = @(),
    [string[]]$Data = @(),
    [string]$Supersedes = '',
    [switch]$AllowStale,
    [switch]$Finalize,
    [string]$Job = '',
    [string]$Mailbox = ''
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
if (-not $Mailbox) { $Mailbox = Join-Path $root 'mailbox' }
$utf8 = New-Object System.Text.UTF8Encoding $false
function Write-Utf8([string]$Path, [string]$Text) { [System.IO.File]::WriteAllText($Path, $Text, $utf8) }
function Read-Utf8([string]$Path) { [System.IO.File]::ReadAllText($Path, $utf8) }
. (Join-Path $PSScriptRoot 'fingerprint.ps1')
foreach ($d in 'requests', 'reviews', 'responses', 'archive') { New-Item -ItemType Directory -Force -Path (Join-Path $Mailbox $d) | Out-Null }

if ($Finalize) {
    if (-not $Job) { throw '-Finalize requires -Job <id>' }
    $dir = Join-Path $Mailbox "requests\$Job"
    $req = Join-Path $dir 'request.md'
    if (-not (Test-Path $req)) { throw "request not found: $req" }
    if (Test-Path (Join-Path $dir 'ready.json')) { throw "already finalized: $Job" }
    $todo = @(Select-String -Path $req -Pattern 'TODO' -SimpleMatch)
    if ($todo.Count) { $todo | ForEach-Object { "line $($_.LineNumber): $($_.Line.Trim())" }; throw "fill or remove TODO markers in request.md first ($($todo.Count) left)" }
    $fpFile = Join-Path $dir 'fingerprint.json'
    if (-not (Test-Path $fpFile)) { throw "fingerprint.json missing in $dir" }
    $fp = Read-Utf8 $fpFile | ConvertFrom-Json
    $now = Get-WorkTreeFingerprint $root
    if ($now -ne $fp.request_fingerprint) { throw "work tree changed since the request was created ($($fp.request_fingerprint) -> $now). Re-run checks and create a new request." }
    $files = Get-ChildItem $dir -Recurse -File | Where-Object { $_.Name -ne 'ready.json' } | ForEach-Object {
        [ordered]@{ path = $_.FullName.Substring($dir.Length + 1).Replace('\', '/'); sha256 = (Get-FileHash $_.FullName -Algorithm SHA256).Hash }
    }
    $ready = [ordered]@{ job = $Job; ready_at = (Get-Date).ToString('yyyy-MM-ddTHH:mm:sszzz'); from = 'claude'; fingerprint = $now; files = @($files) }
    $tmp = Join-Path $dir 'ready.json.tmp'
    Write-Utf8 $tmp ($ready | ConvertTo-Json -Depth 4)
    Move-Item $tmp (Join-Path $dir 'ready.json')
    "ready: $dir"
    exit 0
}

if (-not $Title) { throw '-Title is required' }

# 자동 검사 결과 (기본: 가장 최근 run_checks 결과). 작업본 지문이 맞아야만 쓴다.
if (-not $Checks) {
    $Checks = Get-ChildItem (Join-Path $root 'build\harness\checks') -Directory -ErrorAction SilentlyContinue |
        Sort-Object Name -Descending | Select-Object -First 1 -ExpandProperty FullName
}
$fpNow = Get-WorkTreeFingerprint $root
$cj = $null
if ($Checks -and (Test-Path (Join-Path $Checks 'checks.json'))) { $cj = Read-Utf8 (Join-Path $Checks 'checks.json') | ConvertFrom-Json }
$checksFp = if ($cj -and $cj.fingerprint_end) { $cj.fingerprint_end } else { $null }
$stale = ($null -eq $checksFp) -or ($checksFp -ne $fpNow)
if ($cj -and $stale -and -not $AllowStale) {
    throw "checks in '$Checks' were not run on the current work tree (checks: $checksFp, now: $fpNow). Re-run run_checks.ps1 or pass -AllowStale."
}

# 작업 번호: 오늘 날짜 + 우편함 전체(requests/reviews/archive)에서 쓰지 않은 다음 번호
$today = Get-Date -Format 'yyyyMMdd'
$used = Get-ChildItem $Mailbox -Recurse -Directory -ErrorAction SilentlyContinue | Where-Object { $_.Name -match "^$today-(\d{3})$" } |
    ForEach-Object { [int]$Matches[1] }
$next = 1 + [int](@($used) + 0 | Measure-Object -Maximum).Maximum
$Job = '{0}-{1:D3}' -f $today, $next
$dir = Join-Path $Mailbox "requests\$Job"
New-Item -ItemType Directory -Force -Path (Join-Path $dir 'logs') | Out-Null

# 변경 diff: 추적 파일 diff + 미추적 텍스트 파일 diff (우편함 제외)
$diff = New-Object System.Text.StringBuilder
[void]$diff.AppendLine('### git status --short'); (& git -C $root status --short) | ForEach-Object { [void]$diff.AppendLine($_) }
[void]$diff.AppendLine(''); [void]$diff.AppendLine('### git diff HEAD')
(& git -C $root -c core.quotepath=false diff HEAD) | ForEach-Object { [void]$diff.AppendLine($_) }
$untracked = @(& git -C $root -c core.quotepath=false ls-files --others --exclude-standard) | Where-Object { $_ -notmatch '^mailbox/' }
foreach ($u in $untracked) {
    $full = Join-Path $root $u
    if ((Get-Item $full).Length -gt 200KB) { [void]$diff.AppendLine("### untracked (too large, skipped): $u"); continue }
    [void]$diff.AppendLine(''); [void]$diff.AppendLine("### untracked: $u")
    (& git -C $root diff --no-index -- /dev/null $u) | ForEach-Object { [void]$diff.AppendLine($_) }
}
Write-Utf8 (Join-Path $dir 'changes.diff') $diff.ToString()

# 전체 소스: 변경·추가된 파일 + -Sources 로 지정한 파일 (원래 경로 유지)
$changed = @(& git -C $root -c core.quotepath=false diff HEAD --name-only) + $untracked | Where-Object { $_ -and $_ -notmatch '^mailbox/' }
# powershell -File 로 호출하면 "a,b" 가 문자열 하나로 들어오므로 쉼표로 나눈다.
$extra = @($Sources | ForEach-Object { $_ -split ',' } | ForEach-Object { $_.Trim().Replace('\', '/') } | Where-Object { $_ })
$wanted = @($changed) + $extra | Sort-Object -Unique
$sourceLines = @()
foreach ($p in $wanted) {
    $full = Join-Path $root $p
    if (-not (Test-Path -LiteralPath $full -PathType Leaf)) { $sourceLines += "- ``$p`` (없음 — 삭제됐거나 경로 오류)"; continue }
    if ((Get-Item -LiteralPath $full).Length -gt 500KB) { $sourceLines += "- ``$p`` (500KB 초과, 생략)"; continue }
    $dest = Join-Path $dir ('sources\' + $p.Replace('/', '\'))
    New-Item -ItemType Directory -Force -Path (Split-Path $dest) | Out-Null
    Copy-Item -LiteralPath $full $dest
    $sourceLines += "- ``sources/$p``"
}

$checksText = '자동 검사 결과 없음 — run_checks.ps1을 실행하지 않았다.'
if ($cj) {
    Get-ChildItem $Checks -File -Filter *.log | Copy-Item -Destination (Join-Path $dir 'logs')
    Copy-Item (Join-Path $Checks 'checks.json') $dir
    $rows = @("검사 시각 $($cj.created_at), 커밋 $($cj.commit), 미커밋 경로 $($cj.uncommitted_paths)개, 전체 **$($cj.overall)**", '')
    if ($cj.overall_reasons) { $rows += @('전체 fail 사유: ' + (@($cj.overall_reasons) -join '; '), '') }
    $rows += @('| 검사 | 상태 | 종료 코드 | PASS | FAIL | 로그 | 비고 |', '|---|---|---|---|---|---|---|')
    foreach ($c in $cj.checks) { $rows += "| $($c.name) | $($c.status) | $($c.exit_code) | $($c.passed) | $($c.failed) | $($c.log) | $($c.note) |" }
    $checksText = $rows -join "`n"
}
$fpText = "작업본 지문 ``$fpNow`` — 검사 종료 지문 ``$checksFp`` → " +
    $(if (-not $cj) { '검사 결과 없음' } elseif ($stale) { '**불일치(-AllowStale): 검사 결과가 검수 대상 소스와 다를 수 있다**' } else { '일치' })
Write-Utf8 (Join-Path $dir 'fingerprint.json') ([ordered]@{ request_fingerprint = $fpNow; checks_fingerprint_start = $(if ($cj) { $cj.fingerprint_start } else { $null })
    checks_fingerprint_end = $checksFp; match = (-not $stale); checks_dir = $Checks } | ConvertTo-Json)

# 실기기 데이터
$dataText = '해당 없음'
if ($Data.Count) {
    New-Item -ItemType Directory -Force -Path (Join-Path $dir 'data') | Out-Null
    $names = foreach ($f in @($Data | ForEach-Object { $_ -split ',' } | Where-Object { $_ })) { Copy-Item $f (Join-Path $dir 'data'); '- `data/' + (Split-Path $f -Leaf) + '`' }
    $dataText = $names -join "`n"
}

$files = @(& git -C $root -c core.quotepath=false status --porcelain) | Where-Object { $_ -notmatch ' mailbox/' } | ForEach-Object { '- `' + $_.Substring(3) + '` (' + $_.Substring(0, 2).Trim() + ')' }
$gradleText = Read-Utf8 (Join-Path $root 'app\build.gradle.kts')
$version = if ($gradleText -match 'versionName\s*=\s*"([^"]+)"') { $Matches[1] } else { '?' }
$code = if ($gradleText -match 'versionCode\s*=\s*(\d+)') { $Matches[1] } else { '?' }

$text = Read-Utf8 (Join-Path $PSScriptRoot 'request_template.md')
$map = [ordered]@{
    '{{JOB}}' = $Job; '{{TITLE}}' = $Title; '{{CREATED}}' = (Get-Date).ToString('yyyy-MM-ddTHH:mm:sszzz')
    '{{COMMIT}}' = (& git -C $root rev-parse --short HEAD); '{{DIRTY}}' = "$(@(& git -C $root status --porcelain).Count)"
    '{{VERSION}}' = "$version (versionCode $code)"; '{{SUPERSEDES}}' = $(if ($Supersedes) { $Supersedes } else { '없음' })
    '{{FINGERPRINT}}' = $fpText
    '{{FILES}}' = $(if ($files) { $files -join "`n" } else { '변경 없음' }); '{{SOURCES}}' = $(if ($sourceLines) { $sourceLines -join "`n" } else { '없음' })
    '{{CHECKS}}' = $checksText; '{{DATA}}' = $dataText
}
foreach ($k in $map.Keys) { $text = $text.Replace($k, [string]$map[$k]) }
Write-Utf8 (Join-Path $dir 'request.md') $text

"created: $dir"
"next: fill TODO in request.md, then run: new_request.ps1 -Finalize -Job $Job"
