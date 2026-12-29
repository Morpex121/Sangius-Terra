# Requires PowerShell 7. Use the existing stamped Development binary only on its exact source tree.
param([ValidatePattern('^[A-Za-z0-9]+$')][string]$Tag='R3AReady')
$ErrorActionPreference='Stop'
Set-Location (Resolve-Path "$PSScriptRoot/../..")
if((git branch --show-current) -ne 'codex/r3-alpha1-integration' -or (Split-Path $PWD -Leaf) -ne 'Game-R3A'){throw 'wrong worktree'}
$stamp=(Get-Content C:/Temp/TLR3A/FinalRD1/stamp.txt -Raw).Trim()
$sha=$stamp.Split('-')[0]
if($sha -ne 'a1e0e6eef6ffb85ab77275ec1fb713ba35593a2e'){throw 'stamp'}
function Assert-R3Source {
 git diff --quiet $sha -- Game/Source Game/Content Game/Config Game/Game.uproject
 if($LASTEXITCODE -or (git status --porcelain -- Game/Source Game/Content Game/Config Game/Game.uproject)){throw 'source changed'}
}
Assert-R3Source
$d="C:/Temp/TLR3A/$Tag"
if((Test-Path $d) -or (Get-PSDrive C).Free -lt 20GB){throw 'occupied or insufficient disk'}
$mutex=[Threading.Mutex]::new($false,'Global\GameProject_UE_BuildTest')
if(!$mutex.WaitOne(0)){exit 10}
$links=[Collections.Generic.List[object]]::new()
try {
 if(Get-Process UnrealEditor*,UnrealBuildTool,LiveCodingConsole,cl,Game -ErrorAction SilentlyContinue){throw 'busy'}
 powershell -NoProfile -ExecutionPolicy Bypass -File tools/ue/snapshot.ps1
 if($LASTEXITCODE){throw 'snapshot'}
 python tools/central/r3_catalog.py
 if($LASTEXITCODE){throw 'catalog'}
 $binary=(Get-FileHash Game/Binaries/Win64/Game.exe).Hash
 python -c "import sys,pathlib; sys.exit(0 if sys.argv[1].encode('utf-16le') in pathlib.Path('Game/Binaries/Win64/Game.exe').read_bytes() else 1)" $stamp
 if($LASTEXITCODE){throw 'wrong binary'}
 New-Item -ItemType Directory $d|Out-Null
 $stamp|Set-Content "$d/stamp.txt"
 $src=(Resolve-Path ../Game/Game/Content).Path
 $dst=(Resolve-Path Game/Content).Path
 $assets=Get-Content "$PSScriptRoot/r3a_assets.txt"
 if($assets.Count -ne 368){throw 'inventory'}
 foreach($r in $assets){
  if($r -notmatch '^(GrassMat|MetalMat|Rock_Collection_04|Substance_Materials_Vol1_Wood|TwinmotionMaterials)/[a-zA-Z0-9_/-]+$'){throw $r}
  $a=Join-Path $src "$r.uasset"
  $b=Join-Path $dst "$r.uasset"
  foreach($file in $a,$b){
   for($v=[IO.FileInfo]$file;$v;$v=if($v -is [IO.FileInfo]){$v.Directory}else{$v.Parent}){
    if($v.Exists -and $v.LinkType -and $v.LinkType -ne 'HardLink'){throw "redirected path $file"}
   }
  }
  $hash=(Get-FileHash -LiteralPath $a).Hash
  if(Test-Path -LiteralPath $b){if((Get-FileHash -LiteralPath $b).Hash -ne $hash){throw "conflict $r"};continue}
  [IO.Directory]::CreateDirectory((Split-Path $b))|Out-Null
  New-Item -ItemType HardLink -Path $b -Target $a|Out-Null
  $links.Add([pscustomobject]@{path=$b;source=$a;hash=$hash})
 }
 $links|ConvertTo-Json|Set-Content "$d/assets.json"
 Write-Output "Cook with $($links.Count) temporary links"
 $project=(Resolve-Path Game/Game.uproject).Path.Replace('\','/')
 & 'C:/Program Files/Epic Games/UE_5.8/Engine/Build/BatchFiles/RunUAT.bat' BuildCookRun "-project=$project" -nop4 -unattended -platform=Win64 -clientconfig=Development -skipbuildeditor -cook '-AdditionalCookerOptions=-ini:Engine:[SystemSettings]:r.Material.StripUnusedDefaultTextures=0 -DisablePlugins=Monolith' -map=/Game/SangiusTerra/L_TerraLab -stage -pak -NoDebugInfo "-stagingdirectory=$d" *> "$d/uat.log"
 if($LASTEXITCODE){throw "Cook/stage $LASTEXITCODE"}
 if((Get-FileHash "$d/Windows/Game/Binaries/Win64/Game.exe").Hash -ne $binary){throw 'stage binary mismatch'}
 Assert-R3Source
 $binary|Set-Content "$d/exe.sha256"
} finally {
 try {
  foreach($i in $links){
   $f=Get-Item -LiteralPath $i.path
   if($f.FullName.StartsWith($dst+'\',[StringComparison]::OrdinalIgnoreCase) -and $f.LinkType -eq 'HardLink' -and [IO.File]::Exists($i.source) -and (Get-FileHash -LiteralPath $i.source).Hash -eq $i.hash -and (Get-FileHash -LiteralPath $i.path).Hash -eq $i.hash){
    Remove-Item -LiteralPath $f.FullName -ErrorAction Stop
   }else{Write-Warning "Retained changed file $($i.path)"}
  }
 }finally{$mutex.ReleaseMutex();$mutex.Dispose()}
}
