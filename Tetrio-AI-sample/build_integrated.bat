@echo off
REM ============================================================================
REM build_integrated.bat — 統合ビルド (AI + Vision + Bridge)
REM ============================================================================
REM 前提: Visual Studio 2019+ と OpenCV 4.x がインストール済み
REM
REM 使い方:
REM   1. OpenCV のパスを環境に合わせて変更 (下の OpenCV_DIR)
REM   2. このバッチを実行
REM
REM vcpkg を使っている場合:
REM   set VCPKG_TOOLCHAIN=C:\vcpkg\scripts\buildsystems\vcpkg.cmake
REM   を有効にして cmake に -DCMAKE_TOOLCHAIN_FILE を追加
REM ============================================================================

REM ---- OpenCV パス (環境に合わせて変更) ----
set OPENCV_DIR=C:\opencv\build

REM ---- ビルドディレクトリ ----
if not exist build mkdir build
cd build

REM ---- CMake 生成 ----
echo [Build] Running CMake...
cmake .. -G "Visual Studio 17 2022" ^
    -DOpenCV_DIR="%OPENCV_DIR%" ^
    -DBUILD_VISION=ON ^
    -DBUILD_INTEGRATED=ON

if errorlevel 1 (
    echo.
    echo [Build] CMake configuration failed!
    echo Check that OpenCV_DIR is correct: %OPENCV_DIR%
    echo.
    pause
    exit /b 1
)

REM ---- ビルド ----
echo.
echo [Build] Building Release...
cmake --build . --config Release --parallel

if errorlevel 1 (
    echo.
    echo [Build] Build failed!
    pause
    exit /b 1
)

echo.
echo =============================================
echo   Build successful!
echo =============================================
echo.
echo Executables in build\Release\:
echo   tetris_ai.exe          : AI単体デモ
echo   tetris_vision.exe      : Vision単体テスト
echo   tetris_integrated.exe  : 統合実行ファイル
echo   calibration_tool.exe   : ROIキャリブレーション
echo.

cd ..
pause
