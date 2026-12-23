@echo off
rem ---------------------------------------------------------------------------
rem Build FOC48 as a self-contained x64 Release application.
rem
rem   build_static.bat
rem
rem Release|x64 uses the static CRT (/MT) and static MFC (UseOfMfc=Static).
rem pylon is a DLL SDK, so its runtime DLLs, the GenTL producers (*.cti), the
rem app-local VC runtime and my48WellFF_vF.dll are copied next to FOC48.exe.
rem ---------------------------------------------------------------------------
setlocal EnableExtensions
cd /d "%~dp0"

if not defined PYLON_DEV_DIR set "PYLON_DEV_DIR=%ProgramFiles%\Basler\pylon\Development"
if not exist "%PYLON_DEV_DIR%\include\pylon\PylonIncludes.h" goto :no_pylon

set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" goto :no_vswhere

"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.ATLMFC -property installationPath > "%TEMP%\foc48_vsdir.txt"
for /f "usebackq delims=" %%i in ("%TEMP%\foc48_vsdir.txt") do set "VSDIR=%%i"
if not defined VSDIR goto :no_mfc

set "MSBUILD=%VSDIR%\MSBuild\Current\Bin\MSBuild.exe"
if not exist "%MSBUILD%" goto :no_msbuild

echo Building Release x64 with "%MSBUILD%" ...
"%MSBUILD%" 48well.sln /m /nologo /v:minimal /p:Configuration=Release /p:Platform=x64
if errorlevel 1 goto :build_failed

set "BUILD_DIR=x64\Release"
set "OUT=bin"
if not exist "%BUILD_DIR%\FOC48.exe" goto :no_exe
if not exist "%OUT%" mkdir "%OUT%"

echo Deploying runtime to %OUT% ...
copy /y "%BUILD_DIR%\FOC48.exe" "%OUT%\" >nul
copy /y "my48WellFF_vF.dll" "%OUT%\" >nul

set "PYLON_RUNTIME=%PYLON_DEV_DIR%\..\Runtime\x64"
if not exist "%PYLON_RUNTIME%\PylonBase_*.dll" goto :no_pylon_runtime
for %%f in ("%PYLON_RUNTIME%\*.dll") do if exist "%%~ff" copy /y "%%~ff" "%OUT%\" >nul
for %%f in ("%PYLON_RUNTIME%\*.cti") do if exist "%%~ff" copy /y "%%~ff" "%OUT%\" >nul
goto :deploy_vcrt

:no_pylon_runtime
echo WARNING: pylon runtime not found in "%PYLON_RUNTIME%"

:deploy_vcrt
for %%f in ("vcruntime140.dll" "vcruntime140_1.dll" "msvcp140.dll" "msvcp140_1.dll" "concrt140.dll") do if exist "%SystemRoot%\System32\%%~f" copy /y "%SystemRoot%\System32\%%~f" "%OUT%\" >nul

if defined FOC48_SIGN_SHA1 goto :sign_bin
if defined FOC48_SIGN_PFX goto :sign_bin
goto :after_sign

:sign_bin
echo Signing %OUT% binaries ...
powershell -NoProfile -ExecutionPolicy Bypass -File "%CD%\sign_bin.ps1"
if errorlevel 1 echo WARNING: code signing failed (see sign_bin.ps1)

:after_sign
echo.
echo Done.  Executable + runtime: "%CD%\%OUT%"
echo Smoke test (camera only, no stimulation board): run\run_smoke.bat
exit /b 0

:no_pylon
echo ERROR: PYLON_DEV_DIR does not point at a pylon development folder:
echo        "%PYLON_DEV_DIR%"
exit /b 1

:no_vswhere
echo ERROR: vswhere.exe not found - install Visual Studio Build Tools.
exit /b 1

:no_mfc
echo ERROR: no Visual Studio installation with the MFC component found.
echo        Install "C++ MFC for latest v143 build tools" (VS Build Tools).
exit /b 1

:no_msbuild
echo ERROR: MSBuild not found below "%VSDIR%"
exit /b 1

:build_failed
echo BUILD FAILED
exit /b 1

:no_exe
echo ERROR: %BUILD_DIR%\FOC48.exe was not produced.
exit /b 1
