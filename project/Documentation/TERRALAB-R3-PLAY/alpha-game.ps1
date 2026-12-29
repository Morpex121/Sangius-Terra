param([Parameter(Mandatory)][string]$Id,[Parameter(Mandatory)][string]$Commands)
$ErrorActionPreference='Stop'
if($Id -notmatch '^[A-Za-z0-9]+$'){throw 'bad id'}
$dir="C:/Temp/TLR3A/$Id"
if(Test-Path $dir){throw 'occupied'}
$editor='C:/Program Files/Epic Games/UE_5.8/Engine/Binaries/Win64/UnrealEditor.exe'
$project=(Resolve-Path Game/Game.uproject).Path
$m=[Threading.Mutex]::new($false,'Global\GameProject_UE_BuildTest')
$own=$false
try {
 $own=$m.WaitOne(0)
 if(!$own){exit 10}
 if(Get-Process UnrealEditor*,Game,UnrealBuildTool,cl,LiveCodingConsole -ErrorAction SilentlyContinue){throw 'busy'}
 $seq=(Get-Content -LiteralPath $Commands -Raw).Trim()
 $a="`"$project`" /Game/SangiusTerra/L_TerraLab -game -d3d12 -windowed -ResX=1280 -ResY=720 -ForceRes -RenderOffScreen -nosound -unattended -nopause -NoSplash -UserDir=$dir/user -abslog=$dir/game.log -TerraGeboProbe -benchmark -fps=60 -ExecCmds=`"$seq`""
 if($a.Length -gt 15000){throw 'long'}
 New-Item -ItemType Directory $dir|Out-Null
 $a|Set-Content "$dir/args.txt"
 git rev-parse HEAD|Set-Content "$dir/head.txt"
 $p=Start-Process -FilePath $editor -ArgumentList $a -WindowStyle Hidden -PassThru
 if(!$p.WaitForExit(240000)){throw "timeout $($p.Id)"}
 $log=Get-Content "$dir/game.log" -Raw
 Write-Output "$Id PID=$($p.Id) exit=$($p.ExitCode)"
 if($p.ExitCode -or $log -notmatch 'PLAYABLE TerraLab director ready' -or $log -notmatch 'Chosen D3D12 Adapter' -or $log -match 'Ensure condition failed|Fatal error:|Unhandled Exception'){throw 'runtime'}
}finally{if($own){$m.ReleaseMutex()};$m.Dispose()}
