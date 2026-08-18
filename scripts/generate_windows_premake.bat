@echo off
setlocal

where premake5 >nul 2>nul
if errorlevel 1 (
    echo premake5 was not found in PATH.
    echo Download Premake 5 and add premake5.exe to PATH.
    exit /b 1
)

premake5 vs2026
if errorlevel 1 exit /b %errorlevel%

echo.
echo Generated Visual Studio 2026 files in build\premake
