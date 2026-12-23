@echo off
rem ---------------------------------------------------------------------------
rem FOC48 camera-only smoke test: one 10 s measurement without stimulation
rem board, files under run\data\smoke\, then the program closes.
rem Build first with build_static.bat.
rem ---------------------------------------------------------------------------
setlocal EnableExtensions
cd /d "%~dp0.."

set "APPDIR=%~dp0..\bin"
if not exist "%APPDIR%\FOC48.exe" goto :no_exe

if not exist "%~dp0data" mkdir "%~dp0data"
if not exist "%~dp0data\smoke" mkdir "%~dp0data\smoke"

rem pylon must find the GenTL producers next to the executable when pylon is
rem not installed on the target machine.
set "PYLON_GENICAM_GENTL64_PATH=%APPDIR%"
rem write the start-up / analysis diagnostics to FOC48_debug.log
set "FOC48_DEBUG_LOG=1"

echo Starting FOC48 (10 s measurement, no stimulation board)...
"%APPDIR%\FOC48.exe" "%~dp0params_smoke.xml" -e:smoke
set "RC=%ERRORLEVEL%"
echo FOC48 exited with %RC%.
echo Output files:
dir /b "%~dp0data\smoke"
exit /b %RC%

:no_exe
echo FOC48.exe not found in "%APPDIR%"
echo Run build_static.bat first.
exit /b 1
