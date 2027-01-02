param([Parameter(Mandatory=$true)][string]$Out)
$ErrorActionPreference='Stop'
$vc=(Get-ChildItem "$env:ProgramFiles/Microsoft Visual Studio/*/*/VC/Auxiliary/Build/vcvars64.bat"|Select-Object -Last 1).FullName
if(!$vc){throw 'vcvars64 not found'}
$src=(Resolve-Path "$PSScriptRoot/../../Game/Source/Game").Path
$dir=(New-Item -ItemType Directory -Path $Out).FullName
Push-Location $dir
try{
    $envDump=cmd.exe /d /c ('"'+$vc+'" >nul && set')
    foreach($line in $envDump){if($line -match '^([^=]+)=(.*)$'){Set-Item -LiteralPath ('Env:'+$Matches[1]) -Value $Matches[2]}}
    & cl.exe /nologo /std:c++20 /utf-8 /EHsc /O2 /I"$src" /D_CRT_SECURE_NO_WARNINGS "$PSScriptRoot/ReceiptLoad.cpp" "$src/WorldSimNative/WorldSimDedupIndex.cpp" "$src/WorldSimNative/WorldSimDedupPlatform.cpp" "$src/WorldSimNative/WorldSimPersistWorker.cpp"
    if($LASTEXITCODE){throw 'MSVC'}
    & ./ReceiptLoad.exe "$dir/store" 2>&1 | Tee-Object -FilePath load.txt
    if($LASTEXITCODE){throw "Load error $LASTEXITCODE"}
}finally{Pop-Location}
