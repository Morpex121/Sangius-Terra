param([string]$Tag='C2')
$ErrorActionPreference='Stop'
$root="C:/Temp/TLR3A/$Tag/runs"
foreach($id in 'FIdle1','FIdle2','FIdle3','FMix1','FMix2','FMix3','GInner1','GOuter1','EIce1','I1JournalInput','I1R3Fresh','I1R3Radius','W1Phase1','W1Phase2'){
 if(Test-Path "$root/$id"){throw "already exists $id"}
 $a=@('-File',"$PSScriptRoot/run.ps1",'-Id',$id,'-Tag',$Tag)
 if($id.StartsWith('I1')){
  $a+=@('-Test',('Game.Central.'+$id.Substring(2)))
 }elseif($id.StartsWith('W1')){
  $a+=@('-Test',('WMS.01C.ColdProcessRestore'+$id.Substring(2)),'-Shared','Cold1')
 }else{
  Copy-Item -LiteralPath "C:/Temp/TLR3A/A1/runs/$id.commands" -Destination "$root/$id.commands"
  $a+='-FileInput'
 }
 & pwsh @a
 if($LASTEXITCODE){exit $LASTEXITCODE}
}
