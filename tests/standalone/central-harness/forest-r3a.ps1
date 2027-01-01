param([switch]$Smoke,[switch]$WorldSave,[switch]$LiveWater,[switch]$MixedLab,[switch]$SteamDrive)
$ErrorActionPreference='Stop'
$root=(Resolve-Path "$PSScriptRoot/../..").Path
$exe='C:/Program Files/Epic Games/UE_5.8/Engine/Binaries/Win64/UnrealEditor.exe'
if(!(Test-Path "$root/Game/Binaries/Win64/UnrealEditor-Game.dll")){throw 'Build GameEditor first'}
$m=[Threading.Mutex]::new($false,'Global\GameProject_UE_BuildTest')
if(!$m.WaitOne(0)){throw 'Build or test in progress'}
try {
 if(Get-Process UnrealEditor*,Game,LiveCodingConsole,UnrealBuildTool,cl -ErrorAction SilentlyContinue){throw 'Editor, game or build active'}
 $profile="$env:LOCALAPPDATA/TerraLab-R3A/Forest"
 if($WorldSave){$profile="$env:LOCALAPPDATA/TerraLab-R3A/World-v2"}
 if($WorldSave -and $MixedLab){$profile="$env:LOCALAPPDATA/TerraLab-R3A/World-Mixed-v2"}
 if($SteamDrive){
  if(!$WorldSave -or $Smoke){throw 'SteamDrive needs WorldSave'}
  $profile="$env:LOCALAPPDATA/TerraLab-R3A/World-Drive-v2"
  if($LiveWater){$profile="$env:LOCALAPPDATA/TerraLab-R3A/World-Drive-Water-v2"}
 }
 if($Smoke){
  $exe=$exe.Replace('Editor.exe','Editor-Cmd.exe')
  $profile="C:/Temp/TLR3A/Live-"+[guid]::NewGuid().ToString('N')
  $dest="$profile/Saved/Central"
  New-Item -ItemType Directory -Path $dest|Out-Null
  $env:TL_CATALOG_DLL_SHA256='08953211B61E992109AEF79C0286EE4F048D5655EACD703D2D03CEBE21E2D7E5'
  foreach($n in 'CentralCatalog.dll','materials.csv'){Copy-Item -LiteralPath "$root/Game/Saved/Central/$n" -Destination $dest}
  Write-Output $profile
 }
 $arg='"'+$root+'/Game/Game.uproject" /Game/SangiusTerra/L_TerraLab -game -d3d12 -windowed -ResX=1280 -ResY=720 -NoSplash -TerraForestRestore -TerraBuildYard -TerraFord -DisablePlugins=Monolith -UserDir="'+$profile+'"'
 if($Smoke){
  $arg+=' -unattended -nopause -RenderOffScreen -nosound -abslog="'+$profile+'/game.log" -ReportExportPath="'+$profile+'/report" -ExecCmds="Automation RunTests Game.Central.LiveCopper+Game.Central.R3Fresh;quit"'
  $p=Start-Process -FilePath $exe -ArgumentList $arg -PassThru -WindowStyle Hidden
  if(!$p.WaitForExit(360000)){throw "timeout $($p.Id)"}
  if($p.ExitCode){throw "exit $($p.ExitCode)"}
  $tests=(Get-Content "$profile/report/index.json" -Raw -Encoding UTF8|ConvertFrom-Json).tests
  if((Compare-Object @('Game.Central.LiveCopper','Game.Central.R3Fresh') @($tests.fullTestPath)) -or @($tests|Where-Object {$_.state -ne 'Success' -or $_.errors}).Count){throw 'incorrect tests'}
  if((Get-Item "$dest/LiveCopper.png").Length -lt 1000){throw 'no capture'}
  Write-Output 'Live copper and water profile passed'
 }else{
  if($SteamDrive){$arg+=' -TerraSteamDrive'}
  if($WorldSave){$arg+=' -TerraWorldSave'}
  if($WorldSave -and $MixedLab){$arg+=' -TerraMixedLab'}
  if($WorldSave -and $LiveWater){$arg+=' -TerraLiveWater -TerraViscousBed'}
  elseif($WorldSave){$arg+=' -TerraObserveSPH'}
  Start-Process -FilePath $exe -ArgumentList $arg -Wait
 }
}finally{$m.ReleaseMutex();$m.Dispose()}
