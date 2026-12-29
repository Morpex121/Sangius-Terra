param([Parameter(Mandatory)][ValidatePattern('^[a-zA-Z0-9]+$')][string]$Tag)
$ErrorActionPreference='Stop'
Set-Location (Resolve-Path "$PSScriptRoot/../..")
$branch=git branch --show-current
if($branch -eq 'codex/r3-alpha1-integration' -and (Split-Path $PWD -Leaf) -eq 'Game-R3A'){
 git merge-base --is-ancestor 7abb51be HEAD
 if($LASTEXITCODE){throw 'unexpected base'}
}elseif($branch -ne 'codex/central-integration-1'){throw 'wrong worktree'}
$mutex=[Threading.Mutex]::new($false,'Global\GameProject_UE_BuildTest')
$stampWritten=$false
$stampFile=Join-Path $PWD 'Game/Intermediate/TerraPackageStamp.txt'
$owned=$false
try {
 $owned=$mutex.WaitOne(0)
 if(!$owned){exit 10}
 if(Get-Process UnrealEditor*,UnrealBuildTool,LiveCodingConsole,cl,Game -ErrorAction SilentlyContinue){throw 'busy'}
 $root="C:/Temp/TLR3A/$Tag"
 if(Test-Path $root){throw 'occupied'}
 if((Get-PSDrive C).Free -lt 4GB){throw 'space'}
 python tools/central/r3_catalog.py
 if($LASTEXITCODE){throw 'catalog mismatch'}
 powershell -ExecutionPolicy Bypass -File tools/ue/snapshot.ps1
 if($LASTEXITCODE){throw 'snapshot'}
 if(git status --porcelain -- Game/Source Game/Config Game/Game.uproject Game/Content){throw 'source dirty'}
 New-Item -ItemType Directory $root | Out-Null
 $sha=git rev-parse HEAD
 $env:TERRA_R3_STAMP=$sha+'-'+(Get-Date -Format yyyyMMddHHmmss)
 $env:TERRA_R3_STAMP | Set-Content "$root/stamp.txt"
 if(Test-Path -LiteralPath $stampFile){throw 'unexpected package stamp'}
 $env:TERRA_R3_STAMP | Out-File -LiteralPath $stampFile -Encoding ascii -NoClobber
 $stampWritten=$true
 git status --short | Set-Content "$root/before.txt"
 $project=(Resolve-Path Game/Game.uproject).Path.Replace('\','/')
 $uat='C:/Program Files/Epic Games/UE_5.8/Engine/Build/BatchFiles/RunUAT.bat'
 & $uat BuildCookRun "-project=$project" -nop4 -unattended -platform=Win64 -clientconfig=Development -build -ubtargs=-NoUBTMakefiles -skipbuildeditor -cook -map=/Game/SangiusTerra/L_TerraLab -stage -pak -NoDebugInfo "-stagingdirectory=$root" *> "$root/uat.log"
 $rc=$LASTEXITCODE
 git status --short | Set-Content "$root/after.txt"
 Get-Content "$root/uat.log" -Tail 8
 if($rc){exit $rc}
 if((git rev-parse HEAD) -ne $sha -or (git status --porcelain -- Game/Source Game/Config Game/Game.uproject Game/Content)){throw 'source changed'}
 if(!(Test-Path "$root/Windows/Game/Binaries/Win64/Game.exe")){throw 'stage incomplete'}
 python -c "import sys,pathlib; sys.exit(0 if sys.argv[2].encode('utf-16le') in pathlib.Path(sys.argv[1]).read_bytes() else 1)" "$root/Windows/Game/Binaries/Win64/Game.exe" $env:TERRA_R3_STAMP
 if($LASTEXITCODE){throw 'stale binary stamp'}
}finally{
 if($stampWritten -and (Get-Content -LiteralPath $stampFile -Raw).Trim() -eq $env:TERRA_R3_STAMP){Remove-Item -LiteralPath $stampFile}
 if($owned){$mutex.ReleaseMutex()};$mutex.Dispose()
}
