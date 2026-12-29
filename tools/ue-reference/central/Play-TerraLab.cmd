@echo off
setlocal
set "PROJECT=%~dp0..\..\Game\Game.uproject"
set "EDITOR=C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe"
if not exist "%EDITOR%" (echo Unreal Engine 5.8 missing & pause & exit /b 1)
if not exist "%~dp0..\..\Game\Binaries\Win64\UnrealEditor-Game.dll" (echo Build GameEditor first & pause & exit /b 2)
start "TerraLab" "%EDITOR%" "%PROJECT%" /Game/SangiusTerra/L_TerraLab -game -d3d12 -windowed -ResX=1280 -ResY=720 -NoSplash

