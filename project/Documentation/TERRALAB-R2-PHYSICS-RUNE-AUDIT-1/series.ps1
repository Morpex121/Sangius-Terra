param([int]$Round=1,[ValidateSet('plan','keys')][string]$Cases='plan')
$ErrorActionPreference='Stop'
$root='C:/Temp/TLRA-01'
$schedule=Get-Content "$root/$Cases.json" -Raw | ConvertFrom-Json -AsHashtable
if($Round -notin 1,2,3){throw 'bad round'}
foreach($case in $schedule.Keys){
 if((Get-PSDrive C).Free -lt 4GB){throw 'free space guard'}
 $id=$case+'r'+$Round
 if(Test-Path "$root/$id/run.json"){
  $old=Get-Content "$root/$id/run.json" -Raw | ConvertFrom-Json
  if($old.exit -or $old.fault -or !$old.map -or !$old.d3d){throw "inspect $id"}
  continue
 }
 & "$PSScriptRoot/run.ps1" -Id $id -FileInput
 if($LASTEXITCODE){exit $LASTEXITCODE}
}
