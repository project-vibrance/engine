@echo off
setlocal EnableExtensions DisableDelayedExpansion

where cmake.exe >nul 2>&1
if errorlevel 1 (
    echo CMake 3.28 or newer is required. Add its bin directory to PATH. 1>&2
    exit /b 1
)

cmake -P "%~dp0cmake\BuildApp.cmake" -- %*
exit /b %errorlevel%
