@echo off
rem Read a production plan with the same parser Unreal uses (FProductionPlan). Usage: check_plan.bat [plan.csv]
rem Default plan: backend\scorer\data\demo\production_plan.csv. Needs MSVC (same as export_yard.bat).
setlocal
if defined VCINSTALLDIR goto build
set "VSW=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq delims=" %%i in (`"%VSW%" -latest -prerelease -products * -property installationPath`) do set "VS=%%i"
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul
:build
set "CORE=%~dp0..\..\..\unreal\Source\Titanic\Core"
set "OUT=%TEMP%\titanic_scorer_tools"
if not exist "%OUT%" mkdir "%OUT%"
cl /nologo /std:c++17 /O2 /EHsc /W3 /utf-8 /I"%CORE%" /Fo"%OUT%\\" /Fe"%OUT%\check_plan.exe" "%~dp0check_plan.cpp" "%CORE%\TwinPlan.cpp" "%CORE%\TwinYard.cpp" "%CORE%\TwinVehicleLog.cpp" "%CORE%\TwinJson.cpp" || exit /b 1
set "PLAN=%~1"
if "%PLAN%"=="" set "PLAN=%~dp0..\data\demo\production_plan.csv"
"%OUT%\check_plan.exe" "%PLAN%"
