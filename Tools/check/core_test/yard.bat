@echo off
rem Build and run the yard flow test with MSVC. Usage: yard.bat [cars] [takt]
setlocal
if defined VCINSTALLDIR goto build
set "VSW=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq delims=" %%i in (`"%VSW%" -latest -prerelease -products * -property installationPath`) do set "VS=%%i"
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul
:build
set "ROOT=%~dp0..\..\.."
set "OUT=%TEMP%\twin_yard_test"
if not exist "%OUT%" mkdir "%OUT%"
cl /nologo /std:c++17 /O2 /EHsc /W4 /utf-8 /I"%ROOT%\Source\Titanic\Core" /Fo"%OUT%\\" /Fe"%OUT%\yard.exe" "%~dp0yard.cpp" "%ROOT%\Source\Titanic\Core\TwinYard.cpp" "%ROOT%\Source\Titanic\Core\TwinVehicleLog.cpp" "%ROOT%\Source\Titanic\Core\TwinJson.cpp" || exit /b 1
"%OUT%\yard.exe" "%ROOT%" %*
