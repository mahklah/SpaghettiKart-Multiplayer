@echo off
setlocal
cd /d "%~dp0"
set "LOG=logs\build_check.log"
if not exist logs mkdir logs

echo ===== Build and self-check =====> "%LOG%"

REM Configure only when the existing cache is missing, then build the game.
if not exist build\x64\CMakeCache.txt (
    "%ProgramFiles%\CMake\bin\cmake.exe" -S . -B build\x64 -G "Visual Studio 18 2026" -A x64 >> "%LOG%" 2>&1 || goto fail
)
"%ProgramFiles%\CMake\bin\cmake.exe" --build build\x64 --config Release --target Spaghettify >> "%LOG%" 2>&1 || goto fail

REM Locate MSVC for the standalone self-checks.
set "VCVARS="
for %%Y in (18 2022) do (
    for %%E in (BuildTools Community Professional Enterprise) do (
        if exist "%ProgramFiles(x86)%\Microsoft Visual Studio\%%Y\%%E\VC\Auxiliary\Build\vcvars64.bat" set "VCVARS=%ProgramFiles(x86)%\Microsoft Visual Studio\%%Y\%%E\VC\Auxiliary\Build\vcvars64.bat"
        if exist "%ProgramFiles%\Microsoft Visual Studio\%%Y\%%E\VC\Auxiliary\Build\vcvars64.bat" set "VCVARS=%ProgramFiles%\Microsoft Visual Studio\%%Y\%%E\VC\Auxiliary\Build\vcvars64.bat"
    )
)
if not defined VCVARS goto novcvars
call "%VCVARS%" >nul 2>&1 || goto novcvars

cl /nologo /EHsc /std:c++17 /Fo"%TEMP%\\" /Fe"%TEMP%\net_selfcheck.exe" tests\net_selfcheck.cpp src\engine\network\NetFeed.cpp >> "%LOG%" 2>&1 || goto fail
"%TEMP%\net_selfcheck.exe" >> "%LOG%" 2>&1 || goto fail
cl /nologo /EHsc /std:c++17 /I. /Iinclude /Isrc /Fe"%TEMP%\item_table_selfcheck.exe" tests\item_table_selfcheck.cpp >> "%LOG%" 2>&1 || goto fail
"%TEMP%\item_table_selfcheck.exe" >> "%LOG%" 2>&1 || goto fail
cl /nologo /EHsc /std:c++17 /Fo"%TEMP%\\" /Fe"%TEMP%\tcp_transport_selfcheck.exe" /D_CRT_SECURE_NO_WARNINGS /I src /I src/engine /I vcpkg_installed/x64-windows-static/include tests\tcp_transport_selfcheck.cpp src\engine\network\TcpTransport.cpp /link vcpkg_installed/x64-windows-static/lib/spdlog.lib vcpkg_installed/x64-windows-static/lib/fmt.lib ws2_32.lib >> "%LOG%" 2>&1 || goto fail
"%TEMP%\tcp_transport_selfcheck.exe" >> "%LOG%" 2>&1 || goto fail

echo OK
exit /b 0

:novcvars
echo vcvars64.bat not found >> "%LOG%"
echo FAILED: MSVC environment not found; see %LOG%
exit /b 2

:fail
echo FAILED: see %LOG%
exit /b 1
