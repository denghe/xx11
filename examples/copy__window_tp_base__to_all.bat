@echo off
setlocal EnableExtensions EnableDelayedExpansion

rem Copy generated tp_base files from examples\window to other example projects.
rem The script only scans immediate project folders under this examples directory.
rem Usage: copy_tp_base.bat

set "EXAMPLES_DIR=%~dp0"
set "SOURCE_PROJECT=%EXAMPLES_DIR%window"
set "SRC_TP=%SOURCE_PROJECT%\tp_base"
set "SRC_PNG=%SOURCE_PROJECT%\res\tp_base.png"

if not exist "%SRC_TP%" (
    echo [ERROR] Source tp_base directory not found:
    echo         %SRC_TP%
    exit /b 1
)

if not exist "%SRC_PNG%" (
    echo [ERROR] Source tp_base.png not found:
    echo         %SRC_PNG%
    exit /b 1
)

set /a PROJECT_COUNT=0
set /a COPY_GROUP_COUNT=0
set /a FAIL_COUNT=0

for /d %%P in ("%EXAMPLES_DIR%*") do (
    set "PROJECT_DIR=%%~fP"

    if /I not "!PROJECT_DIR!"=="%SOURCE_PROJECT%" (
        set "DST_TP=!PROJECT_DIR!\tp_base"
        set "DST_RES=!PROJECT_DIR!\res"

        if exist "!DST_TP!" (
            set /a PROJECT_COUNT+=1
            echo.
            echo [PROJECT] !PROJECT_DIR!

            if not exist "!DST_RES!" mkdir "!DST_RES!"

            if exist "%SRC_TP%\*.cpp" (
                copy /Y "%SRC_TP%\*.cpp" "!DST_TP!" >nul
                if !ERRORLEVEL! EQU 0 (
                    echo [OK] *.cpp -^> !DST_TP!
                    set /a COPY_GROUP_COUNT+=1
                ) else (
                    echo [FAIL] *.cpp -^> !DST_TP!
                    set /a FAIL_COUNT+=1
                )
            ) else (
                echo [SKIP] No *.cpp files in source tp_base.
            )

            if exist "%SRC_TP%\*.h" (
                copy /Y "%SRC_TP%\*.h" "!DST_TP!" >nul
                if !ERRORLEVEL! EQU 0 (
                    echo [OK] *.h -^> !DST_TP!
                    set /a COPY_GROUP_COUNT+=1
                ) else (
                    echo [FAIL] *.h -^> !DST_TP!
                    set /a FAIL_COUNT+=1
                )
            ) else (
                echo [SKIP] No *.h files in source tp_base.
            )

            copy /Y "%SRC_PNG%" "!DST_RES!\tp_base.png" >nul
            if !ERRORLEVEL! EQU 0 (
                echo [OK] tp_base.png -^> !DST_RES!
                set /a COPY_GROUP_COUNT+=1
            ) else (
                echo [FAIL] tp_base.png -^> !DST_RES!
                set /a FAIL_COUNT+=1
            )
        )
    )
)

echo.
echo [DONE] Projects: %PROJECT_COUNT%, copy groups: %COPY_GROUP_COUNT%, failed: %FAIL_COUNT%

if %FAIL_COUNT% GTR 0 (
    exit /b 1
)

echo.
echo Press any key to continue...
pause >nul
exit /b 0
