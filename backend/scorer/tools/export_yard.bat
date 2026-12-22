@echo off
rem Export the yard slot list (yard_slots.csv) and entry sides (yard_access.csv) to backend\scorer\data
rem using the Unreal core. Rerun only when unreal\Content\Data\layout.json changes. Needs MSVC (same as core_test\yard.bat).
setlocal
if defined VCINSTALLDIR goto build
set "VSW=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq delims=" %%i in (`"%VSW%" -latest -prerelease -products * -property installationPath`) do set "VS=%%i"
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul
:build
set "UNREAL=%~dp0..\..\..\unreal"
set "CORE=%UNREAL%\Source\Titanic\Core"
set "OUT=%TEMP%\titanic_scorer_tools"
if not exist "%OUT%" mkdir "%OUT%"
cl /nologo /std:c++17 /O2 /EHsc /W3 /utf-8 /I"%CORE%" /Fo"%OUT%\\" /Fe"%OUT%\export_yard.exe" "%~dp0export_yard.cpp" "%CORE%\TwinYard.cpp" "%CORE%\TwinVehicleLog.cpp" "%CORE%\TwinJson.cpp" || exit /b 1
if not exist "%~dp0..\data" mkdir "%~dp0..\data"
"%OUT%\export_yard.exe" "%UNREAL%" "%~dp0..\data"
