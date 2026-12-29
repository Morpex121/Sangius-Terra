# Explicit local integration gate. No production config changes.
param([string]$Source,[string]$Native='C:/Temp/TLRuntime2-3cd59ad4',[switch]$PreflightOnly)
$ErrorActionPreference='Stop'
Set-Location (Resolve-Path "$PSScriptRoot/../..")
if(!$Source){$Source='../Game/Game/Saved/Central'}
$dir='Game/Saved/Central'
$pins=@{
 'CentralCatalog.dll'='08953211B61E992109AEF79C0286EE4F048D5655EACD703D2D03CEBE21E2D7E5'
 'materials.csv'='4D1E1BBB3B743A708445640BB374FA2E36D39CA77A4E2971C84B5C19ACAF8A69'
 'R2-1.wms'='1544099F829AD4687D59516A3C581205F828E8D6A55ECC35CD6DB87F0AB4F941'
 'R2-2.wms'='0B1C5722A960035435449D93881E4CAB3CE2A81DC2ED2F2F7896F169D1E19E8D'
}
if(Test-Path 'Game/Saved/SaveGames/*.sav'){throw 'existing saves'}
if(Get-Process UnrealEditor*,Game,LiveCodingConsole,UnrealBuildTool,cl -ErrorAction SilentlyContinue){throw 'busy'}
foreach($parent in 'Game','Game/Saved',$dir){
 if((Test-Path $parent) -and (Get-Item $parent).LinkType){throw "linked directory $parent"}
}
[IO.Directory]::CreateDirectory((Join-Path $PWD $dir))|Out-Null
foreach($name in $pins.Keys){
 $to=Join-Path $dir $name
 if(!(Test-Path -LiteralPath $to)){
  $from=Join-Path $Source $name
  if((Get-FileHash -LiteralPath $from).Hash -ne $pins[$name]){throw "wrong source $name"}
  [IO.File]::Copy((Resolve-Path -LiteralPath $from).Path,(Join-Path $PWD $to),$false)
 }
 if((Get-Item $to).LinkType -or (Get-FileHash -LiteralPath $to).Hash -ne $pins[$name]){throw "wrong fixture $name"}
}
$names=@(Get-Content "$PSScriptRoot/tests.txt","$PSScriptRoot/r3a_systems.txt"|Where-Object {$_}|Sort-Object -Unique)
$writer=(Resolve-Path "$Native/build/Release/ext_writer.exe").Path
$fixture=(Resolve-Path "$Native/pin2/tests/effective/fixtures/valid/cut_tombstone_v11.json").Path
if((Get-FileHash $writer).Hash -ne '71F22FB35ACF8BC74D2F613D434B2A29B6F47CB18A2A699377200C14FE7F77D4'){throw 'writer pin'}
if((Get-FileHash $fixture).Hash -ne '065C63459A6B9EBBAF5ACFB8A308E6E8E65A4D63A01CBC6A07375620D4CFF650'){throw 'WMS fixture pin'}
if($PreflightOnly){Write-Output "Inputs verified for $($names.Count) tests, no UE process started";return}
$oldWriter=$env:WMS01C_EXT_WRITER
$oldFixture=$env:WMS01C_EXT_FIXTURE
$prior=$env:TL_CATALOG_DLL_SHA256
try{
 $env:WMS01C_EXT_WRITER=$writer
 $env:WMS01C_EXT_FIXTURE=$fixture
 $env:TL_CATALOG_DLL_SHA256=$pins['CentralCatalog.dll']
 python tools/central/r3_catalog.py
 if($LASTEXITCODE){throw 'catalog'}
 powershell -NoProfile -ExecutionPolicy Bypass -File tools/ue/snapshot.ps1
 if($LASTEXITCODE){throw 'snapshot'}
 powershell -NoProfile -ExecutionPolicy Bypass -File tools/ue/build_ue.ps1 -LockWaitSeconds 0 -WithoutMonolith -Tests ($names -join '+') | Tee-Object -Variable lines
 if($LASTEXITCODE){exit $LASTEXITCODE}
 if($lines[-1] -notmatch 'report=(.+index.json) log='){throw 'no report'}
 $report=Get-Content -LiteralPath $Matches[1] -Raw -Encoding UTF8|ConvertFrom-Json
 if((Compare-Object $names @($report.tests.fullTestPath)) -or @($report.tests|Where-Object {$_.state -ne 'Success' -or $_.errors}).Count){throw 'inventory or result mismatch'}
 foreach($name in $pins.Keys){if((Get-FileHash "$dir/$name").Hash -ne $pins[$name]){throw "fixture changed $name"}}
 "Verified $($names.Count) systems tests"
}finally{
 $env:TL_CATALOG_DLL_SHA256=$prior
 $env:WMS01C_EXT_WRITER=$oldWriter
 $env:WMS01C_EXT_FIXTURE=$oldFixture
}
