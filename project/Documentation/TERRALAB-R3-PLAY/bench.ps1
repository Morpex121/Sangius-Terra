param([string]$Tag='B2')
$ErrorActionPreference='Stop'
$root="C:/Temp/TLR3A/$Tag/runs"
foreach($id in 'VOn1','VOff1','VOn2','VOff2','VOn3','VOff3','I1WaterInput','I1WorldKeys','I1SupportInput','NFire1','NShot1','NIdle1','NCold1','ECycle1','Kp11r1','Ks11r1'){
 if(Test-Path "$root/$id/run.json"){throw "already exists $id"}
 $a=@{Id=$id;Tag=$Tag}
 if($id.StartsWith('I1')){
  $a.Test="Game.Central."+$id.Substring(2)
  if($id -eq 'I1SupportInput'){$a.Support=$true}
 }else{$a.FileInput=$true}
 $argv=@('-File',"$PSScriptRoot/run.ps1",'-Id',$id,'-Tag',$Tag)
 if($a.Test){$argv+=@('-Test',$a.Test)}else{$argv+='-FileInput'}
 if($a.Support){$argv+='-Support'}
 & pwsh @argv
 if($LASTEXITCODE){exit $LASTEXITCODE}
}
