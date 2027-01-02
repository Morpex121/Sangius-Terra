param([Parameter(Mandatory=$true)][string]$Out,[string]$Extra='',[string]$Program,[ValidateSet("Game.Central.WholeWorld","Game.Central.CE1Controls","Game.Central.SupportInput","Game.Central.WaterInput","Game.Central.WorldKeys","Game.Central.GroveKeys")][string]$Test="Game.Central.WholeWorld",[int]$FPS=30)
$ErrorActionPreference='Stop'
$root=(Resolve-Path "$PSScriptRoot/../..").Path
$Phase=0
$dir=(New-Item -ItemType Directory -Path $Out).FullName
if($dir -notlike '*WorldProbe-*'){throw 'probe directory required'}
$bin=if($Program){(Resolve-Path $Program).Path}else{"$env:ProgramFiles/Epic Games/UE_5.8/Engine/Binaries/Win64/UnrealEditor-Cmd.exe"}
$project=if(!$Program){'"'+$root+'/Game/Game.uproject" '}else{''}
if($Test -eq 'Game.Central.SupportInput'){$Extra+=' -TerraSupportLab'}
if($Test -eq 'Game.Central.WholeWorld'){
    if($FPS -notin 30,60){throw 'Supported profile rates are 30 and 60'}
    $Extra+=" -TerraProfileHz=$FPS"
}
$arg=$project+'/Game/SangiusTerra/L_TerraLab -game -DisablePlugins=Monolith -d3d12 -windowed -ResX=1280 -ResY=720 -ForceRes -RenderOffScreen -fixedseed -TerraWorldSave -TerraFord -TerraLiveWater -TerraSteamDrive -TerraFirebreak -NoSplash -unattended -nopause -nosound -TerraFrameProbe='+$Phase+' -TerraArsCellCollect '+$Extra+' -abslog="'+$dir+'/active'+$Phase+'.log" -UserDir="'+$dir+'/isolated" -ExecCmds="t.MaxFPS '+$FPS+',Automation RunTests '+$Test+';quit" -ReportExportPath="'+$dir+'/report'+$Phase+'"'
$arg|Set-Content "$dir/args$Phase.txt" -Encoding UTF8
$p=Start-Process -FilePath $bin -ArgumentList $arg -PassThru -WindowStyle Hidden -WorkingDirectory (Split-Path $bin)
if(!$p.WaitForExit(480000)){throw "timeout PID $($p.Id)"}
$r=Get-Content "$dir/report$Phase/index.json" -Raw|ConvertFrom-Json
if($p.ExitCode -ne 0 -or $r.tests.Count -ne 1 -or $r.tests[0].fullTestPath -ne $Test -or $r.tests[0].errors -or $r.tests[0].state -ne 'Success'){throw "Probe failed $dir exit=$($p.ExitCode)"}
"PASS $dir ($Phase)"
