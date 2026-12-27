@echo off
rem open.bat
rem Generates the Visual Studio solution and opens it.
setlocal
cd /d "%~dp0"

if not exist "External\TsukinoEngine\vendor\premake5.exe" (
    echo open.bat: TsukinoEngine not found. Run: git submodule update --init --recursive
    pause
    exit /b 1
)

"External\TsukinoEngine\vendor\premake5.exe" vs2022
if errorlevel 1 (
    echo open.bat: premake failed.
    pause
    exit /b 1
)

start "" ".build\IdleAtelier.sln"
