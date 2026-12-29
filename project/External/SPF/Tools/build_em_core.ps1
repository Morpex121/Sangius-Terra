# Additive builder for the standalone electromagnetic foundation reference targets.
# Keeps Tools/build_core.ps1 byte-identical to prior gates (convex fast path preserved).
param([switch]$WithDebug)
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
& $cmake -S $core -B $build -G "Visual Studio 18 2026" -A x64
if ($LASTEXITCODE -ne 0) { Write-Error "cmake configure failed ($LASTEXITCODE)"; exit $LASTEXITCODE }
& $cmake --build $build --config Release --parallel
if ($LASTEXITCODE -ne 0) { Write-Error "cmake build failed ($LASTEXITCODE)"; exit $LASTEXITCODE }
New-Item -ItemType Directory -Force -Path $bin | Out-Null
$targets = @(
  @("spf-electrostatics-driver.exe", "spf-electrostatics-driver.exe"),
  @("spf_electrostatics_tests.exe", "spf_electrostatics_tests.exe"),
  @("spf-magnetostatics-driver.exe", "spf-magnetostatics-driver.exe"),
  @("spf_magnetostatics_tests.exe", "spf_magnetostatics_tests.exe"),
  @("spf-circuit-driver.exe", "spf-circuit-driver.exe"),
  @("spf_circuit_tests.exe", "spf_circuit_tests.exe"),
  @("spf-induction-driver.exe", "spf-induction-driver.exe"),
  @("spf_induction_tests.exe", "spf_induction_tests.exe"),
  @("spf-electromechanical-driver.exe", "spf-electromechanical-driver.exe"),
  @("spf_electromechanical_tests.exe", "spf_electromechanical_tests.exe"),
  @("spf-eddy-current-driver.exe", "spf-eddy-current-driver.exe"),
  @("spf_eddy_current_tests.exe", "spf_eddy_current_tests.exe"),
  @("spf-finite-magnet-driver.exe", "spf-finite-magnet-driver.exe"),
  @("spf_finite_magnet_tests.exe", "spf_finite_magnet_tests.exe"),
  @("spf-finite-magnet-bench.exe", "spf-finite-magnet-bench.exe"),
  @("spf-eddy-current-bench.exe", "spf-eddy-current-bench.exe"),
  @("spf-magnetic-materials-driver.exe", "spf-magnetic-materials-driver.exe"),
  @("spf_magnetic_materials_tests.exe", "spf_magnetic_materials_tests.exe"),
  @("spf-magnetic-materials-bench.exe", "spf-magnetic-materials-bench.exe"),
  @("spf-rlc-driver.exe", "spf-rlc-driver.exe"),
  @("spf_rlc_tests.exe", "spf_rlc_tests.exe"),
  @("spf-rlc-bench.exe", "spf-rlc-bench.exe"),
  @("spf-finite-storage-driver.exe", "spf-finite-storage-driver.exe"),
  @("spf_finite_storage_tests.exe", "spf_finite_storage_tests.exe"),
  @("spf-finite-storage-bench.exe", "spf-finite-storage-bench.exe"),
  @("spf-spatial-thermal-driver.exe", "spf-spatial-thermal-driver.exe"),
  @("spf_spatial_thermal_tests.exe", "spf_spatial_thermal_tests.exe"),
  @("spf-spatial-thermal-bench.exe", "spf-spatial-thermal-bench.exe"),
  @("spf-stateful-facade-driver.exe", "spf-stateful-facade-driver.exe"),
  @("spf_stateful_facade_tests.exe", "spf_stateful_facade_tests.exe"),
  @("spf-stateful-facade-bench.exe", "spf-stateful-facade-bench.exe"),
  @("spf_integration_contract_tests.exe", "spf_integration_contract_tests.exe")
)
foreach ($pair in $targets) {
  $src = Join-Path $build ("Release/" + $pair[0])
  if (Test-Path $src) {
    Copy-Item $src (Join-Path $bin $pair[1]) -Force
    Write-Host ("Built Core/bin/" + $pair[1])
  }
}
if ($WithDebug) {
  & $cmake --build $build --config Debug --parallel
  if ($LASTEXITCODE -ne 0) { Write-Error "cmake Debug build failed ($LASTEXITCODE)"; exit $LASTEXITCODE }
  foreach ($pair in $targets) {
    if ($pair[0] -like "*_tests.exe") {
      $src = Join-Path $build ("Debug/" + $pair[0])
      if (Test-Path $src) {
        $dst = Join-Path $bin ($pair[1] -replace "\.exe$", "_debug.exe")
        Copy-Item $src $dst -Force
        Write-Host ("Built Core/bin/" + (Split-Path $dst -Leaf))
      }
    }
  }
}
foreach ($pair in $targets) {
  if ($pair[0] -like "*_tests.exe") {
    $exe = Join-Path $bin $pair[1]
    if (Test-Path $exe) {
      & $exe
      if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    }
  }
}
