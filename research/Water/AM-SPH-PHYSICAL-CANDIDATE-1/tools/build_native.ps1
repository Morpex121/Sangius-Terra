param(
    [string]$BuildDir = "C:\Users\Hasee\AppData\Local\Temp\opencode\am-sph-cand",
    [string]$LogPath = ""
)
$ErrorActionPreference = "Stop"
$here = Split-Path -Parent $MyInvocation.MyCommand.Path
$gateDir = Split-Path -Parent $here
$cand = Join-Path $gateDir "candidate"
New-Item -ItemType Directory -Force -Path $BuildDir | Out-Null
if (-not $LogPath) { $LogPath = Join-Path $gateDir "evidence\native-build.log" }
$vcvars = "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat"
if (-not (Test-Path $vcvars)) { throw "vcvars64.bat not found" }
$out = @()
foreach ($target in @("candidate_tests", "research_runner")) {
    $cmd = "call `"$vcvars`" >nul && cl /nologo /std:c++17 /O2 /EHsc /W4 /Fe:`"$BuildDir\$target.exe`" /Fo:`"$BuildDir\\`" `"$cand\sph_candidate.cpp`" `"$cand\$target.cpp`""
    $lines = cmd /c $cmd 2>&1
    $code = $LASTEXITCODE
    $out += $lines
    $out += "TARGET=$target EXIT=$code"
    if ($code -ne 0) {
        $out | Out-File -FilePath $LogPath -Encoding utf8
        throw "native compile failed for $target exit=$code"
    }
}
$out | Out-File -FilePath $LogPath -Encoding utf8
exit 0
