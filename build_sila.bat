@echo off
rem ===========================================================================
rem  build_sila.bat - build FOC48SilaServer.exe + its smoke client, then deploy
rem                   them (with their DLLs) to bin\sila
rem
rem  Needs: Visual Studio 2026 Build Tools (MSVC 19.5x), Ninja/CMake from the
rem  Build Tools and a sila_cxx installation (see sila\README.md).
rem ===========================================================================
setlocal

set "VS=C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools"
set "SILA_SRC=C:\labhub\Repos\SiLA2\sila_cxx"
set "SILA_INSTALL=C:\labhub\Repos\SiLA2\install"
set "BUILD_DIR=build\sila"
set "DEPLOY=bin\sila"
set "TRIPLET=x64-windows-foc48"

if not exist "%VS%\VC\Auxiliary\Build\vcvars64.bat" (
	printf "VS 2026 Build Tools not found under %VS%\n"
	exit /b 1
)
if not exist "%SILA_INSTALL%\lib\cmake\sila_cxx" (
	echo sila_cxx is not installed in %SILA_INSTALL%
	echo build and install it first - see sila\README.md
	exit /b 1
)

call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul
set "CMAKE=%VS%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
set "TOOLCHAIN=%SILA_SRC%\build\windows-msvc-release\vcpkg_installed\vcpkg\scripts\buildsystems\vcpkg.cmake"

"%CMAKE%" -S sila -B "%BUILD_DIR%" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_TOOLCHAIN_FILE="%TOOLCHAIN%" -DCMAKE_PREFIX_PATH="%SILA_INSTALL%" -DVCPKG_TARGET_TRIPLET=%TRIPLET% -DVCPKG_OVERLAY_TRIPLETS="%CD%\sila\triplets"
if errorlevel 1 exit /b 1

"%CMAKE%" --build "%BUILD_DIR%" --target FOC48SilaServer
if errorlevel 1 exit /b 1
if exist "%BUILD_DIR%\build.ninja" (
	"%CMAKE%" --build "%BUILD_DIR%" --target FOC48SilaGui
	if errorlevel 1 echo WARNING: FOC48SilaGui failed to build - the server is deployed anyway
)

if not exist "%DEPLOY%" mkdir "%DEPLOY%"
copy /y "%BUILD_DIR%\bin\FOC48SilaServer.exe" "%DEPLOY%\" >nul
if exist "%BUILD_DIR%\bin\FOC48SilaGui.exe" copy /y "%BUILD_DIR%\bin\FOC48SilaGui.exe" "%DEPLOY%\" >nul
if exist "%BUILD_DIR%\bin\foc48-sila-selftest.exe" copy /y "%BUILD_DIR%\bin\foc48-sila-selftest.exe" "%DEPLOY%\" >nul

rem Runtime DLLs of gRPC/protobuf/OpenSSL/abseil (they are needed next to the exe)
set "VCPKG_BIN=%SILA_SRC%\build\windows-msvc-release\vcpkg_installed\%TRIPLET%\bin"
if exist "%VCPKG_BIN%" (
	for %%f in ("%VCPKG_BIN%\*.dll") do copy /y "%%~f" "%DEPLOY%\" >nul
)

echo.
echo Deployed to %DEPLOY%:
dir /b "%DEPLOY%"
endlocal
