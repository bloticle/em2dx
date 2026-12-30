@echo off
setlocal
set "GAME=%~dp0"
if not exist "%GAME%DEM2.exe" exit /b 1
cd /d "%GAME%" || exit /b 1
rem Compatibility only. The installed game now starts its own renderer.
tasklist /fi "IMAGENAME eq DEM2.exe" | find /i "DEM2.exe" >nul && exit /b 0
start "" "%GAME%DEM2.exe"
