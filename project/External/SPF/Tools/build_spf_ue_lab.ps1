# GUARDED UE host builder for SPF-UE-RUNTIME-VALIDATION-1.
# Heavy UE work is forbidden until owner explicitly allocates the SPF-UE-Lab slot.
param(
  [switch]$OwnerSlotAllocated,
  [string]$HostDir = "C:/Users/Hasee/Desktop/projekt/SPF-UE-Lab",
  [string]$LogPath = ""
)
$ErrorActionPreference = "Stop"
if (-not $OwnerSlotAllocated) {
  Write-Output "BLOCKED_OWNER_SLOT: explicit owner allocation of SPF-UE-Lab heavy build slot required; no UE build/run executed."
  exit 20
}
$root = Split-Path -Parent $PSScriptRoot
$ue = "C:/Program Files/Epic Games/UE_5.8"
$buildBat = Join-Path $ue "Engine/Build/BatchFiles/Build.bat"
$uproject = Join-Path $HostDir "SPFUELab.uproject"
if (-not (Test-Path $buildBat)) { Write-Output "BLOCKED_UE_INSTALL_MISSING"; exit 21 }
if (-not (Test-Path $uproject)) {
  & python -X utf8 (Join-Path $root "Tools/prepare_spf_ue_lab.py") --host-dir $HostDir
  if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}
if (-not $LogPath) { $LogPath = Join-Path $env:TEMP "spf-ue-lab-build.log" }
# Refuse if foreign/active UE build/edit processes are present; never kill them.
$active = Get-Process | Where-Object { $_.ProcessName -match "UnrealEditor|LiveCoding|MSBuild|ShaderCompileWorker|ShaderCompileJobCache" }
if ($active) {
  Write-Output "BLOCKED_ACTIVE_PROCESSES:"
  $active | Select-Object ProcessName,Id | Format-Table -AutoSize | Out-String | Write-Output
  exit 22
}
$args = @("SPFUELabEditor", "Win64", "Development", "-Project=$uproject", "-WaitMutex")
& $buildBat @args 2>&1 | Tee-Object -FilePath $LogPath
exit $LASTEXITCODE
