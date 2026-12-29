@echo off
setlocal
cd /d "%~dp0"
start "TerraLab Support Lab" "%~dp0Game.exe" -d3d12 -windowed -ResX=1280 -ResY=720 -NoSplash -TerraSupportLab -ExecCmds="TL.Support Show"
