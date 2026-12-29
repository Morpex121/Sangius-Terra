param([Parameter(Mandatory=$true)][string]$DllSha256)
$ErrorActionPreference='Stop'
$root=(Resolve-Path "$PSScriptRoot/../..").Path
$dir="$root/Game/Saved"
if ((Get-FileHash "$dir/Central/CentralCatalog.dll").Hash -ne $DllSha256) {throw 'catalog DLL pin mismatch'}
if (Test-Path "$dir/SaveGames/*.sav") {throw 'test slot already exists'}
if(Get-Process UnrealEditor*,LiveCodingConsole,UnrealBuildTool,cl -ErrorAction SilentlyContinue){throw 'conflicting process'}
$names=Get-Content "$PSScriptRoot/tests.txt"
$prior=$env:TL_CATALOG_DLL_SHA256
try {
    $env:TL_CATALOG_DLL_SHA256=$DllSha256
    powershell -ExecutionPolicy Bypass -File "$root/tools/ue/snapshot.ps1"
    if($LASTEXITCODE){throw 'snapshot failed'}
    $output=powershell -ExecutionPolicy Bypass -File "$root/tools/ue/build_ue.ps1" -LockWaitSeconds 0 -Tests ($names -join '+') | Tee-Object -Variable lines | Out-Host
    if($LASTEXITCODE){exit $LASTEXITCODE}
    if($lines[-1] -notmatch 'report=(.+index.json) log='){throw 'no report path'}
    $report=Get-Content -Raw -Encoding UTF8 $Matches[1] | ConvertFrom-Json
    if(Compare-Object $names @($report.tests.fullTestPath)){throw 'test inventory mismatch'}
} finally {
    $env:TL_CATALOG_DLL_SHA256=$prior
}
