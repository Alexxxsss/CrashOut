@echo off
setlocal enabledelayedexpansion

cd /d "%~dp0"

set "BUILD_DEBUG=1"
set "BUILD_RELEASE=1"
set "NO_PAUSE=0"

for %%A in (%*) do (
    if /I "%%~A"=="debug" (
        set "BUILD_DEBUG=1"
        set "BUILD_RELEASE=0"
    ) else if /I "%%~A"=="release" (
        set "BUILD_DEBUG=0"
        set "BUILD_RELEASE=1"
    ) else if /I "%%~A"=="--no-pause" (
        set "NO_PAUSE=1"
    ) else (
        echo Unknown argument: %%~A
        echo Usage: %~nx0 [debug^|release] [--no-pause]
        exit /b 1
    )
)

rem Locate Visual Studio installation (vswhere first, then common fallback).
set "VS_PATH="
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if exist "%VSWHERE%" (
    for /f "usebackq tokens=*" %%I in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do (
        set "VS_PATH=%%I"
    )
)
if not defined VS_PATH if exist "F:\VS2026\VC\Auxiliary\Build\vcvars64.bat" (
    set "VS_PATH=F:\VS2026"
)
if not defined VS_PATH (
    echo [ERROR] Could not find a Visual Studio installation with C++ x64 build tools.
    goto :fail
)

set "VCVARS=%VS_PATH%\VC\Auxiliary\Build\vcvars64.bat"
if not exist "%VCVARS%" (
    echo [ERROR] Missing vcvars64.bat at "%VCVARS%".
    goto :fail
)

echo [CrashOut] Initializing MSVC x64 environment from "%VS_PATH%"...
call "%VCVARS%" >nul
if errorlevel 1 (
    echo [ERROR] Failed to initialize vcvars64.bat.
    goto :fail
)

set "CMAKE_EXE=%VS_PATH%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
if not exist "%CMAKE_EXE%" (
    where cmake >nul 2>&1
    if errorlevel 1 (
        echo [ERROR] Could not find cmake.exe.
        goto :fail
    )
    set "CMAKE_EXE=cmake"
)

set "TARGETS=CrashOut GameScripts Editor GameRuntime Sandbox"

if "%BUILD_DEBUG%"=="1" (
    call :build_config x64-Debug Debug
    if errorlevel 1 goto :fail
)

if "%BUILD_RELEASE%"=="1" (
    call :build_config x64-Release Release
    if errorlevel 1 goto :fail
)

echo.
echo [CrashOut] All requested builds succeeded!
if "%BUILD_DEBUG%"=="1" echo   Debug:   "%~dp0bin\Debug\"
if "%BUILD_RELEASE%"=="1" echo   Release: "%~dp0bin\Release\"
echo.
if "%NO_PAUSE%"=="0" pause
exit /b 0

:build_config
set "PRESET=%~1"
set "CFG=%~2"
set "BUILD_DIR=%~dp0out\build\%PRESET%"
set "OUT_BIN=%~dp0bin\%CFG%"

echo.
echo ============================================================
echo   Configuring %PRESET% (%CFG%)
echo ============================================================
"%CMAKE_EXE%" -S "%~dp0." -B "%BUILD_DIR%" -G Ninja -DCMAKE_BUILD_TYPE=%CFG% -DBUILD_TESTING=OFF
if errorlevel 1 exit /b 1

echo.
echo ============================================================
echo   Building %PRESET% (%TARGETS%)
echo ============================================================
"%CMAKE_EXE%" --build "%BUILD_DIR%" --target %TARGETS%
if errorlevel 1 exit /b 1

echo [CrashOut] Syncing Shaders, Assets, Scenes, and ProjectSettings.json to "%OUT_BIN%"...
"%CMAKE_EXE%" -E copy_directory "%~dp0CrashOut\Shaders" "%OUT_BIN%\Shaders"
"%CMAKE_EXE%" -E copy_directory "%~dp0Sandbox\Assets" "%OUT_BIN%\Assets"
"%CMAKE_EXE%" -E copy_directory "%~dp0Sandbox\Scenes" "%OUT_BIN%\Scenes"
"%CMAKE_EXE%" -E copy_if_different "%~dp0Sandbox\ProjectSettings.json" "%OUT_BIN%\ProjectSettings.json"
exit /b 0

:fail
echo.
echo [CrashOut] Build failed.
if "%NO_PAUSE%"=="0" pause
exit /b 1
