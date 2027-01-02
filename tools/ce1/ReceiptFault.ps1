param([Parameter(Mandatory=$true)][string]$LoadDir)
$ErrorActionPreference='Stop'
$vc=(Get-ChildItem "$env:ProgramFiles/Microsoft Visual Studio/*/*/VC/Auxiliary/Build/vcvars64.bat"|Select-Object -Last 1).FullName
$src=(Resolve-Path "$PSScriptRoot/../../Game/Source/Game").Path
$dir=(New-Item -ItemType Directory -Path "$LoadDir/Fault-$(Get-Date -Format HHmmss)").FullName
Push-Location $dir
try{
    $envDump=cmd.exe /d /c ('"'+$vc+'" >nul && set')
    foreach($line in $envDump){if($line -match '^([^=]+)=(.*)$'){Set-Item -LiteralPath ('Env:'+$Matches[1]) -Value $Matches[2]}}
    & cl.exe /nologo /std:c++20 /utf-8 /EHsc /O2 /I"$src" "$PSScriptRoot/ReceiptFault.cpp" ../WorldSimDedupIndex.obj ../WorldSimDedupPlatform.obj
    if($LASTEXITCODE){throw 'MSVC'}
    & ./ReceiptFault.exe "$dir/probe" crash
    if($LASTEXITCODE -ne 42){throw "crash setup $LASTEXITCODE"}
    foreach($i in 1,2){
        & ./ReceiptFault.exe "$dir/probe" reopen
        if($LASTEXITCODE){throw "reopen $LASTEXITCODE"}
    }
    [IO.File]::WriteAllText("$dir/probe/dedup.manifest","broken")
    & ./ReceiptFault.exe "$dir/probe" corrupt
    if($LASTEXITCODE){throw 'accepted corruption'}
    'FAULT PASS'
}finally{Pop-Location}
