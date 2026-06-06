// ============================================================================
// DebugVisualizer.h — デバッグ用可視化ツール
// ============================================================================
// ■ 役割:
//   - キャプチャ画像にグリッド線・ROI枠・セル値をオーバーレイ描画
//   - 解析結果を別ウィンドウで「見える化」
//   - cv::imshow ベース（OpenCV highgui）
//
// ■ 設計方針:
//   - 入力画像を破壊しない（内部で clone して描画）
//   - ScreenConfig.debugDraw == false なら何もしない（ゼロコスト）
//   - 描画は全て static メソッド（ステートレス、どこからでも呼べる）
// ============================================================================
#pragma once

#include <string>
#include <opencv2/core.hpp>

namespace vision {

struct ScreenConfig;
struct BoardState;

class DebugVisualizer {
public:
    // ================================================================
    // メイン描画: キャプチャ画像にオーバーレイ
    // ================================================================
    // fullFrame を clone して、ROI・グリッド線・セル値を描画して返す
    static cv::Mat DrawOverlay(
        const cv::Mat& fullFrame,
        const ScreenConfig& config,
        const BoardState& boardState
    );

    // ================================================================
    // 盤面ミニマップ: 解析結果を簡易ブロック描画
    // ================================================================
    // 200x400 程度の小さな画像を返す
    static cv::Mat DrawBoardMinimap(
        const BoardState& boardState,
        int cellSize = 16
    );

    // ================================================================
    // 情報パネル: テキスト情報をまとめた画像
    // ================================================================
    static cv::Mat DrawInfoPanel(
        const BoardState& boardState,
        double captureTimeMs,
        double analyzeTimeMs,
        double fps
    );

    // ================================================================
    // imshow ワンショット: 上記を組み合わせて表示
    // ================================================================
    static void Show(
        const cv::Mat& fullFrame,
        const ScreenConfig& config,
        const BoardState& boardState,
        double captureTimeMs,
        double fps
    );

    // ================================================================
    // ユーティリティ
    // ================================================================
    static const char* MinoIDName(int id);
    static cv::Scalar  MinoIDColor(int id);
};

} // namespace vision
