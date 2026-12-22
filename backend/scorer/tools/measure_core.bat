@echo off
rem Measure simple-model parameters with the Unreal core. Usage: measure_core.bat [ev cars] [takt] [load after] [free spots kept per deck] [B pairs down at load start] [down hours=3]
rem Writes backend\scorer\data\measure\core_cars.csv. Needs MSVC (same as export_yard.bat).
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
cl /nologo /std:c++17 /O2 /EHsc /W3 /utf-8 /I"%CORE%" /Fo"%OUT%\\" /Fe"%OUT%\measure_core.exe" "%~dp0measure_core.cpp" "%CORE%\TwinYard.cpp" "%CORE%\TwinVehicleLog.cpp" "%CORE%\TwinJson.cpp" || exit /b 1
if not exist "%~dp0..\data\measure" mkdir "%~dp0..\data\measure"
"%OUT%\measure_core.exe" "%UNREAL%" "%~dp0..\data\measure" %*
