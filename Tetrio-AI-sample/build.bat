@echo off
REM ============================================================================
REM build.bat - Windows用ビルドスクリプト
REM ============================================================================
REM MSVC (Developer Command Prompt から実行)
REM   build.bat
REM
REM MinGW (g++) の場合:
REM   build.bat mingw
REM ============================================================================

cd /d "%~dp0src"

if "%1"=="mingw" (
    echo Building with g++ ...
    g++ -std=c++17 -O2 -Wall -o ..\tetris_ai.exe main.cpp TetrisAI.cpp
) else (
    echo Building with MSVC ...
    cl /EHsc /O2 /std:c++17 /utf-8 /Fe:..\tetris_ai.exe main.cpp TetrisAI.cpp
)

if %ERRORLEVEL% EQU 0 (
    echo.
    echo Build successful!
    echo Run: tetris_ai.exe
) else (
    echo.
    echo Build failed!
)

cd /d "%~dp0"
