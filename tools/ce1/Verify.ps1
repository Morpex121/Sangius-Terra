param([Parameter(Mandatory=$true)][string]$Native)
$ErrorActionPreference='Stop'
Set-Location (Resolve-Path "$PSScriptRoot/../..")
$prior=@($env:WMS01C_EXT_WRITER,$env:WMS01C_EXT_FIXTURE,$env:TL_CATALOG_DLL_SHA256)
try{
    $env:WMS01C_EXT_WRITER=(Resolve-Path "$Native/build/Release/ext_writer.exe").Path
    $env:WMS01C_EXT_FIXTURE=(Resolve-Path "$Native/pin2/tests/effective/fixtures/valid/cut_tombstone_v11.json").Path
    $env:TL_CATALOG_DLL_SHA256='08953211B61E992109AEF79C0286EE4F048D5655EACD703D2D03CEBE21E2D7E5'
    if((Get-FileHash $env:WMS01C_EXT_WRITER).Hash -ne '71F22FB35ACF8BC74D2F613D434B2A29B6F47CB18A2A699377200C14FE7F77D4'){throw 'writer pin'}
    if((Get-FileHash $env:WMS01C_EXT_FIXTURE).Hash -ne '065C63459A6B9EBBAF5ACFB8A308E6E8E65A4D63A01CBC6A07375620D4CFF650'){throw 'fixture pin'}
    if((Get-FileHash Game/Saved/Central/CentralCatalog.dll).Hash -ne $env:TL_CATALOG_DLL_SHA256){throw 'catalog pin'}
    $names=Get-Content "$PSScriptRoot/Tests.txt"
    & ./tools/ue/snapshot.ps1
    if($LASTEXITCODE){throw 'snapshot'}
    git rev-parse HEAD
    & ./tools/ue/build_ue.ps1 -WithoutMonolith -Tests ($names -join '+')
    if($LASTEXITCODE){throw "UE $LASTEXITCODE"}
}finally{
    $env:WMS01C_EXT_WRITER,$env:WMS01C_EXT_FIXTURE,$env:TL_CATALOG_DLL_SHA256=$prior
}
