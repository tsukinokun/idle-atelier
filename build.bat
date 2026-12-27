@echo off
rem build.bat [Debug or Release]
rem Prints nothing on success, only error lines on failure.
setlocal

set "CONFIG=%~1"
if "%CONFIG%"=="" set "CONFIG=Debug"

set "ROOT=%~dp0"
set "ENGINE=%ROOT%External\TsukinoEngine"
set "SLN=%ROOT%.build\IdleAtelier.sln"

call "%ENGINE%\Tools\premake\find-msbuild.cmd"
if not exist "%MSBUILD%" (
    echo build.bat: MSBuild not found. Install Visual Studio with the "Desktop development with C++" workload.
    exit /b 1
)

rem Run premake every time so that new source files are picked up
pushd "%ROOT%"
"%ENGINE%\vendor\premake5.exe" vs2022 >nul
if errorlevel 1 (
    popd
    echo build.bat: premake failed. Run External\TsukinoEngine\vendor\premake5.exe vs2022 to see why.
    exit /b 1
)
popd

if not exist "%ROOT%packages" (
    "%MSBUILD%" "%SLN%" -t:restore -p:RestorePackagesConfig=true -p:Configuration=%CONFIG% -p:Platform=x64 -nologo -v:q -clp:"ErrorsOnly;NoSummary"
    if errorlevel 1 exit /b 1
)

"%MSBUILD%" "%SLN%" /p:Configuration=%CONFIG% /p:Platform=x64 /m /nologo /v:q /clp:"ErrorsOnly;NoSummary"
exit /b %ERRORLEVEL%
