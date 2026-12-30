param([Parameter(Mandatory=$true)][string]$Out,[string]$Flags="",[int]$Trials=3)
$ErrorActionPreference='Stop'
$root=(Resolve-Path "$PSScriptRoot/../..").Path
$dir=(New-Item -ItemType Directory -Path $Out -ErrorAction Stop).FullName
$m=[Threading.Mutex]::new($false,'Global\GameProject_UE_BuildTest')
if(!$m.WaitOne(0)){exit 10}
try{
 if(Get-Process UnrealEditor*,Game,LiveCodingConsole,UnrealBuildTool,cl -ErrorAction SilentlyContinue){throw 'busy'}
 $bin="$root/Game/Binaries/Win64/UnrealEditor-Game.dll"
 (Get-FileHash $bin).Hash|Set-Content "$dir/editor.sha256"
 foreach($trial in 1..$Trials){
  $user="$dir/WorldProbe-$trial"
  $argsUE='"'+$root+'/Game/Game.uproject" /Game/SangiusTerra/L_TerraLab -game -DisablePlugins=Monolith -d3d12 -windowed -ResX=1280 -ResY=720 -TerraWorldSave -TerraLiveWater -TerraSteamDrive -TerraFord -nosound -NoSplash -RenderOffScreen -unattended -nopause -UseFixedTimeStep -fps=30 -fixedseed '+$Flags+' -UserDir="'+$user+'" -TerraFrameProbe=0 -abslog="'+$dir+'/'+$trial+'.log" -ReportExportPath="'+$dir+'/report'+$trial+'" -ExecCmds="Automation RunTests Game.Central.WholeWorld;quit"'
  $proc=Start-Process -FilePath 'C:/Program Files/Epic Games/UE_5.8/Engine/Binaries/Win64/UnrealEditor-Cmd.exe' -ArgumentList $argsUE -PassThru -WindowStyle Hidden
  if(!$proc.WaitForExit(360000)){throw "timeout $($proc.Id)"}
  $t=(Get-Content "$dir/report$trial/index.json" -Raw -Encoding utf8|ConvertFrom-Json).tests
  if($proc.ExitCode -or @($t).Count -ne 1 -or $t[0].fullTestPath -ne 'Game.Central.WholeWorld' -or $t[0].state -ne 'Success' -or $t[0].errors){throw "failed trial $trial exit $($proc.ExitCode)"}
  $csv="$user/Saved/TerraProfile.csv"
  if(@(Import-Csv $csv).Count -ne 720){throw 'incomplete sample'}
  Write-Output "PASS $trial $csv"
 }
}finally{$m.ReleaseMutex();$m.Dispose()}
