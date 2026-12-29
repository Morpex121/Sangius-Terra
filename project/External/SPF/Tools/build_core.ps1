# Build the independent SPF C++ core with CMake (Visual Studio generator).
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$core = Join-Path $root "Core"
$build = Join-Path $core "build"
$bin = Join-Path $core "bin"
$cmakeCandidates = @(
  "cmake",
  "C:/Program Files (x86)/Microsoft Visual Studio/18/BuildTools/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe",
  "C:/Program Files (x86)/Microsoft Visual Studio/18/Community/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe",
  "C:/Program Files/Microsoft Visual Studio/2022/Community/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe",
  "C:/Program Files/Microsoft Visual Studio/2022/BuildTools/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe"
)
$cmake = $null
foreach ($c in $cmakeCandidates) {
  try {
    $resolved = Get-Command $c -ErrorAction Stop
    $cmake = $resolved.Source
    break
  } catch {
    if ($c -ne "cmake" -and (Test-Path $c)) { $cmake = $c; break }
  }
}
if (-not $cmake) { Write-Error "cmake not found"; exit 1 }
Write-Host "Using cmake: $cmake"
& $cmake -S $core -B $build -G "Visual Studio 18 2026" -A x64
if ($LASTEXITCODE -ne 0) { Write-Error "cmake configure failed ($LASTEXITCODE)"; exit $LASTEXITCODE }
& $cmake --build $build --config Release --parallel
if ($LASTEXITCODE -ne 0) { Write-Error "cmake build failed ($LASTEXITCODE)"; exit $LASTEXITCODE }
New-Item -ItemType Directory -Force -Path $bin | Out-Null
Copy-Item (Join-Path $build "Release/spf-core.exe") (Join-Path $bin "spf-core.exe") -Force
Copy-Item (Join-Path $build "Release/spf_core_tests.exe") (Join-Path $bin "spf_core_tests.exe") -Force
Copy-Item (Join-Path $build "Release/spf_representation_tests.exe") (Join-Path $bin "spf_representation_tests.exe") -Force
Copy-Item (Join-Path $build "Release/spf_property_tests.exe") (Join-Path $bin "spf_property_tests.exe") -Force
Copy-Item (Join-Path $build "Release/spf_thermal_snapshot_tests.exe") (Join-Path $bin "spf_thermal_snapshot_tests.exe") -Force
Copy-Item (Join-Path $build "Release/spf-matter-separation-driver.exe") (Join-Path $bin "spf-matter-separation-driver.exe") -Force
Copy-Item (Join-Path $build "Release/spf_matter_separation_tests.exe") (Join-Path $bin "spf_matter_separation_tests.exe") -Force
Write-Host "Built Core/bin/spf-core.exe, spf_core_tests.exe, spf_representation_tests.exe, spf_property_tests.exe, spf_thermal_snapshot_tests.exe, spf-matter-separation-driver.exe and spf_matter_separation_tests.exe"
& (Join-Path $bin "spf_core_tests.exe")
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& (Join-Path $bin "spf_representation_tests.exe")
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& (Join-Path $bin "spf_property_tests.exe")
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& (Join-Path $bin "spf_thermal_snapshot_tests.exe")
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& (Join-Path $bin "spf_matter_separation_tests.exe")
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
