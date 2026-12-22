@echo off
REM ============================================================================
REM SpaghettiKart dev build in one shot. Verified working 2026-11-26.
REM   1) Game: CMake (VS 18 2026 generator, existing build\x64 cache) -> Spaghettify.exe
REM   2) Wire-protocol self-check: needs cl.exe, i.e. vcvars64.bat from the
REM      VS BuildTools (they live under "...\Microsoft Visual Studio\18\BuildTools"
REM      on this machine; vswhere returns nothing here, don't bother with it).
REM CMake itself: "%ProgramFiles%\CMake\bin\cmake.exe". Generator string and
REM build dir are already baked into build\x64\CMakeCache.txt; cmake.bat is the
REM game-only equivalent of step 1.
REM Exit codes: 1 = build/check failed, 2 = no MSVC env found.
REM ============================================================================
setlocal
cd /d "%~dp0"

REM ---- 1) game build (configure only when the cache is missing) -------------
if not exist build\x64\CMakeCache.txt (
    "%ProgramFiles%\CMake\bin\cmake.exe" -S . -B build\x64 -G "Visual Studio 18 2026" -A x64 || exit /b 1
)
"%ProgramFiles%\CMake\bin\cmake.exe" --build build\x64 --config Release --target Spaghettify || exit /b 1

REM ---- 2) MSVC env for the standalone self-check ----------------------------
set "VCVARS="
for %%Y in (18 2022) do (
    for %%E in (BuildTools Community Professional Enterprise) do (
        if exist "%ProgramFiles(x86)%\Microsoft Visual Studio\%%Y\%%E\VC\Auxiliary\Build\vcvars64.bat" set "VCVARS=%ProgramFiles(x86)%\Microsoft Visual Studio\%%Y\%%E\VC\Auxiliary\Build\vcvars64.bat"
        if exist "%ProgramFiles%\Microsoft Visual Studio\%%Y\%%E\VC\Auxiliary\Build\vcvars64.bat" set "VCVARS=%ProgramFiles%\Microsoft Visual Studio\%%Y\%%E\VC\Auxiliary\Build\vcvars64.bat"
    )
)
if not defined VCVARS (
    echo ERROR: vcvars64.bat not found under either Program Files tree. 1>&2
    exit /b 2
)
call "%VCVARS%" >nul || exit /b 2

cl /nologo /EHsc /std:c++17 /Fo"%TEMP%\\" /Fe"%TEMP%\net_selfcheck.exe" tests\net_selfcheck.cpp src\engine\network\NetFeed.cpp || exit /b 1
"%TEMP%\net_selfcheck.exe" || exit /b 1
cl /nologo /EHsc /std:c++17 /Fo"%TEMP%\\" /Fe"%TEMP%\tcp_transport_selfcheck.exe" /D_CRT_SECURE_NO_WARNINGS /I src /I src/engine /I vcpkg_installed/x64-windows-static/include tests\tcp_transport_selfcheck.cpp src\engine\network\TcpTransport.cpp /link vcpkg_installed/x64-windows-static/lib/spdlog.lib vcpkg_installed/x64-windows-static/lib/fmt.lib ws2_32.lib || exit /b 1
"%TEMP%\tcp_transport_selfcheck.exe" || exit /b 1
echo.
echo BUILD+SELFCHECK OK
