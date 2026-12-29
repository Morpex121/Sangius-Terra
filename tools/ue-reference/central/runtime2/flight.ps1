$ErrorActionPreference='Stop'
Set-Location (Resolve-Path "$PSScriptRoot/../../..")
if ((git branch --show-current) -ne 'codex/central-integration-1'){throw 'wrong checkout'}
if(Test-Path Game/Saved/SaveGames/*.sav){throw 'existing saves'}
$env:TL_SYNC_ROOT=Join-Path (Get-Location) ("Game/Saved/WmsCopperTests/Flight-"+[guid]::NewGuid().ToString('N'))
$env:TL_CATALOG_DLL_SHA256='08953211B61E992109AEF79C0286EE4F048D5655EACD703D2D03CEBE21E2D7E5'
$ids=@()
Write-Output $env:TL_SYNC_ROOT
foreach ($phase in 'write','restore') {
 if(Get-Process UnrealEditor*,UnrealBuildTool,LiveCodingConsole,cl -ErrorAction SilentlyContinue){throw 'busy'}
 $env:TL_SYNC_PHASE=$phase
 powershell -ExecutionPolicy Bypass -File tools/ue/snapshot.ps1
 if($LASTEXITCODE){exit 2}
 powershell -ExecutionPolicy Bypass -File tools/ue/build_ue.ps1 -LockWaitSeconds 0 -Tests WMS.Sync.Flight | Tee-Object -Variable lines
 if($LASTEXITCODE){exit $LASTEXITCODE}
 if($lines[-1] -notmatch 'RESULT=0 .*run-(\d{8}-\d{6})'){throw 'missing report'}
 $ids+=$Matches[1]
}
python -B "$PSScriptRoot/flight.py" $env:TL_SYNC_ROOT $ids[0] $ids[1]
exit $LASTEXITCODE
