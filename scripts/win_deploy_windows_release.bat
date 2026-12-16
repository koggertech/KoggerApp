@echo off
setlocal EnableExtensions

REM -- Windows portable package: windeployqt, unused parts removed, imports checked, zip --

cd /d "%~dp0\.."

if /i "%~1"=="--help" goto :usage
if /i "%~1"=="--ci" set "KOGGER_CI=1"

REM -- Settings: environment, else defaults --

if not defined KOGGER_QT_DIR set "KOGGER_QT_DIR=C:\Qt\6.8.3\llvm-mingw_64"
if not defined KOGGER_LLVM_MINGW set "KOGGER_LLVM_MINGW=C:\Qt\Tools\llvm-mingw1706_64"
if not defined KOGGER_BUILD_DIR set "KOGGER_BUILD_DIR=build\Desktop_Qt_6_8_3_llvm_mingw_64_bit-Release"
if not defined KOGGER_OUT_DIR set "KOGGER_OUT_DIR=out_x64"
if not defined KOGGER_7ZIP (
    where 7z >nul 2>nul && (set "KOGGER_7ZIP=7z") || (set "KOGGER_7ZIP=%ProgramFiles%\7-Zip\7z.exe")
)

set "binPath=%KOGGER_BUILD_DIR%\KoggerApp.exe"
set "outPath=%KOGGER_OUT_DIR%"
set /p version=<resources\version.txt
if not defined version set "version=unknown"
set "zipName=KoggerApp-%version%-windows-x86_64-portable.zip"

if not defined KOGGER_ARCHIVE (
    if defined KOGGER_CI (set "KOGGER_ARCHIVE=y") else (set /p "KOGGER_ARCHIVE=Do you want to archive the output directory? (y/n): ")
)

echo version: %version%
echo Qt kit: "%KOGGER_QT_DIR%"
echo llvm-mingw: "%KOGGER_LLVM_MINGW%"
echo executable: "%binPath%"
echo output: "%outPath%"

REM -- Checks --

if not exist "%binPath%" (
    echo [ERROR] Executable not found: "%binPath%". Build the Release configuration first, or set KOGGER_BUILD_DIR.
    goto :fail
)
if not exist "%KOGGER_QT_DIR%\bin\windeployqt.exe" (
    echo [ERROR] windeployqt not found in "%KOGGER_QT_DIR%\bin"; set KOGGER_QT_DIR.
    goto :fail
)
if not exist "%KOGGER_LLVM_MINGW%\bin\llvm-readobj.exe" (
    echo [ERROR] llvm-readobj not found in "%KOGGER_LLVM_MINGW%\bin"; set KOGGER_LLVM_MINGW.
    goto :fail
)

set "PATH=%KOGGER_QT_DIR%\bin;%KOGGER_LLVM_MINGW%\bin;%PATH%"

if exist "%outPath%" rmdir /s /q "%outPath%"
mkdir "%outPath%"

REM -- windeployqt --

"%KOGGER_QT_DIR%\bin\windeployqt.exe" --qmldir qml --dir "%outPath%" --no-translations ^
    --skip-plugin-types qmltooling ^
    --exclude-plugins qsqlmimer,qsqlodbc,qsqlpsql,windowsmediaplugin ^
    --no-system-d3d-compiler ^
    "%binPath%"
if errorlevel 1 (
    echo [ERROR] windeployqt failed; "%outPath%" is incomplete.
    goto :fail
)
copy /y "%binPath%" "%outPath%\" >nul || goto :fail

REM -- llvm-mingw runtime --

for %%F in (libunwind.dll libc++.dll libwinpthread-1.dll) do (
    if not exist "%KOGGER_LLVM_MINGW%\bin\%%F" (
        echo [ERROR] Not found: "%KOGGER_LLVM_MINGW%\bin\%%F"
        goto :fail
    )
    copy /y "%KOGGER_LLVM_MINGW%\bin\%%F" "%outPath%\" >nul || goto :fail
)

REM -- Unused styles and QML sources out, imports checked --

powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0win_deploy_trim.ps1" -Dir "%outPath%" -Readobj "%KOGGER_LLVM_MINGW%\bin\llvm-readobj.exe"
if errorlevel 1 (
    echo [ERROR] The package failed the import check; see above.
    goto :fail
)

REM -- Zip --

if /i "%KOGGER_ARCHIVE%"=="y" (
    if exist "%outPath%\%zipName%" del /q "%outPath%\%zipName%"
    pushd "%outPath%"
    "%KOGGER_7ZIP%" a -tzip "%zipName%" * >nul
    if errorlevel 1 (
        popd
        echo [ERROR] 7-Zip failed: "%KOGGER_7ZIP%"
        goto :fail
    )
    popd
    echo Archive: "%outPath%\%zipName%"
) else (
    echo Skipping archiving.
)

if not defined KOGGER_CI pause
exit /b 0

:fail
if not defined KOGGER_CI pause
exit /b 1

:usage
echo Usage: scripts\win_deploy_windows_release.bat [--ci]
echo   --ci   no questions, no pause; archives unless KOGGER_ARCHIVE=n
echo Environment (defaults in brackets):
echo   KOGGER_QT_DIR       Qt kit [C:\Qt\6.8.3\llvm-mingw_64]
echo   KOGGER_LLVM_MINGW   llvm-mingw [C:\Qt\Tools\llvm-mingw1706_64]
echo   KOGGER_BUILD_DIR    directory with KoggerApp.exe [build\Desktop_Qt_6_8_3_llvm_mingw_64_bit-Release]
echo   KOGGER_OUT_DIR      output directory [out_x64]
echo   KOGGER_7ZIP         7-Zip executable [7z from PATH, else %%ProgramFiles%%\7-Zip\7z.exe]
echo   KOGGER_ARCHIVE      y or n [asked; y with --ci]
echo   KOGGER_CI           1 = same as --ci
exit /b 0
