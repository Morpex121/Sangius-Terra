# Run independent SAR test project with real RHI (no -nullrhi) in -game auto mode.
param(
    [int]$ShadowEnabled = 1,
    [string]$OutPath = "",
    [double]$WarmupSec = 10,
    [double]$MeasureSec = 30,
    [string]$ExtraExec = ""
)
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$project = Join-Path $root "Unreal/SangiusAdaptiveRuntimeTest.uproject"
$ue = "C:\Program Files\Epic Games\UE_5.8"
$editorCmd = Join-Path $ue "Engine\Binaries\Win64\UnrealEditor-Cmd.exe"
$logDir = Join-Path $root "Evidence/logs"
New-Item -ItemType Directory -Force -Path $logDir | Out-Null
$stamp = Get-Date -Format "yyyyMMdd-HHmmss"
$modeTag = if ($ShadowEnabled -eq 1) { "on" } else { "off" }
if (-not $OutPath) { $OutPath = Join-Path $root "Evidence/ue-shadow-rhi-$modeTag-$stamp.json" }
$log = Join-Path $logDir "ue-shadow-rhi-$modeTag-$stamp.log"
$errLog = Join-Path $logDir "ue-shadow-rhi-$modeTag-$stamp.err.log"

$conflicts = Get-Process UnrealEditor,UnrealEditor-Cmd,LiveCodingConsole,UnrealBuildTool -ErrorAction SilentlyContinue
if ($conflicts) {
    $pids = ($conflicts | ForEach-Object { "$($_.ProcessName):$($_.Id)" }) -join ","
    Write-Host "RESULT=11 EDITOR_OR_BUILD_RUNNING pids=$pids"
    exit 11
}
$argsList = @(
    "`"$project`"",
    "-game", "-windowed", "-ResX=1280", "-ResY=720",
    "-nosplash", "-unattended", "-nop4", "-NoSound",
    "-SarAutoRun", "-SarWarmupSec=$WarmupSec", "-SarMeasureSec=$MeasureSec",
    "-SarShadowEnabled=$ShadowEnabled", "-SarOut=`"$OutPath`"",
    "-log", "-stdout", "-FullStdOutLogOutput"
)
if ($ExtraExec) { $argsList += "-ExecCmds=`"$ExtraExec`"" }
Write-Host "RUN shadow=$ShadowEnabled warmup=$WarmupSec measure=$MeasureSec out=$OutPath"
Write-Host "LOG=$log"
$p = Start-Process -FilePath $editorCmd -ArgumentList ($argsList -join " ") -RedirectStandardOutput $log -RedirectStandardError $errLog -NoNewWindow -PassThru
$null = $p.Handle
if (-not $p.WaitForExit(300000)) {
    Write-Host "RESULT=15 RUN_TIMEOUT pid=$($p.Id) log=$log"
    exit 15
}
$code = $p.ExitCode
if (Test-Path $log) {
    Select-String -Path $log -Pattern "SARShadow|RHI|D3D12|Adapter|Render|Error:|Fatal|condition failed" |
        Select-Object -Last 60 | ForEach-Object { Write-Host $_.Line }
}
Write-Host "RESULT=$code OUT=$OutPath LOG=$log EXISTS=$(Test-Path $OutPath)"
exit $code
