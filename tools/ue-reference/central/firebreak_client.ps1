param([Parameter(Mandatory=$true)][string]$Out,[Parameter(Mandatory=$true)][string]$Client,[switch]$SamplesOnly,[int]$Samples=3)
$ErrorActionPreference='Stop'
$dir=(New-Item -ItemType Directory -Path $Out -ErrorAction Stop).FullName
if($dir -notlike '*WorldProbe-*' -or $Samples -lt 0){throw 'bad probe name or count'}
$bin=(Resolve-Path -LiteralPath $Client).Path
$m=[Threading.Mutex]::new($false,'Global\GameProject_UE_BuildTest')
if(!$m.WaitOne(0)){throw 'UE busy'}
try{
 if(Get-Process UnrealEditor*,Game,LiveCodingConsole,UnrealBuildTool,cl -ErrorAction SilentlyContinue){throw 'busy'}
 $tests=[ordered]@{}
 if(!$SamplesOnly){
  $tests['Grove']='Game.Central.GroveKeys'
  $tests['Keys']='Game.Central.WorldKeys'
  $tests['Water']='Game.Central.WaterInput'
 }
 for($i=1;$i -le $Samples;$i++){$tests["Profile$i"]='Game.Central.WholeWorld'}
 foreach($tag in $tests.psbase.Keys){
  $profile=$tag -like 'Profile*'
  $flags=if($profile){' -UseFixedTimeStep -fps=30 -TerraFrameProbe=0'}else{''}
  $test=$tests[$tag]
  $arg='/Game/SangiusTerra/L_TerraLab -d3d12 -windowed -ResX=1280 -ResY=720 -ForceRes -RenderOffScreen -fixedseed -TerraWorldSave -TerraFord -TerraLiveWater -TerraSteamDrive -TerraFirebreak -NoSplash -unattended -nopause -nosound '+$flags+' -abslog="'+$dir+'/'+$tag+'.log" -UserDir="'+$dir+'/slot-'+$tag+'" -ExecCmds="Automation RunTests '+$test+';quit" -ReportExportPath="'+$dir+'/'+$tag+'"'
  Write-Output "START $tag"
  $p=Start-Process -FilePath $bin -ArgumentList $arg -PassThru -WindowStyle Hidden -WorkingDirectory (Split-Path $bin)
  $stamp=Get-Date
  $mem=@()
  while(!$p.WaitForExit(2000)){
   if(((Get-Date)-$stamp).TotalSeconds -gt 360){throw "timeout $($p.Id)"}
   $p.Refresh()
   $mem+=[pscustomobject]@{sec=((Get-Date)-$stamp).TotalSeconds;workingBytes=$p.WorkingSet64;gpuDeviceUsedMiB=(& nvidia-smi --query-gpu=memory.used --format=csv,noheader,nounits|Select-Object -First 1)}
  }
  $mem|Export-Csv "$dir/$tag-memory.csv" -NoTypeInformation
  $t=(Get-Content "$dir/$tag/index.json" -Raw -Encoding UTF8|ConvertFrom-Json).tests
  if($p.ExitCode -or @($t).Count -ne 1 -or $t[0].fullTestPath -ne $test -or $t[0].state -ne 'Success' -or $t[0].errors){Write-Output "FAIL $tag exit $($p.ExitCode)"; continue}
  if($profile -and @(Import-Csv "$dir/slot-$tag/Saved/TerraProfile.csv").Count -ne 720){throw 'incomplete sample'}
  Write-Output "PASS $tag"
 }
}finally{$m.ReleaseMutex();$m.Dispose()}