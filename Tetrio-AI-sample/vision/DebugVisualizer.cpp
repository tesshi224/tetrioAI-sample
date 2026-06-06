// ============================================================================
// DebugVisualizer.cpp — デバッグ用可視化 実装
// ============================================================================
#include "DebugVisualizer.h"
#include "ScreenConfig.h"
#include "BoardAnalyzer.h"

#include <opencv2/imgproc.hpp>
#include <opencv2/highgui.hpp>
#include <sstream>
#include <iomanip>

namespace vision {

// ============================================================================
// ミノID → 名前
// ============================================================================
const char* DebugVisualizer::MinoIDName(int id) {
    switch (id) {
        case 0: return "I";
        case 1: return "J";
        case 2: return "L";
        case 3: return "O";
        case 4: return "T";
        case 5: return "S";
        case 6: return "Z";
        case 7: return "-";  // None
        case 8: return "?";  // Unknown
        case 9: return "G";  // Garbage
        default: return "?";
    }
}

// ============================================================================
// ミノID → 描画色 (BGR)
// ============================================================================
cv::Scalar DebugVisualizer::MinoIDColor(int id) {
    switch (id) {
        case 0: return cv::Scalar(255, 255,   0); // I: シアン
        case 1: return cv::Scalar(255,   0,   0); // J: 青
        case 2: return cv::Scalar(  0, 128, 255); // L: オレンジ
        case 3: return cv::Scalar(  0, 255, 255); // O: 黄
        case 4: return cv::Scalar(200,   0, 200); // T: 紫
        case 5: return cv::Scalar(  0, 255,   0); // S: 緑
        case 6: return cv::Scalar(  0,   0, 255); // Z: 赤
        case 7: return cv::Scalar( 30,  30,  30); // None: ほぼ黒
        case 8: return cv::Scalar(128, 128, 128); // Unknown: 灰
        case 9: return cv::Scalar(100, 100, 100); // Garbage: 暗灰
        default:return cv::Scalar(128, 128, 128);
    }
}

// ============================================================================
// メイン描画: キャプチャ画像にオーバーレイ
// ============================================================================
cv::Mat DebugVisualizer::DrawOverlay(
    const cv::Mat& fullFrame,
    const ScreenConfig& config,
    const BoardState& boardState
) {
    cv::Mat canvas = fullFrame.clone();

    // ---- 盤面 ROI 枠 ----
    if (config.debugShowROI) {
        auto sr = config.ScaleRect(config.boardROI);
        cv::rectangle(canvas,
            cv::Rect(sr.x, sr.y, sr.width, sr.height),
            cv::Scalar(0, 255, 0), 2);

        // Next領域
        auto sn = config.ScaleRect(config.nextAreaROI);
        cv::rectangle(canvas,
            cv::Rect(sn.x, sn.y, sn.width, sn.height),
            cv::Scalar(255, 255, 0), 1);

        // Hold領域
        auto sh = config.ScaleRect(config.holdROI);
        cv::rectangle(canvas,
            cv::Rect(sh.x, sh.y, sh.width, sh.height),
            cv::Scalar(0, 255, 255), 1);
    }

    // ---- グリッド線 ----
    if (config.debugShowGrid) {
        auto sr = config.ScaleRect(config.boardROI);
        double cellW = sr.width  / static_cast<double>(config.boardCols);
        double cellH = sr.height / static_cast<double>(config.boardRows);

        cv::Scalar gridColor(80, 80, 80);

        // 縦線
        for (int c = 0; c <= config.boardCols; ++c) {
            int x = sr.x + static_cast<int>(c * cellW);
            cv::line(canvas, cv::Point(x, sr.y), cv::Point(x, sr.y + sr.height), gridColor, 1);
        }
        // 横線
        for (int r = 0; r <= config.boardRows; ++r) {
            int y = sr.y + static_cast<int>(r * cellH);
            cv::line(canvas, cv::Point(sr.x, y), cv::Point(sr.x + sr.width, y), gridColor, 1);
        }

        // ブロックがあるセルをハイライト
        if (!boardState.grid.empty()) {
            for (int r = 0; r < config.boardRows; ++r) {
                for (int c = 0; c < config.boardCols; ++c) {
                    int gameRow = config.boardRows - 1 - r; // 画像上row → ゲームrow

                    if (gameRow < (int)boardState.grid.size() &&
                        c < (int)boardState.grid[gameRow].size() &&
                        boardState.grid[gameRow][c] != 0)
                    {
                        int x = sr.x + static_cast<int>(c * cellW) + 1;
                        int y = sr.y + static_cast<int>(r * cellH) + 1;
                        int w = static_cast<int>(cellW) - 2;
                        int h = static_cast<int>(cellH) - 2;

                        // 色付きハイライト
                        MinoID mid = MinoID::Unknown;
                        if (!boardState.colorGrid.empty() &&
                            gameRow < (int)boardState.colorGrid.size()) {
                            mid = boardState.colorGrid[gameRow][c];
                        }

                        cv::Scalar color = MinoIDColor(static_cast<int>(mid));

                        // 半透明オーバーレイ
                        cv::Mat roi = canvas(cv::Rect(x, y,
                            std::min(w, canvas.cols - x),
                            std::min(h, canvas.rows - y)));
                        cv::Mat overlay(roi.size(), roi.type(), color);
                        cv::addWeighted(overlay, 0.4, roi, 0.6, 0, roi);
                    }
                }
            }
        }
    }

    // ---- Next/Hold テキスト ----
    if (config.debugShowROI) {
        auto sn = config.ScaleRect(config.nextAreaROI);
        for (int i = 0; i < boardState.nextCount; ++i) {
            std::string txt = MinoIDName(static_cast<int>(boardState.next[i]));
            cv::Scalar color = MinoIDColor(static_cast<int>(boardState.next[i]));
            int yOfs = sn.y + config.ScaleY(config.nextSlots[i].roi.y) + 20;
            cv::putText(canvas, "N" + std::to_string(i+1) + ":" + txt,
                cv::Point(sn.x + sn.width + 5, yOfs),
                cv::FONT_HERSHEY_SIMPLEX, 0.5, color, 1);
        }

        auto sh = config.ScaleRect(config.holdROI);
        std::string holdTxt = "H:" + std::string(MinoIDName(static_cast<int>(boardState.hold)));
        cv::putText(canvas, holdTxt,
            cv::Point(sh.x, sh.y - 5),
            cv::FONT_HERSHEY_SIMPLEX, 0.5, cv::Scalar(0, 255, 255), 1);
    }

    return canvas;
}

// ============================================================================
// 盤面ミニマップ
// ============================================================================
cv::Mat DebugVisualizer::DrawBoardMinimap(
    const BoardState& boardState,
    int cellSize
) {
    int rows = 20;
    int cols = 10;
    int width  = cols * cellSize;
    int height = rows * cellSize;

    cv::Mat minimap(height + 40, width, CV_8UC3, cv::Scalar(20, 20, 20));

    if (boardState.grid.empty()) return minimap;

    for (int r = 0; r < rows && r < (int)boardState.grid.size(); ++r) {
        for (int c = 0; c < cols && c < (int)boardState.grid[r].size(); ++c) {
            // r=0 は最下段 → 画像では一番下に描画
            int drawRow = rows - 1 - r;
            int x = c * cellSize;
            int y = drawRow * cellSize;

            if (boardState.grid[r][c] != 0) {
                MinoID mid = MinoID::Unknown;
                if (!boardState.colorGrid.empty() && r < (int)boardState.colorGrid.size()) {
                    mid = boardState.colorGrid[r][c];
                }
                cv::Scalar color = MinoIDColor(static_cast<int>(mid));
                cv::rectangle(minimap, cv::Rect(x+1, y+1, cellSize-2, cellSize-2), color, -1);
            }

            // グリッド線
            cv::rectangle(minimap, cv::Rect(x, y, cellSize, cellSize),
                cv::Scalar(50, 50, 50), 1);
        }
    }

    // Next / Hold テキスト
    int textY = height + 15;
    std::string nextStr = "Next: ";
    for (int i = 0; i < boardState.nextCount; ++i) {
        nextStr += MinoIDName(static_cast<int>(boardState.next[i]));
        nextStr += " ";
    }
    cv::putText(minimap, nextStr, cv::Point(2, textY),
        cv::FONT_HERSHEY_SIMPLEX, 0.35, cv::Scalar(200, 200, 200), 1);

    std::string holdStr = "Hold: ";
    holdStr += MinoIDName(static_cast<int>(boardState.hold));
    cv::putText(minimap, holdStr, cv::Point(2, textY + 15),
        cv::FONT_HERSHEY_SIMPLEX, 0.35, cv::Scalar(200, 200, 200), 1);

    return minimap;
}

// ============================================================================
// 情報パネル
// ============================================================================
cv::Mat DebugVisualizer::DrawInfoPanel(
    const BoardState& boardState,
    double captureTimeMs,
    double analyzeTimeMs,
    double fps
) {
    int panelW = 240;
    int panelH = 200;
    cv::Mat panel(panelH, panelW, CV_8UC3, cv::Scalar(30, 30, 30));

    auto putLine = [&](int row, const std::string& text, cv::Scalar color = cv::Scalar(200, 200, 200)) {
        cv::putText(panel, text, cv::Point(5, 18 + row * 20),
            cv::FONT_HERSHEY_SIMPLEX, 0.45, color, 1);
    };

    std::ostringstream ss;

    ss << "FPS: " << std::fixed << std::setprecision(1) << fps;
    putLine(0, ss.str(), cv::Scalar(0, 255, 0)); ss.str("");

    ss << "Capture: " << std::fixed << std::setprecision(2) << captureTimeMs << " ms";
    putLine(1, ss.str()); ss.str("");

    ss << "Analyze: " << std::fixed << std::setprecision(2) << analyzeTimeMs << " ms";
    putLine(2, ss.str()); ss.str("");

    ss << "Total:   " << std::fixed << std::setprecision(2) << (captureTimeMs + analyzeTimeMs) << " ms";
    putLine(3, ss.str()); ss.str("");

    putLine(4, "---");

    // ブロック数カウント
    int blockCount = 0;
    for (auto& row : boardState.grid) {
        for (auto v : row) blockCount += v;
    }
    ss << "Blocks: " << blockCount;
    putLine(5, ss.str()); ss.str("");

    // 最大高さ
    int maxH = 0;
    for (int r = (int)boardState.grid.size() - 1; r >= 0; --r) {
        for (auto v : boardState.grid[r]) {
            if (v != 0) { maxH = r + 1; goto found; }
        }
    }
    found:
    ss << "Height: " << maxH;
    putLine(6, ss.str()); ss.str("");

    ss << "Status: " << (boardState.valid ? "OK" : "INVALID");
    putLine(7, ss.str(), boardState.valid ? cv::Scalar(0, 255, 0) : cv::Scalar(0, 0, 255));

    return panel;
}

// ============================================================================
// ワンショット表示
// ============================================================================
void DebugVisualizer::Show(
    const cv::Mat& fullFrame,
    const ScreenConfig& config,
    const BoardState& boardState,
    double captureTimeMs,
    double fps
) {
    if (!config.debugDraw) return;

    // メインオーバーレイ
    cv::Mat overlay = DrawOverlay(fullFrame, config, boardState);

    // リサイズ（画面に収まるように）
    int maxW = 960;
    if (overlay.cols > maxW) {
        double scale = static_cast<double>(maxW) / overlay.cols;
        cv::resize(overlay, overlay, cv::Size(), scale, scale);
    }
    cv::imshow("Tetris Vision - Capture", overlay);

    // ミニマップ
    cv::Mat minimap = DrawBoardMinimap(boardState);
    cv::imshow("Tetris Vision - Board", minimap);

    // 情報パネル
    cv::Mat info = DrawInfoPanel(boardState, captureTimeMs, boardState.analyzeTimeMs, fps);
    cv::imshow("Tetris Vision - Info", info);
}

} // namespace vision
