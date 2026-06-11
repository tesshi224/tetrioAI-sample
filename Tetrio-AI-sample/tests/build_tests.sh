#!/bin/bash
# ============================================================================
# build_tests.sh - 検証用テストハーネスのビルド/実行
# ============================================================================
# これらは OpenCV / Win32 に依存しない単体検証プログラムで、
# Vision↔AI 座標変換・Plan(キー列生成)・対称ミノ認識の健全性を確認する。
#
# 使い方:
#   cd tests
#   ./build_tests.sh           # 全テストをビルドして実行
# ============================================================================
set -e
cd "$(dirname "$0")"

SRC=../src
OUT=/tmp/tetrio_tests
mkdir -p "$OUT"

build_run() {
    local name="$1"; shift
    echo "=== build $name ==="
    g++ -std=c++17 -O2 -I"$SRC" -o "$OUT/$name" "$name.cpp" "$SRC/TetrisAI.cpp"
    echo "=== run $name ==="
    "$OUT/$name"
    echo ""
}

build_run coord_test       # Vision↔AI 座標ラウンドトリップ
build_run plan_test        # bestMove 到達性 (PlanKeySequence)
build_run e2e_test         # 認識→Plan 擬似E2E (FIXED)
build_run ghost_plan_test  # ゴースト/着地整合
build_run pipeline_test    # 認識→変換→Plan パイプライン
build_run vision_sep_test  # 落下ミノ分離 (SeparateFallingPiece 相当)

echo "全テスト完了"
