# Shared UE build/test entry point for all scheduled workers of project Game.
# Usage:
#   powershell -ExecutionPolicy Bypass -File C:\Temp\build_ue.ps1
#       builds target GameEditor (the DLL that automation tests load)
#   powershell -ExecutionPolicy Bypass -File C:\Temp\build_ue.ps1 -Tests "Game.Physics.EM"
#       builds GameEditor, then runs automation tests; several filters joined with '+'
# Exit codes (last line of output is always "RESULT=<code> <message>"):
#   0  OK            build ok and, if -Tests given, >=1 test ran and all are Success
#   1  BUILD_FAILED
#   10 BUSY          another worker holds the UE build/test lock - not a project failure, end session
#   11 EDITOR_RUNNING UnrealEditor or UnrealEditor-Cmd already running - not a project failure, end session
#   12 TEST_FAILED
#   13 NO_TESTS_OR_NO_REPORT
#   14 CRASH         critical error in the test log
#   15 TEST_TIMEOUT  test process still running after timeout (left running, not killed)
param(
    [string]$Tests = "",
    [int]$LockWaitSeconds = 900,
    [int]$TestTimeoutSeconds = 900,
    [switch]$WithoutMonolith
)
$ErrorActionPreference = "Stop"
$UE = "C:\Program Files\Epic Games\UE_5.8"
$Ubt = "$UE\Engine\Binaries\DotNET\UnrealBuildTool\UnrealBuildTool.dll"
$EditorCmd = "$UE\Engine\Binaries\Win64\UnrealEditor-Cmd.exe"
$GameRoot = (Resolve-Path (Join-Path $PSScriptRoot "../../Game")).Path
$Project = Join-Path $GameRoot "Game.uproject"
$SavedLogs = Join-Path $GameRoot "Saved/Logs"
$Stamp = Get-Date -Format "yyyyMMdd-HHmmss"
$LogDir = "C:\Temp\ue-runs"
New-Item -ItemType Directory -Force $LogDir | Out-Null

function Invoke-BuildAndTest {
    $running = Get-Process UnrealEditor, UnrealEditor-Cmd -ErrorAction SilentlyContinue
    if ($running) {
        return @(11, ("EDITOR_RUNNING pids=" + (($running | ForEach-Object { $_.Id }) -join ",")))
    }

    $buildLog = "$LogDir\build-$Stamp.log"
    Write-Host "BUILD GameEditor Development Win64 -> $buildLog"
    $build = Start-Process -FilePath "dotnet" `
        -ArgumentList "`"$Ubt`" -Project=`"$Project`" GameEditor Development Win64 -WaitMutex" `
        -RedirectStandardOutput $buildLog -RedirectStandardError "$buildLog.err" `
        -NoNewWindow -PassThru
    $null = $build.Handle
    $build.WaitForExit()
    Select-String -Path $buildLog -Pattern "error C|fatal error|error LNK|Result:" |
        Select-Object -Last 30 | ForEach-Object { Write-Host $_.Line }
    if ($build.ExitCode -ne 0) {
        return @(1, "BUILD_FAILED exit=$($build.ExitCode) log=$buildLog")
    }
    if (-not $Tests) {
        return @(0, "BUILD_OK log=$buildLog")
    }

    $reportDir = Join-Path $GameRoot "Saved/Automation/run-$Stamp"
    $testLogName = "Tests-$Stamp.log"
    $testLog = Join-Path $SavedLogs $testLogName
    $testArgs = "`"$Project`" -ExecCmds=`"Automation RunTests $Tests;quit`" " +
        "-ReportExportPath=`"$reportDir`" -unattended -nopause -nullrhi -nosound -log=$testLogName"
    Write-Host "TESTS '$Tests' -> report $reportDir, log $testLog"
    if ($WithoutMonolith) { $testArgs += " -DisablePlugins=Monolith" }
    $test = Start-Process -FilePath $EditorCmd -ArgumentList $testArgs `
        -RedirectStandardOutput "$LogDir\tests-$Stamp.out" -RedirectStandardError "$LogDir\tests-$Stamp.err" `
        -NoNewWindow -PassThru
    $null = $test.Handle
    if (-not $test.WaitForExit($TestTimeoutSeconds * 1000)) {
        return @(15, "TEST_TIMEOUT pid=$($test.Id) left running log=$testLog")
    }
    $testExit = $test.ExitCode

    if ((Test-Path $testLog) -and (Select-String -Path $testLog -Pattern "Critical error|appError called" -Quiet)) {
        Select-String -Path $testLog -Pattern "Critical error|appError called|Assertion failed" |
            Select-Object -First 5 | ForEach-Object { Write-Host $_.Line }
        return @(14, "CRASH log=$testLog")
    }

    $index = Get-ChildItem $reportDir -Filter index.json -Recurse -ErrorAction SilentlyContinue |
        Select-Object -First 1 -ExpandProperty FullName
    if (-not $index) {
        return @(13, "NO_REPORT exit=$testExit log=$testLog")
    }
    $report = Get-Content $index -Raw | ConvertFrom-Json
    $results = @($report.tests)
    if ($results.Count -eq 0) {
        return @(13, "NO_TESTS filter='$Tests' log=$testLog")
    }
    $failed = 0
    foreach ($t in $results) {
        $name = if ($t.fullTestPath) { $t.fullTestPath } else { $t.testDisplayName }
        Write-Host ("TEST " + $t.state + " " + $name + " errors=" + $t.errors + " warnings=" + $t.warnings)
        foreach ($e in @($t.entries)) {
            if ($e.event.type -eq "Error") { Write-Host ("  ERROR " + $e.event.message) }
        }
        if ($t.state -ne "Success") { $failed++ }
    }
    if ($failed -gt 0 -or $testExit -ne 0) {
        return @(12, "TEST_FAILED failed=$failed total=$($results.Count) exit=$testExit report=$index")
    }
    return @(0, "TESTS_OK total=$($results.Count) report=$index log=$testLog")
}

$code = 0
$message = ""
$mutex = New-Object System.Threading.Mutex($false, "Global\GameProject_UE_BuildTest")
$owned = $false
try {
    try {
        $owned = $mutex.WaitOne($LockWaitSeconds * 1000)
    } catch {
        if ($_.Exception -is [System.Threading.AbandonedMutexException] -or
            $_.Exception.InnerException -is [System.Threading.AbandonedMutexException]) {
            $owned = $true
        } else {
            throw
        }
    }
    if (-not $owned) {
        $code = 10
        $message = "BUSY lock held by another worker"
    } else {
        $outcome = Invoke-BuildAndTest
        $code = [int]$outcome[0]
        $message = [string]$outcome[1]
    }
} finally {
    if ($owned) { $mutex.ReleaseMutex() }
    $mutex.Dispose()
}
Write-Host "RESULT=$code $message"
exit $code
