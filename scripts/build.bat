@echo off
setlocal
rem Incremental compile+link lives in scripts\build-incremental.ps1
rem (objects in build\obj with -MMD deps; only changed TUs recompile).
set "ARGS="
if /I "%~1"=="skip-tests" set "ARGS=-SkipTests"
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0build-incremental.ps1" %ARGS%
if errorlevel 1 exit /b 1
exit /b 0
