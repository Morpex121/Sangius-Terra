param([Parameter(Mandatory=$true)][string]$Out,[Parameter(Mandatory=$true)][string]$Client,[switch]$PairedDrive)
# One independent -game process per stage. Never use a player save directory.
$ErrorActionPreference='Stop'
$root=(Resolve-Path "$PSScriptRoot/../..").Path
$dir=[IO.Path]::GetFullPath($Out)
if($dir -notlike '*WorldProbe-*'){throw 'expected WorldProbe-'}
$bin=(Resolve-Path $Client).Path
$m=[Threading.Mutex]::new($false,'Global\GameProject_UE_BuildTest')
if(!$m.WaitOne(0)){exit 10}
try{
 if(Get-Process UnrealEditor*,Game,LiveCodingConsole,UnrealBuildTool,cl -ErrorAction SilentlyContinue){throw 'busy'}
 New-Item -ItemType Directory $dir|Out-Null
 Write-Output $dir
 $user="$dir/user"
 foreach($stage in 1,2,3,4,5){
  if($stage -eq 4){
   $from="$user/Saved/SaveGames/TerraLab_World_v2"
   $user="$dir/recovery"
   New-Item -ItemType Directory "$user/Saved/SaveGames"|Out-Null
   $to="$user/Saved/SaveGames/TerraLab_World_v2"
   Copy-Item -LiteralPath "$from.a" -Destination "$to.a"
   $bad=[IO.File]::ReadAllBytes("$from.b")
   if($bad.Length -lt 128){throw 'no second checkpoint'}
   [IO.File]::WriteAllBytes("$to.b",[byte[]]$bad[0..63])
  }
  $argsUE='/Game/SangiusTerra/L_TerraLab -game -DisablePlugins=Monolith -d3d12 -windowed -ResX=1280 -ResY=720 -TerraWorldSave -TerraLiveWater -TerraObserveSPH -TerraFord -fixedseed -TerraFairWake -TerraSupportWake -TerraReceiptIndex -TerraExactP95 -TerraWakeIndex -TerraArsCellCollect -TerraDebtBudget -nosound -NoSplash -RenderOffScreen -unattended -nopause -UserDir="'+$user+'" -TerraFrameProbe='+$stage+' -abslog="'+$dir+'/'+$stage+'.log" -ReportExportPath="'+$dir+'/report'+$stage+'" -ExecCmds="Automation RunTests Game.Central.WholeWorld;quit"'
  if($PairedDrive){$argsUE+=" -TerraPairedDrive"}
  $p=Start-Process -FilePath $bin -ArgumentList $argsUE -PassThru -WindowStyle Hidden -WorkingDirectory (Split-Path $bin)
  if(!$p.WaitForExit(360000)){throw "timeout $($p.Id)"}
  $t=(Get-Content "$dir/report$stage/index.json" -Raw -Encoding utf8|ConvertFrom-Json).tests
  if($p.ExitCode -or @($t).Count -ne 1 -or $t[0].fullTestPath -ne 'Game.Central.WholeWorld' -or $t[0].state -ne 'Success' -or $t[0].errors){throw "failed stage $stage exit $($p.ExitCode)"}
  $t[0].entries.event|Where-Object message -like 'WORLD_TEST*'|Select-Object -ExpandProperty message
 }
}finally{$m.ReleaseMutex();$m.Dispose()}
