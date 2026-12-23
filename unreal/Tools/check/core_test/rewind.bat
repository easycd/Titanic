@echo off
rem Check that resuming from a saved state gives the same result as computing from the start. Needs MSVC (same as yard.bat).
rem Usage: rewind.bat <level folder made by backend\scorer\tools\to_yardsim.py> [end hour]
setlocal
if "%~1"=="" (
  echo usage: rewind.bat ^<level folder^> [end hour]
  exit /b 2
)
if defined VCINSTALLDIR goto build
set "VSW=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq delims=" %%i in (`"%VSW%" -latest -prerelease -products * -property installationPath`) do set "VS=%%i"
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul
:build
chcp 65001 >nul
set "ROOT=%~dp0..\..\.."
set "CORE=%ROOT%\Source\Titanic\Core"
set "OUT=%TEMP%\twin_yard_test"
if not exist "%OUT%" mkdir "%OUT%"
cl /nologo /std:c++17 /O2 /EHsc /W4 /utf-8 /MP /I"%CORE%" /Fo"%OUT%\\" /Fe"%OUT%\rewind.exe" "%~dp0rewind.cpp" "%CORE%\TwinYard.cpp" "%CORE%\TwinVehicleLog.cpp" "%CORE%\TwinJson.cpp" "%CORE%\TwinPlan.cpp" "%CORE%\TwinOps.cpp" "%CORE%\TwinScene.cpp" || exit /b 1
"%OUT%\rewind.exe" "%ROOT%" %*
