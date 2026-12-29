$UE = "C:\Program Files\Epic Games\UE_5.8"
$Editor = "$UE\Engine\Binaries\Win64\UnrealEditor-Cmd.exe"
$Project = "C:\Users\Hasee\Desktop\projekt\Game\Game\Game.uproject"
$LogFile = "C:\Temp\ue_test_log.txt"

$args_list = @(
    "`"$Project`"",
    "-ExecCmds=`"Automation RunTests Game.;quit`"",
    "-unattended",
    "-nopause",
    "-nullrhi",
    "-nosound",
    "-log",
    "-LogFile=`"$LogFile`""
)

Write-Host "Running UE automation tests..."
$proc = Start-Process -FilePath $Editor -ArgumentList $args_list -Wait -PassThru -NoNewWindow
Write-Host "Exit code: $($proc.ExitCode)"

if (Test-Path $LogFile) {
    Write-Host "`n=== Test Results ==="
    Get-Content $LogFile | Select-String -Pattern "Test.*PASS|Test.*FAIL|AutomationTest|Passed|Failed|Error" | Select-Object -Last 50
} else {
    Write-Host "No log file found"
}
