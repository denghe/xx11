@echo off
setlocal EnableExtensions EnableDelayedExpansion

rem Publish tp_base.tps using the TexturePacker command line.
rem Usage:
rem   publish.bat          Smart publish (TexturePacker incremental update)
rem   publish.bat force    Force republish even if smart update says unchanged

set "SCRIPT_DIR=%~dp0"
set "TPS=%SCRIPT_DIR%tp_base.tps"
set "TP_EXE=%TEXTUREPACKER_EXE%"

if not defined TP_EXE (
    for %%P in (TexturePacker.exe) do set "TP_EXE=%%~$PATH:P"
)

if not defined TP_EXE (
    if exist "C:\Program Files\CodeAndWeb\TexturePacker\bin\TexturePacker.exe" (
        set "TP_EXE=C:\Program Files\CodeAndWeb\TexturePacker\bin\TexturePacker.exe"
    )
)

if not defined TP_EXE (
    if exist "C:\Program Files (x86)\CodeAndWeb\TexturePacker\bin\TexturePacker.exe" (
        set "TP_EXE=C:\Program Files (x86)\CodeAndWeb\TexturePacker\bin\TexturePacker.exe"
    )
)

set "RC=0"

if not exist "%TPS%" (
    echo [ERROR] TexturePacker project not found:
    echo         %TPS%
    set "RC=1"
    goto :end
)

if not defined TP_EXE (
    echo [ERROR] TexturePacker.exe was not found.
    echo         Set TEXTUREPACKER_EXE to the full path of TexturePacker.exe,
    echo         or install TexturePacker in the default location.
    set "RC=1"
    goto :end
)

set "EXTRA_ARGS="
if /I "%~1"=="force" set "EXTRA_ARGS=--force-publish"
if /I "%~1"=="--force" set "EXTRA_ARGS=--force-publish"

cd /d "%SCRIPT_DIR%"

echo [INFO] TexturePacker: %TP_EXE%
echo [INFO] Project:       %TPS%
if defined EXTRA_ARGS echo [INFO] Extra args:    %EXTRA_ARGS%
echo.

"%TP_EXE%" "%TPS%" %EXTRA_ARGS%
set "RC=%ERRORLEVEL%"

if not "%RC%"=="0" (
    echo.
    echo [ERROR] TexturePacker failed with exit code %RC%.
    goto :end
)

echo.
echo [OK] Publish finished.

:end
echo.
echo Press any key to continue...
pause >nul
exit /b %RC%
