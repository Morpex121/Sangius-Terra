param([Parameter(Mandatory)][string]$Id,[string]$Cmd='quit',[string]$Test='', [switch]$Support,[switch]$FileInput,[string]$Tag='B2',[string]$Shared='')
$ErrorActionPreference='Stop'
if($Tag -notmatch '^[A-Za-z0-9]+$'){throw 'bad tag'}
$root="C:/Temp/TLR3A/$Tag/runs"
$stamp=(Get-Content "C:/Temp/TLR3A/$Tag/stamp.txt" -Raw).Trim()
$exe='C:/Users/Hasee/Desktop/projekt/TerraLab-NY-2027-Win64-R3-Play/Game/Binaries/Win64/Game.exe'
if($Id -notmatch '^[A-Za-z0-9_-]+$'){throw 'bad id'}
$out="$root/$Id"
$user="$out/user"
if($Shared){
 if($Shared -notmatch '^Cold[0-9]+$' -or !$Test.StartsWith("WMS.01C.ColdProcess")){throw 'cold scope'}
 $user="$root/$Shared/user"
 $env:WMS01C_COLD_ROOT="$user/Saved/WmsCopperTests/Restore"
 $env:WMS01C_COLD_WORLD='ColdWorld'
 $env:WMS01C_COLD_ZONE='ColdZone'
}
if(Test-Path $out){throw 'occupied'}
$mtx=[Threading.Mutex]::new($false,'Global\GameProject_UE_BuildTest')
$owned=$false
try {
 $owned=$mtx.WaitOne(0)
 if(!$owned){exit 10}
 if(Get-Process UnrealEditor*,UnrealBuildTool,LiveCodingConsole,cl,Game -ErrorAction SilentlyContinue){throw 'busy'}
 if((Get-FileHash $exe).Hash -ne (Get-Content "C:/Temp/TLR3A/$Tag/exe.sha256" -Raw).Trim()){throw 'binary mismatch'}
 New-Item -ItemType Directory -Path $out | Out-Null
 if($FileInput){$Cmd=[IO.File]::ReadAllText("$root/$Id.commands").Trim()}
 if($Test){$Cmd=if($Cmd -eq 'quit'){"Automation RunTests $Test;quit"}else{"$Cmd,Automation RunTests $Test;quit"}}
 $arg="-d3d12 -windowed -ResX=1280 -ResY=720 -ForceRes -RenderOffScreen -nosound -unattended -nopause -NoSplash -UserDir=$user -abslog=$out/game.log"
 if($Id -notmatch '^[FV]'){$arg+=' -TerraTrace'}
 if($Id.StartsWith('N')){$arg+=' -benchmark -fps=60'}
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
 $info=[ordered]@{id=$Id;pid=$p.Id;stamp=$stamp;verified=$s.Contains("R3_BUILD R3 $stamp ");start=$start.ToString('o');duration=((Get-Date)-$start).TotalSeconds;exit=$p.ExitCode;map=$s.Contains('PLAYABLE TerraLab director ready');d3d=$s.Contains('Chosen D3D12 Adapter');fault=($s -match 'Ensure condition failed|Fatal error:|Unhandled Exception');test=$Test}
 if($Test -and (Test-Path "$out/report/index.json")){$info['state']=((Get-Content "$out/report/index.json" -Raw | ConvertFrom-Json).tests | Where-Object fullTestPath -eq $Test).state}
 $info | ConvertTo-Json -Compress | Tee-Object "$out/run.json"
 if(!$info.verified -or $p.ExitCode -or $info.fault -or !$info.map -or !$info.d3d -or ($Test -and $info.state -ne 'Success')){exit 1}
}finally{if($owned){$mtx.ReleaseMutex()};$mtx.Dispose()}
