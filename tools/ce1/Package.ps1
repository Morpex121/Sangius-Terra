param([string]$Label='CE1')
$ErrorActionPreference='Stop'
if($Label -notmatch '^\w{1,12}$'){throw 'bad label'}
$root=(Resolve-Path "$PSScriptRoot/../..").Path
Set-Location $root
$proj=(Resolve-Path Game/Game.uproject).Path
if((git branch --show-current) -ne 'integration/terralab-convergence-engine-1'){throw 'wrong branch'}
$mut=[Threading.Mutex]::new($false,'Global\GameProject_UE_BuildTest')
if(!$mut.WaitOne(0)){throw 'UE busy'}
try{
 if(Get-Process UnrealEditor*,Game,LiveCodingConsole,UnrealBuildTool,cl -ErrorAction SilentlyContinue){throw 'busy'}
 if((Get-PSDrive C).Free -lt 22GB){throw 'insufficient free disk'}
 python tools/central/r3_catalog.py
 if($LASTEXITCODE){throw 'catalog'}
 & ./tools/ue/snapshot.ps1
 if($LASTEXITCODE){throw 'snapshot'}
 if(git status --porcelain -- Game/Source Game/Content Game/Config Game/Game.uproject){throw 'source dirty'}
 $sha=git rev-parse HEAD
 $name="TerraLab-$Label-"+$sha.Substring(0,8)+'-'+(Get-Date -Format 'MMdd-HHmmss')
 $out=(New-Item -ItemType Directory -Path (Join-Path ([Environment]::GetFolderPath('Desktop')) $name)).FullName
 $dest=(New-Item -ItemType Directory -Path "$out/Build").FullName
 Write-Output "STAGE $out"
 $sha | Set-Content "$out/source.txt" -Encoding ASCII
 $uat="$env:ProgramFiles/Epic Games/UE_5.8/Engine/Build/BatchFiles/RunUAT.bat"
 & $uat BuildCookRun "-project=$proj" -nop4 -unattended -platform=Win64 -clientconfig=Development -build -ubtargs=-NoUBTMakefiles -skipbuildeditor -cook '-AdditionalCookerOptions=-ini:Engine:[SystemSettings]:r.Material.StripUnusedDefaultTextures=0 -DisablePlugins=Monolith' -map=/Game/SangiusTerra/L_TerraLab -stage -pak -package -NoDebugInfo "-stagingdirectory=$dest" *> "$out/uat.log"
 if($LASTEXITCODE){throw "UAT $LASTEXITCODE"}
 $exe=(Resolve-Path "$dest/Windows/Game/Binaries/Win64/Game.exe").Path
 if(!(Test-Path "$dest/Windows/Game.exe")){throw 'no bootstrap'}
 if((git rev-parse HEAD) -ne $sha){throw 'revision changed'}
 (Get-FileHash $exe).Hash | Set-Content "$out/client.sha256"
 $play='@echo off'+"`r`n"+'start "" "%~dp0Build\Windows\Game.exe" /Game/SangiusTerra/L_TerraLab -d3d12 -windowed -ResX=1280 -ResY=720 -TerraWorldSave -TerraFord -TerraLiveWater -TerraSteamDrive -TerraFirebreak -TerraAsyncSave -TerraReceiptIndex -TerraSupportWake -TerraFairWake -TerraArsCellCollect -UserDir="%LOCALAPPDATA%\TerraLab\'+$name+'"'
 $play|Set-Content "$out/Play-TerraLab.cmd" -Encoding ascii
 Write-Output "CLIENT $exe"
}finally{$mut.ReleaseMutex();$mut.Dispose()}