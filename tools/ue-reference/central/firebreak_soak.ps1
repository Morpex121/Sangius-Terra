param([Parameter(Mandatory=$true)][string]$Client,[Parameter(Mandatory=$true)][string]$Out,[ValidateRange(60,3600)][int]$Seconds=1800)
$ErrorActionPreference='Stop'
$exe=(Resolve-Path -LiteralPath $Client).Path
$m=[Threading.Mutex]::new($false,'Global\GameProject_UE_BuildTest')
if(!$m.WaitOne(0)){throw 'UE busy'}
try{
 if(Get-Process UnrealEditor*,Game,LiveCodingConsole,UnrealBuildTool,cl -ErrorAction SilentlyContinue){throw 'busy'}
 $dir=(New-Item -ItemType Directory -Path $Out -ErrorAction Stop).FullName
 $arg='/Game/SangiusTerra/L_TerraLab -d3d12 -windowed -ResX=1280 -ResY=720 -ForceRes -RenderOffScreen -fixedseed -TerraWorldSave -TerraFord -TerraLiveWater -TerraSteamDrive -TerraFirebreak -NoSplash -unattended -nopause -nosound -SECONDS='+$Seconds+' -ExecCmds="t.MaxFPS 30" -abslog="'+$dir+'/soak.log" -UserDir="'+$dir+'/isolated"'
 $arg|Set-Content "$dir/args.txt" -Encoding UTF8
 $watch=[Diagnostics.Stopwatch]::StartNew()
 $p=Start-Process -FilePath $exe -ArgumentList $arg -PassThru -WindowStyle Hidden -WorkingDirectory (Split-Path $exe)
 while(!$p.WaitForExit(15000)){
  $p.Refresh()
  [pscustomobject]@{sec=$watch.Elapsed.TotalSeconds;ram_MiB=[math]::Round($p.WorkingSet64/1MB,1);gpu_device_MiB=(& nvidia-smi --query-gpu=memory.used --format=csv,noheader,nounits|Select-Object -First 1);log_bytes=(Get-Item "$dir/soak.log").Length}|Export-Csv "$dir/memory.csv" -NoTypeInformation -Append
  if($watch.Elapsed.TotalSeconds -gt $Seconds+240){throw "timeout $($p.Id)"}
 }
 $watch.Stop()
 "exit=$($p.ExitCode) wall_s=$($watch.Elapsed.TotalSeconds)"|Set-Content "$dir/result.txt"
 if($p.ExitCode -or $watch.Elapsed.TotalSeconds -lt $Seconds -or !(Select-String -Quiet 'LogD3D12RHI' "$dir/soak.log") -or (Select-String -Quiet 'Fatal error:|Assertion failed:|Ensure condition failed|GPU Crashed' "$dir/soak.log")){throw 'soak failed, see log'}
 Get-Content "$dir/result.txt"
}finally{$m.ReleaseMutex();$m.Dispose()}