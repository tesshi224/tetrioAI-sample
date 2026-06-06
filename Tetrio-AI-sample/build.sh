#!/bin/bash
# ============================================================================
# build.sh - Linux/macOS用ビルドスクリプト
# ============================================================================
# 使い方:
#   chmod +x build.sh
#   ./build.sh
# ============================================================================

set -e

cd "$(dirname "$0")/src"

echo "Building Tetris AI..."
g++ -std=c++17 -O2 -Wall -Wextra -o ../tetris_ai main.cpp TetrisAI.cpp

echo ""
echo "Build successful!"
echo "Run: ./tetris_ai"
