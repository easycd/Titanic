@echo off
rem Run every level folder made by backend\scorer\tools\to_yardsim.py with the Unreal core and write actual.json.
rem Usage: yardsim.bat <folder> [request.json]    Needs MSVC (same as core_test\yard.bat).
setlocal
if "%~1"=="" (
  echo usage: yardsim.bat ^<to_yardsim folder^> [request.json]
  exit /b 2
)
if defined VCINSTALLDIR goto build
set "VSW=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq delims=" %%i in (`"%VSW%" -latest -prerelease -products * -property installationPath`) do set "VS=%%i"
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul
:build
chcp 65001 >nul
set "UNREAL=%~dp0..\..\unreal"
set "CORE=%UNREAL%\Source\Titanic\Core"
set "OUT=%~dp0build"
if not exist "%OUT%" mkdir "%OUT%"
cl /nologo /std:c++17 /O2 /EHsc /W4 /utf-8 /MP /I"%CORE%" /Fo"%OUT%\\" /Fe"%OUT%\yardsim.exe" "%~dp0yardsim.cpp" "%CORE%\TwinYard.cpp" "%CORE%\TwinVehicleLog.cpp" "%CORE%\TwinJson.cpp" "%CORE%\TwinPlan.cpp" "%CORE%\TwinOps.cpp" "%CORE%\TwinScene.cpp" || exit /b 1
set "REQ="
if not "%~2"=="" set "REQ=--request "%~2""
for %%L in (NONE SMALL MEDIUM LARGE) do (
  if exist "%~1\%%L\scenario.json" (
    "%OUT%\yardsim.exe" "%UNREAL%" "%~1\%%L" %REQ% || exit /b 1
  )
)
