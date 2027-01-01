@echo off
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0forest-r3a.ps1" -WorldSave -SteamDrive -LiveWater
if errorlevel 1 pause
