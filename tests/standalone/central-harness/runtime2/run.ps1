param([Parameter(Mandatory)][string]$Native,[switch]$Full,[switch]$Fehu)
$ErrorActionPreference='Stop'
Set-Location (Resolve-Path "$PSScriptRoot/../../..")
$branch=git branch --show-current
$opts=@()
if($branch -eq 'codex/r3-alpha1-integration' -and (Split-Path $PWD -Leaf) -eq 'Game-R3A'){
 git merge-base --is-ancestor 2af156c0 HEAD
 if($LASTEXITCODE){throw 'unexpected history'}
 powershell -NoProfile -ExecutionPolicy Bypass -File tools/central/r3a_systems.ps1 -Native $Native -PreflightOnly
 if($LASTEXITCODE){throw 'invalid input'}
 $opts+='-WithoutMonolith'
}elseif($branch -ne 'codex/central-integration-1'){throw 'wrong checkout'}
if(Test-Path Game/Saved/SaveGames/*.sav){throw 'existing saves'}
$folder='Dry-'+[guid]::NewGuid().ToString('N')
$env:WMS01C_COLD_ROOT=Join-Path (Get-Location) "Game/Saved/WmsCopperTests/$folder"
$env:WMS01C_COLD_WORLD='ColdWorld'
$env:WMS01C_COLD_ZONE='ColdZone'
$env:WMS01C_EXT_WRITER=(Resolve-Path "$Native/build/Release/ext_writer.exe").Path
$env:WMS01C_EXT_FIXTURE=(Resolve-Path "$Native/pin2/tests/effective/fixtures/valid/cut_tombstone_v11.json").Path
$env:TL_CATALOG_DLL_SHA256='08953211B61E992109AEF79C0286EE4F048D5655EACD703D2D03CEBE21E2D7E5'
$env:TL_DRY_FEHU=if($Fehu){'1'}else{'0'}
$ids=@()
foreach ($i in 1,2) {
 if(Get-Process UnrealEditor*,UnrealBuildTool,LiveCodingConsole,cl -ErrorAction SilentlyContinue){throw 'busy'}
 $env:TL_DRY_PHASE=if($i -eq 1){'genesis'}else{'restore'}
 $names="WMS.Runtime2.DryPair+WMS.01C.ColdProcessRestorePhase$i"
 if($Full -and $i -eq 1){$names=(Get-Content "$PSScriptRoot/genesis.txt") -join '+'}
 powershell -ExecutionPolicy Bypass -File tools/ue/snapshot.ps1
 if($LASTEXITCODE){exit 2}
 powershell -ExecutionPolicy Bypass -File tools/ue/build_ue.ps1 -LockWaitSeconds 0 @opts -Tests $names | Tee-Object -Variable lines
 if($LASTEXITCODE){exit $LASTEXITCODE}
 if($lines[-1] -notmatch 'RESULT=0 .*run-(\d{8}-\d{6})'){throw 'missing report'}
 $ids+=$Matches[1]
}
$extra=@()
if($Fehu){$extra+='--fehu'}
if($Full){$extra+='--full'}
python -B "$PSScriptRoot/compare.py" $folder $ids[0] $ids[1] @extra
exit $LASTEXITCODE
