param([Parameter(Mandatory=$true)][string]$Build)
$ErrorActionPreference='Stop'
$root=(Resolve-Path "$PSScriptRoot/../..").Path
$src=(Resolve-Path "$root/../SPF-StateFix").Path
if ((git -C $src rev-parse HEAD) -ne '9245bcf8ea241968017a86b0cc3226e7ac61d6d7' -or (git -C $src status --porcelain)) {throw 'SPF pin mismatch'}
$cm='C:/Program Files (x86)/Microsoft Visual Studio/18/BuildTools/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe'
function Invoke-CentralCMake {
    & $cm @args
    if ($LASTEXITCODE) {throw 'CMake failed'}
}
function Save-CentralCheckpoint {
    powershell -ExecutionPolicy Bypass -File "$root/tools/ue/snapshot.ps1"
    if ($LASTEXITCODE) {throw 'snapshot failed'}
}
Save-CentralCheckpoint
Invoke-CentralCMake -S "$src/Core" -B "$Build/core" -G 'Visual Studio 18 2026' -A x64
Invoke-CentralCMake --build "$Build/core" --config Release --target spf_core --parallel 3
Invoke-CentralCMake --install "$Build/core" --config Release --prefix "$Build/pkg"
Save-CentralCheckpoint
Invoke-CentralCMake -S $PSScriptRoot -B "$Build/tests" -G 'Visual Studio 18 2026' -A x64 "-DSPF_SRC=$src" "-DCMAKE_PREFIX_PATH=$Build/pkg" "-DSangiusPhysicsCore_DIR:PATH=$Build/pkg/lib/cmake/SangiusPhysicsCore"
Invoke-CentralCMake --build "$Build/tests" --config Release --parallel 2
$catalog="$Build/pkg/share/spf/materials.csv"
if ((Get-FileHash $catalog).Hash -ne '4d1e1bbb3b743a708445640bb374fa2e36d39ca77a4e2971c84b5c19acaf8a69') {throw 'SPF data mismatch'}
foreach($n in 'audit','baseline','branches') {
    & "$Build/tests/Release/$n.exe" $catalog
    if($LASTEXITCODE){throw "$n failed"}
}
$out="$root/Game/Saved/Central"
New-Item -ItemType Directory -Force $out | Out-Null
Copy-Item -LiteralPath $catalog,"$Build/tests/Release/CentralCatalog.dll" -Destination $out
$env:TL_CATALOG_DLL_SHA256=(Get-FileHash "$out/CentralCatalog.dll").Hash
Write-Output "TL_CATALOG_DLL_SHA256=$env:TL_CATALOG_DLL_SHA256"
