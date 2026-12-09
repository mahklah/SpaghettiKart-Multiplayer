@echo off
REM Configure with the installed generator on first run; afterwards just rebuild.
if not exist build\x64\CMakeCache.txt "%ProgramFiles%\CMake\bin\cmake.exe" -S . -B build\x64 -G "Visual Studio 18 2026" -A x64 || exit /b 1
"%ProgramFiles%\CMake\bin\cmake.exe" --build build\x64 --config Release --target Spaghettify
