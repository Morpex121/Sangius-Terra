# Build the independent SAR UE 5.8 shadow test project (plugin + test module).
# Does NOT touch or connect to the original Sangius Terra project.
# Refuses to run while UnrealEditor / UnrealEditor-Cmd / UnrealBuildTool / LiveCodingConsole are active.
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$project = Join-Path $root "Unreal/SangiusAdaptiveRuntimeTest.uproject"
$logDir = Join-Path $root "Evidence/logs"
New-Item -ItemType Directory -Force -Path $logDir | Out-Null
$stamp = Get-Date -Format "yyyyMMdd-HHmmss"
$buildLog = Join-Path $logDir "ue-build-$stamp.log"
$errLog = Join-Path $logDir "ue-build-$stamp.err.log"

$conflicts = Get-Process UnrealEditor,UnrealEditor-Cmd,LiveCodingConsole,UnrealBuildTool -ErrorAction SilentlyContinue
if ($conflicts) {
    $pids = ($conflicts | ForEach-Object { "$($_.ProcessName):$($_.Id)" }) -join ","
    Write-Host "RESULT=11 EDITOR_OR_BUILD_RUNNING pids=$pids"
    exit 11
}

$ue = "C:\Program Files\Epic Games\UE_5.8"
$ubt = Join-Path $ue "Engine\Binaries\DotNET\UnrealBuildTool\UnrealBuildTool.dll"
if (-not (Test-Path $ubt)) {
    Write-Host "RESULT=1 UBT_NOT_FOUND $ubt"
    exit 1
}
$dotnet = "dotnet"
$argsList = @(
    "`"$ubt`"",
    "-Project=`"$project`"",
    "SangiusAdaptiveRuntimeTestEditor",
    "Development",
    "Win64",
    "-WaitMutex",
    "-NoHotReload"
)
Write-Host "BUILD SangiusAdaptiveRuntimeTestEditor Development Win64 -> $buildLog"
$p = Start-Process -FilePath $dotnet -ArgumentList ($argsList -join " ") `
    -RedirectStandardOutput $buildLog -RedirectStandardError $errLog -NoNewWindow -PassThru
$null = $p.Handle
if (-not $p.WaitForExit(900000)) {
    Write-Host "RESULT=15 BUILD_TIMEOUT pid=$($p.Id) log=$buildLog"
    exit 15
}
$code = $p.ExitCode
if (Test-Path $buildLog) {
    Select-String -Path $buildLog -Pattern "error C|fatal error|error LNK|Result:|Total execution|warning C" |
        Select-Object -Last 60 | ForEach-Object { Write-Host $_.Line }
}
if ($code -ne 0) {
    if (Test-Path $errLog) {
        Get-Content $errLog -Tail 80 | ForEach-Object { Write-Host $_ }
    }
    Write-Host "RESULT=1 BUILD_FAILED exit=$code log=$buildLog"
    exit 1
}
Write-Host "RESULT=0 BUILD_OK log=$buildLog"
exit 0
