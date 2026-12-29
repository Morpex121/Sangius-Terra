param([Parameter(Mandatory=$true)][string]$Out,[int]$Repeats=3,[switch]$Only1080)
$ErrorActionPreference='Stop'
$root=(Resolve-Path "$PSScriptRoot/../../..").Path
$dir=Join-Path $env:LOCALAPPDATA 'UnrealEngine/5.8/Saved'
if(Test-Path "$root/Game/Saved/SaveGames/*.sav"){throw 'project saves'}
$exe='C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe'
$lock=New-Object System.Threading.Mutex($false,'Global\GameProject_UE_BuildTest')
$owned=$false
try {
 $owned=$lock.WaitOne(0)
 if(!$owned){exit 10}
 if(Test-Path "$dir/SaveGames/*.sav"){throw 'test saves not empty'}
 New-Item -ItemType Directory -Path $Out | Out-Null
 for($i=1;$i -le $Repeats;$i++){
  foreach($height in 720,1080){
   if(Get-Process UnrealEditor*,LiveCodingConsole,UnrealBuildTool,cl -ErrorAction SilentlyContinue){throw 'conflict'}
   if($Only1080 -and $height -ne 1080){continue}
   $width=if($height -eq 720){1280}else{1920}
   $tag="Bench-$height-$i-"+(Get-Date -Format yyyyMMddHHmmss)
   $arg='"'+$root+'\Game\Game.uproject" /Game/SangiusTerra/L_TerraLab -game -d3d12 -windowed -ResX='+$width+' -ResY='+$height+' -ForceRes -RenderOffScreen -nosound -unattended -nopause -NoSplash -csvCaptureFrames=480 -ExitAfterCsvProfiling -log='+$tag+'.log'
   $start=Get-Date
   $p=Start-Process -FilePath $exe -ArgumentList $arg -PassThru -WindowStyle Hidden
   $samples=@()
   while(!$p.WaitForExit(1000)){
    if(((Get-Date)-$start).TotalSeconds -gt 200){throw "timeout PID=$($p.Id)"}
    $p.Refresh()
    $samples+=@([pscustomobject]@{sec=((Get-Date)-$start).TotalSeconds;workingBytes=$p.WorkingSet64;gpuDeviceUsedMiB=(& nvidia-smi --query-gpu=memory.used --format=csv,noheader,nounits | Select-Object -First 1)})
   }
   $samples | Export-Csv "$Out/$tag-memory.csv"
   $csv=Get-ChildItem "$dir/Profiling/CSV" -Filter '*.csv' | Where-Object LastWriteTime -ge $start | Sort-Object LastWriteTime -Descending | Select-Object -First 1
   if($p.ExitCode -ne 0 -or !$csv){throw "$tag exit=$($p.ExitCode) missing CSV or failed"}
   $log=Join-Path $dir "Logs/$tag.log"
   if(!(Select-String -Quiet -SimpleMatch $csv.Name -Path $log)){throw 'capture mismatch'}
   Copy-Item $log "$Out/$tag.log"
   Copy-Item $csv.FullName "$Out/$tag.csv"
   "$tag exit=$($p.ExitCode) duration=$(((Get-Date)-$start).TotalSeconds) args=$arg" | Tee-Object -Append -FilePath "$Out/runs.txt"
  }
 }
} finally {if($owned){$lock.ReleaseMutex()};$lock.Dispose()}
