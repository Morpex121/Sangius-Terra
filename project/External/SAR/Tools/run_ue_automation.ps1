# Run scoped SAR UE-SHADOW automation in independent test project (NullRHI logic fixtures).
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$project = Join-Path $root "Unreal/SangiusAdaptiveRuntimeTest.uproject"
$ue = "C:\Program Files\Epic Games\UE_5.8"
$editorCmd = Join-Path $ue "Engine\Binaries\Win64\UnrealEditor-Cmd.exe"
$logDir = Join-Path $root "Evidence/logs"
New-Item -ItemType Directory -Force -Path $logDir | Out-Null
$stamp = Get-Date -Format "yyyyMMdd-HHmmss"
$log = Join-Path $logDir "ue-automation-$stamp.log"
$errLog = Join-Path $logDir "ue-automation-$stamp.err.log"

$conflicts = Get-Process UnrealEditor,UnrealEditor-Cmd,LiveCodingConsole,UnrealBuildTool -ErrorAction SilentlyContinue
if ($conflicts) {
    $pids = ($conflicts | ForEach-Object { "$($_.ProcessName):$($_.Id)" }) -join ","
    Write-Host "RESULT=11 EDITOR_OR_BUILD_RUNNING pids=$pids"
    exit 11
}
$argsList = @(
    "`"$project`"",
    "-ExecCmds=`"Automation RunTests SangiusAdaptiveRuntime.Shadow; Quit`"",
    "-unattended", "-nop4", "-nosplash", "-nullrhi", "-NoSound",
    "-log", "-stdout", "-FullStdOutLogOutput"
)
Write-Host "RUN $editorCmd $($argsList -join ' ') -> $log"
$p = Start-Process -FilePath $editorCmd -ArgumentList ($argsList -join " ") -RedirectStandardOutput $log -RedirectStandardError $errLog -NoNewWindow -PassThru
$null = $p.Handle
if (-not $p.WaitForExit(600000)) {
    Write-Host "RESULT=15 TEST_TIMEOUT pid=$($p.Id) log=$log"
    exit 15
}
$code = $p.ExitCode
Write-Host "LOG=$log"
Select-String -Path $log -Pattern "Test Completed|TEST COMPLETE|Automation.*Result|LogAutomationController|SARShadow|SangiusAdaptiveRuntime|Error:|Assertion failed" |
    Select-Object -Last 80 | ForEach-Object { Write-Host $_.Line }
Write-Host "RESULT=$code EXIT_LOG=$log"
exit $code
