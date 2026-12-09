@echo off
rem ============================================================================
rem Shared launcher logic for the four mode bats. Not meant to be double-clicked.
rem
rem   call common.bat sync <instanceDir>
rem
rem Each test instance is a SELF-CONTAINED folder (exe + asset archives + config).
rem Two reasons it must be its own folder AND its own working directory:
rem  - libultraship's GetAppDirectoryPath() returns "." on Windows (see
rem    libultraship/src/ship/Context.cpp), i.e. assets and settings are resolved
rem    from the CURRENT WORKING DIRECTORY, not from the exe's folder. Run the exe
rem    from anywhere else and it reports "Main OTR file not found" even though the
rem    .o2r files exist. Hence every launcher pushd's into the instance folder.
rem  - separate folders keep each instance's own config.yml / save files, so one
rem    machine's --cs/--classic pin can never leak into the other's settings.
rem
rem sync refreshes only what changed (robocopy /XO): the ~18 MB exe after a
rem rebuild, the .o2r archives after an asset build. First run copies everything.
rem ============================================================================
set "SK_ROOT=c:\AI\Games\SpaghettiKart"
set "SK_EXE_DIR=%SK_ROOT%\build\x64\Release"

if /i not "%~1"=="sync" exit /b 0
set "SK_DIR=%~2"

if not exist "%SK_EXE_DIR%\Spaghettify.exe" (
    echo [netplay] no build found in "%SK_EXE_DIR%" - run build_check.bat first.
    exit /b 1
)
if not exist "%SK_ROOT%\mk64.o2r" (
    echo [netplay] "%SK_ROOT%\mk64.o2r" missing - the asset archive was never built.
    exit /b 1
)
if not exist "%SK_DIR%" mkdir "%SK_DIR%"

rem robocopy reports 0..7 as success (1 = "files were copied"), only >=8 failed.
robocopy "%SK_ROOT%" "%SK_DIR%" mk64.o2r spaghetti.o2r /XO /NFL /NDL /NJH /NJS /NP >nul
if errorlevel 8 (echo [netplay] asset copy failed & exit /b 1)
robocopy "%SK_EXE_DIR%" "%SK_DIR%" Spaghettify.exe /XO /NFL /NDL /NJH /NJS /NP >nul
if errorlevel 8 (echo [netplay] exe copy failed & exit /b 1)
robocopy "%SK_ROOT%\yamls" "%SK_DIR%\yamls" /E /XO /NFL /NDL /NJH /NJS /NP >nul
robocopy "%SK_ROOT%\meta" "%SK_DIR%\meta" /E /XO /NFL /NDL /NJH /NJS /NP >nul

rem config.yml only on first run: after that it is the instance's OWN settings
rem file (the game rewrites it), and overwriting it would undo a machine's
rem keybindings. The launch mode itself is pinned on the command line anyway.
if not exist "%SK_DIR%\config.yml" copy /y "%SK_ROOT%\config.yml" "%SK_DIR%\config.yml" >nul

set "SK_DIR_EXE=%SK_DIR%\Spaghettify.exe"
exit /b 0
