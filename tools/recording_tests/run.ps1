param([string]$JavaHome = "$env:USERPROFILE\.jdks\jbr-21.0.11")
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$destination = Join-Path $root 'build\recording-tests'
New-Item -ItemType Directory -Force -Path $destination | Out-Null
$testJar = Join-Path $destination 'tests.jar'
$testSource = Join-Path $PSScriptRoot 'RecordingTests.kt'
$cache = "$env:USERPROFILE\.gradle\caches\modules-2\files-2.1"
$packages = @(
    'org.jetbrains.kotlin\kotlin-compiler-embeddable\2.0.21',
    'org.jetbrains.kotlin\kotlin-stdlib\2.0.21',
    'org.jetbrains.kotlin\kotlin-script-runtime\2.0.21',
    'org.jetbrains.kotlin\kotlin-reflect\2.0.21',
    'org.jetbrains.intellij.deps\trove4j',
    'org.jetbrains\annotations\13.0',
    'org.jetbrains.kotlinx\kotlinx-coroutines-core-jvm\1.6.4'
)
$jars = foreach ($package in $packages) {
    Get-ChildItem -LiteralPath (Join-Path $cache $package) -Recurse -Filter '*.jar' |
        Where-Object { $_.Name -notmatch '(sources|javadoc)' } | Select-Object -ExpandProperty FullName
}
$classpath = $jars -join ';'
$targetClasspath = ($jars | Where-Object { (Split-Path $_ -Leaf) -match '^(kotlin-stdlib-|annotations-)' }) -join ';'
$java = (Join-Path $JavaHome 'bin\java.exe')
$source = (Join-Path $root 'app\src\main\java\com\anclab\app')
& $java -cp $classpath org.jetbrains.kotlin.cli.jvm.K2JVMCompiler -no-stdlib -no-reflect -classpath $targetClasspath -jvm-target 17 -d $testJar "$source\audio\AudioMetrics.kt" "$source\recording\MetricCsv.kt" "$source\recording\TestRecording.kt" $testSource
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& $java -cp "$testJar;$classpath" com.anclab.app.recording.RecordingTestsKt
exit $LASTEXITCODE
