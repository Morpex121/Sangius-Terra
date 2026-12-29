param([Parameter(Mandatory)][string]$Id,[string]$Cmd='quit',[string]$Test='', [switch]$Support,[switch]$FileInput)
$ErrorActionPreference='Stop'
$root='C:/Temp/TLRA-01'
$exe='C:/Users/Hasee/Desktop/projekt/TerraLab-NY-2027-Win64-R2/Game/Binaries/Win64/Game.exe'
if($Id -notmatch '^[A-Za-z0-9_-]+$'){throw 'bad id'}
$out="$root/$Id"
if($Id -match 'r[123]$' -and $Id -ne 'B0200r1' -and (Test-Path "$root/pause-$Id.flag")){exit 75}
if(Test-Path $out){throw 'occupied'}
$mtx=[Threading.Mutex]::new($false,'Global\GameProject_UE_BuildTest')
$owned=$false
try {
 $owned=$mtx.WaitOne(0)
 if(!$owned){exit 10}
 if(Get-Process UnrealEditor*,UnrealBuildTool,LiveCodingConsole,cl,Game -ErrorAction SilentlyContinue){throw 'busy'}
 if((Get-Item $exe).Length -ne 359859200){throw 'binary mismatch'}
 New-Item -ItemType Directory -Path $out | Out-Null
 if($FileInput){$Cmd=[IO.File]::ReadAllText("$root/$Id.commands").Trim()}
 if($Test){$Cmd=if($Cmd -eq 'quit'){"Automation RunTests $Test;quit"}else{"$Cmd,Automation RunTests $Test;quit"}}
 $arg="-d3d12 -windowed -ResX=1280 -ResY=720 -ForceRes -RenderOffScreen -nosound -unattended -nopause -NoSplash -UserDir=$out/user -abslog=$out/game.log"
 if($Support){$arg+=' -TerraSupportLab'}
 if($Test -eq 'Game.Central.JournalInput'){$arg+=' -TerraTestJournal'}
 if($Test){$arg+=" -ReportExportPath=$out/report"}
 $arg+=' -ExecCmds="'+$Cmd+'"'
 if($arg.Length -gt 30000){throw 'too long'}
 $arg | Set-Content "$out/args.txt" -Encoding utf8NoBOM
 $start=Get-Date
 $p=Start-Process -FilePath $exe -ArgumentList $arg -PassThru -WindowStyle Hidden -WorkingDirectory (Split-Path $exe)
 $samples=@()
 while(!$p.WaitForExit(500)){
  if(((Get-Date)-$start).TotalSeconds -gt 240){throw "timeout PID=$($p.Id)"}
  $p.Refresh()
  $samples+=@([pscustomobject]@{sec=((Get-Date)-$start).TotalSeconds;workingBytes=$p.WorkingSet64;gpuDeviceUsedMiB=(& nvidia-smi --query-gpu=memory.used --format=csv,noheader,nounits | Select-Object -First 1)})
 }
 $samples | Export-Csv "$out/memory.csv"
 $s=Get-Content "$out/game.log" -Raw
 $info=[ordered]@{id=$Id;start=$start.ToString('o');duration=((Get-Date)-$start).TotalSeconds;exit=$p.ExitCode;map=$s.Contains('PLAYABLE TerraLab director ready');d3d=$s.Contains('Chosen D3D12 Adapter');fault=($s -match 'Ensure condition failed|Fatal error:|Unhandled Exception');test=$Test}
 if($Test -and (Test-Path "$out/report/index.json")){$info['state']=((Get-Content "$out/report/index.json" -Raw | ConvertFrom-Json).tests | Where-Object fullTestPath -eq $Test).state}
 $info | ConvertTo-Json -Compress | Tee-Object "$out/run.json"
 if($p.ExitCode -or $info.fault -or !$info.map -or !$info.d3d -or ($Test -and $info.state -ne 'Success')){exit 1}
}finally{if($owned){$mtx.ReleaseMutex()};$mtx.Dispose()}
