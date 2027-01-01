param([Parameter(Mandatory=$true)][string]$Out,[string]$Client="",[switch]$SkipLegacy)
$ErrorActionPreference='Stop'
$root=(Resolve-Path "$PSScriptRoot/../..").Path
$dir=(New-Item -ItemType Directory -Path $Out -ErrorAction Stop).FullName
if($dir -notlike '*WorldProbe-*'){throw 'use a new WorldProbe- directory'}
$mutex=[Threading.Mutex]::new($false,'Global\GameProject_UE_BuildTest')
if(!$mutex.WaitOne(0)){throw 'UE busy'}
try{
 $bin='C:/Program Files/Epic Games/UE_5.8/Engine/Binaries/Win64/UnrealEditor-Cmd.exe'
 $entry='"'+$root+'/Game/Game.uproject" '
 if($Client){$bin=(Resolve-Path -LiteralPath $Client).Path;$entry=''}
 if(Get-Process UnrealEditor*,Game,LiveCodingConsole,UnrealBuildTool,cl -ErrorAction SilentlyContinue){throw 'busy'}
 $results=@{}
 foreach($v in 'kept','cut','legacy'){
  if($v -eq 'legacy' -and $SkipLegacy){continue}
  $stages=if($v -eq 'legacy'){4,5}else{1,2,3}
  foreach($phase in $stages){
   $tag="$v-$phase"
   $user=if($phase -eq 1){"$dir/$v-direct"}else{"$dir/$v-slot"}
   $flags=if($phase -ne 4){' -TerraFirebreak'}else{''}
   if($v -eq 'cut'){$flags+=' -GroveCut'}
   $argsUE=$entry+'/Game/SangiusTerra/L_TerraLab -game -DisablePlugins=Monolith -d3d12 -windowed -ResX=1280 -ResY=720 -TerraWorldSave -TerraFord -TerraLiveWater -TerraSteamDrive -fixedseed -nosound -NoSplash -RenderOffScreen -unattended -nopause -UserDir="'+$user+'" -TerraFirebreakProbe -GrovePhase='+$phase+$flags+' -abslog="'+$dir+'/'+$tag+'.log" -ReportExportPath="'+$dir+'/'+$tag+'" -ExecCmds="Automation RunTests Game.Central.Firebreak;quit"'
   Write-Output "START $tag"
   $p=Start-Process -FilePath $bin -ArgumentList $argsUE -PassThru -WindowStyle Hidden
   if(!$p.WaitForExit(360000)){throw "timeout $($p.Id)"}
   $t=(Get-Content "$dir/$tag/index.json" -Raw -Encoding UTF8|ConvertFrom-Json).tests
   if($p.ExitCode -or @($t).Count -ne 1 -or $t[0].fullTestPath -ne 'Game.Central.Firebreak' -or $t[0].state -ne 'Success' -or $t[0].errors){throw "failed $tag exit $($p.ExitCode)"}
   $lines=@($t[0].entries.event|Where-Object message -like 'GROVE_*'|Select-Object -ExpandProperty message)
   foreach($line in $lines){Write-Output $line}
   if($phase -le 3){
    $results[$tag]=$lines[-1]
    if($phase -eq 3){
     if(!$results["$v-1"] -or $results["$v-1"] -cne $results[$tag]){throw "continuity $tag"}
     if(!$results["$v-2"] -or $results["$v-2"].Replace('GROVE_SAVE','GROVE_LOAD') -cne $lines[0]){throw "checkpoint $tag"}
    }
   }
   Write-Output "PASS $tag"
  }
 }
 if($results['cut-3'] -ceq $results['kept-3']){throw 'causality'}
 $results|ConvertTo-Json|Set-Content "$dir/comparison.json" -Encoding UTF8
 Write-Output 'PASS continuity and causality'
}finally{$mutex.ReleaseMutex();$mutex.Dispose()}