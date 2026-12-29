param([string]$Tests = "", [int]$TestTimeoutSeconds = 420)
$ErrorActionPreference = "Stop"
$UE = "C:\Program Files\Epic Games\UE_5.8"
$EditorCmd = "$UE\Engine\Binaries\Win64\UnrealEditor-Cmd.exe"
$Project = "C:\Users\Hasee\Desktop\projekt\Game\Game\Game.uproject"
$SavedLogs = "C:\Users\Hasee\Desktop\projekt\Game\Game\Saved\Logs"
$Stamp = Get-Date -Format "yyyyMMdd-HHmmss"
$reportDir = "C:\Users\Hasee\Desktop\projekt\Game\Game\Saved\Automation\run-game-$Stamp"
$testLogName = "Tests-game-$Stamp.log"
$testLog = Join-Path $SavedLogs $testLogName
$testArgs = "`"$Project`" -game -ExecCmds=`"Automation RunTests $Tests;quit`" " +
    "-ReportExportPath=`"$reportDir`" -unattended -nopause -nullrhi -nosound -log=$testLogName"
Write-Host "TESTS(-game) '$Tests' -> report $reportDir log $testLog"
$test = Start-Process -FilePath $EditorCmd -ArgumentList $testArgs `
    -RedirectStandardOutput "C:\Temp\ue-runs\tests-game-$Stamp.out" `
    -RedirectStandardError "C:\Temp\ue-runs\tests-game-$Stamp.err" `
    -NoNewWindow -PassThru
$null = $test.Handle
if (-not $test.WaitForExit($TestTimeoutSeconds * 1000)) {
    Write-Host "RESULT=15 TEST_TIMEOUT pid=$($test.Id) log=$testLog"; exit 15
}
$testExit = $test.ExitCode
if ((Test-Path $testLog) -and (Select-String -Path $testLog -Pattern "Critical error|appError called" -Quiet)) {
    Select-String -Path $testLog -Pattern "Critical error|appError called|Assertion failed" |
        Select-Object -First 5 | ForEach-Object { Write-Host $_.Line }
    Write-Host "RESULT=14 CRASH log=$testLog"; exit 14
}
$index = Get-ChildItem $reportDir -Filter index.json -Recurse -ErrorAction SilentlyContinue |
    Select-Object -First 1 -ExpandProperty FullName
if (-not $index) { Write-Host "RESULT=13 NO_REPORT exit=$testExit log=$testLog"; exit 13 }
$report = Get-Content $index -Raw | ConvertFrom-Json
$results = @($report.tests)
if ($results.Count -eq 0) { Write-Host "RESULT=13 NO_TESTS filter='$Tests' log=$testLog"; exit 13 }
$failed = 0
foreach ($t in $results) {
    $name = if ($t.fullTestPath) { $t.fullTestPath } else { $t.testDisplayName }
    Write-Host ("TEST " + $t.state + " " + $name + " errors=" + $t.errors + " warnings=" + $t.warnings)
    foreach ($e in @($t.entries)) { if ($e.event.type -eq "Error") { Write-Host ("  ERROR " + $e.event.message) } }
    if ($t.state -ne "Success") { $failed++ }
}
if ($failed -gt 0 -or $testExit -ne 0) { Write-Host "RESULT=12 TEST_FAILED failed=$failed total=$($results.Count) exit=$testExit report=$index"; exit 12 }
Write-Host "RESULT=0 TESTS_OK total=$($results.Count) report=$index log=$testLog"; exit 0
