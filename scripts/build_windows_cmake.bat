@echo off
setlocal

cmake --preset windows-vs2026
if errorlevel 1 exit /b %errorlevel%

cmake --build --preset windows-debug
