param([Parameter(Mandatory=$true)][string]$DllSha256)
$ErrorActionPreference='Stop'
$root=(Resolve-Path "$PSScriptRoot/../..").Path
$dir="$root/Game/Saved"
$project="$root/Game/Game.uproject"
$stamp=Get-Date -Format yyyyMMdd-HHmmss
$report="$dir/Automation/live-$stamp"
$exe='C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe'
$lock=New-Object System.Threading.Mutex($false,'Global\GameProject_UE_BuildTest')
$owned=$false
$prior=$env:TL_CATALOG_DLL_SHA256
try {
    $owned=$lock.WaitOne(0)
    if(!$owned){ Write-Output 'RESULT=10 BUSY'; exit 10 }
    if(Get-Process UnrealEditor*,LiveCodingConsole,UnrealBuildTool,cl -ErrorAction SilentlyContinue){throw 'conflict'}
    if ((Get-FileHash "$dir/Central/CentralCatalog.dll").Hash -ne $DllSha256){throw 'pin'}
    if(Test-Path "$dir/SaveGames/*.sav"){throw 'use a clean central test save area'}
    $env:TL_CATALOG_DLL_SHA256=$DllSha256
    $arg='"'+$project+'" /Game/SangiusTerra/L_TerraLab -game -d3d12 -windowed -ResX=1280 -ResY=720 -RenderOffScreen -nosound -unattended -nopause -NoSplash -ExecCmds="Automation RunTests Game.Central.LiveCopper;quit" -ReportExportPath="'+$report+'" -log=CentralLive-'+$stamp+'.log'
    Write-Output "report=$report"
    $start=Get-Date
    $proc=Start-Process -FilePath $exe -ArgumentList $arg -PassThru -WindowStyle Hidden
    if(!$proc.WaitForExit(600000)){Write-Output "RESULT=15 pid=$($proc.Id)"; exit 15}
    if($proc.ExitCode -ne 0){throw "exit=$($proc.ExitCode)"}
    $tests=(Get-Content -Encoding UTF8 -Raw "$report/index.json" | ConvertFrom-Json).tests
    if(@($tests).Count -ne 1 -or $tests[0].fullTestPath -ne 'Game.Central.LiveCopper' -or $tests[0].state -ne 'Success'){throw 'live test failed'}
    $shot=Get-Item "$dir/Central/LiveCopper.png"
    if($shot.LastWriteTime -lt $start -or !$shot.Length){throw 'no fresh screenshot'}
    Copy-Item $shot.FullName "$report/LiveCopper.png"
    Write-Output "RESULT=0 $report"
} finally {
    $env:TL_CATALOG_DLL_SHA256=$prior
    if($owned){$lock.ReleaseMutex()}
    $lock.Dispose()
}
