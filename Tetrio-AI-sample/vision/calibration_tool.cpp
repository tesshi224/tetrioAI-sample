// ============================================================================
// calibration_tool.cpp — ROI キャリブレーションツール
// ============================================================================
// ■ 役割:
//   TETR.IO のスクリーンショットを読み込み、マウスで ROI を指定して
//   ScreenConfig に書き込むべき座標値を出力する
//
// ■ 使い方:
//   1. まず vision_main --screenshot capture.png でスクリーンショットを撮る
//   2. calibration_tool capture.png を実行
//   3. マウスでドラッグして盤面・Next・Hold の領域を選択
//   4. コンソールに表示される座標を ScreenConfig.h にコピペ
//
// ■ キー操作:
//   1 : 盤面(Board)の ROI 選択モード
//   2 : Next領域の ROI 選択モード
//   3 : Hold領域の ROI 選択モード
//   r : リセット
//   s : 現在の設定を表示
//   q : 終了
// ============================================================================

#include <opencv2/core.hpp>
#include <opencv2/highgui.hpp>
#include <opencv2/imgproc.hpp>
#include <opencv2/imgcodecs.hpp>
#include <iostream>
#include <string>

#include "ScreenConfig.h"

// 選択モード
enum class SelectMode { Board, Next, Hold };
static SelectMode g_mode = SelectMode::Board;

// 選択結果
struct ROIResult {
    cv::Rect rect;
    bool valid = false;
};

static ROIResult g_boardROI;
static ROIResult g_nextROI;
static ROIResult g_holdROI;

// マウス状態
static bool g_dragging = false;
static cv::Point g_dragStart;
static cv::Point g_dragEnd;
static cv::Mat g_image;
static cv::Mat g_display;

static const char* ModeName(SelectMode m) {
    switch (m) {
        case SelectMode::Board: return "BOARD";
        case SelectMode::Next:  return "NEXT";
        case SelectMode::Hold:  return "HOLD";
    }
    return "?";
}

static void Redraw() {
    g_display = g_image.clone();

    auto drawROI = [](cv::Mat& img, const ROIResult& roi, const std::string& label, cv::Scalar color) {
        if (!roi.valid) return;
        cv::rectangle(img, roi.rect, color, 2);
        cv::putText(img, label,
            cv::Point(roi.rect.x, roi.rect.y - 5),
            cv::FONT_HERSHEY_SIMPLEX, 0.6, color, 2);
    };

    drawROI(g_display, g_boardROI, "Board", cv::Scalar(0, 255, 0));
    drawROI(g_display, g_nextROI,  "Next",  cv::Scalar(255, 255, 0));
    drawROI(g_display, g_holdROI,  "Hold",  cv::Scalar(0, 255, 255));

    // ドラッグ中の矩形
    if (g_dragging) {
        cv::rectangle(g_display,
            cv::Rect(g_dragStart, g_dragEnd),
            cv::Scalar(255, 0, 255), 1);
    }

    // モード表示
    std::string modeText = "Mode: " + std::string(ModeName(g_mode)) + "  (1=Board 2=Next 3=Hold)";
    cv::putText(g_display, modeText,
        cv::Point(10, g_display.rows - 10),
        cv::FONT_HERSHEY_SIMPLEX, 0.5, cv::Scalar(200, 200, 200), 1);

    // マウス座標
    std::string posText = "(" + std::to_string(g_dragEnd.x) + ", " + std::to_string(g_dragEnd.y) + ")";
    cv::putText(g_display, posText,
        cv::Point(g_display.cols - 150, g_display.rows - 10),
        cv::FONT_HERSHEY_SIMPLEX, 0.4, cv::Scalar(200, 200, 200), 1);

    cv::imshow("Calibration Tool", g_display);
}

static void OnMouse(int event, int x, int y, int /*flags*/, void* /*userdata*/) {
    g_dragEnd = cv::Point(x, y);

    if (event == cv::EVENT_LBUTTONDOWN) {
        g_dragging = true;
        g_dragStart = cv::Point(x, y);
    }

    if (event == cv::EVENT_LBUTTONUP && g_dragging) {
        g_dragging = false;
        cv::Rect selected(g_dragStart, cv::Point(x, y));

        // 正規化（負のサイズを許容）
        if (selected.width < 0) { selected.x += selected.width; selected.width = -selected.width; }
        if (selected.height < 0) { selected.y += selected.height; selected.height = -selected.height; }

        switch (g_mode) {
            case SelectMode::Board: g_boardROI = { selected, true }; break;
            case SelectMode::Next:  g_nextROI  = { selected, true }; break;
            case SelectMode::Hold:  g_holdROI  = { selected, true }; break;
        }

        std::cout << "[" << ModeName(g_mode) << "] ROI = { "
                  << selected.x << ", " << selected.y << ", "
                  << selected.width << ", " << selected.height << " }" << std::endl;
    }

    Redraw();
}

static void PrintConfig() {
    std::cout << std::endl;
    std::cout << "// ---- Paste into ScreenConfig.h ----" << std::endl;
    if (g_boardROI.valid) {
        auto& r = g_boardROI.rect;
        std::cout << "Rect boardROI = { " << r.x << ", " << r.y << ", " << r.width << ", " << r.height << " };" << std::endl;
    }
    if (g_nextROI.valid) {
        auto& r = g_nextROI.rect;
        std::cout << "Rect nextAreaROI = { " << r.x << ", " << r.y << ", " << r.width << ", " << r.height << " };" << std::endl;
    }
    if (g_holdROI.valid) {
        auto& r = g_holdROI.rect;
        std::cout << "Rect holdROI = { " << r.x << ", " << r.y << ", " << r.width << ", " << r.height << " };" << std::endl;
    }
    std::cout << "// ------------------------------------" << std::endl;
    std::cout << std::endl;
}

// 現在の選択結果を ScreenConfig にコピーし YAML へ保存する。
// NEXT スロットは Next 領域の高さから自動等分する（5 個等サイズ）。
static bool SaveConfigToYaml(const std::string& path) {
    vision::ScreenConfig cfg; // デフォルト値から開始

    // 既存の設定ファイルがあれば上塗りベースとして読む
    cfg.LoadFromFile(path);

    auto toScreenRect = [](const cv::Rect& r) {
        vision::Rect out;
        out.x = r.x; out.y = r.y; out.width = r.width; out.height = r.height;
        return out;
    };

    if (g_boardROI.valid) cfg.boardROI    = toScreenRect(g_boardROI.rect);
    if (g_nextROI.valid)  cfg.nextAreaROI = toScreenRect(g_nextROI.rect);
    if (g_holdROI.valid)  cfg.holdROI     = toScreenRect(g_holdROI.rect);

    // NEXT スロット自動レイアウト: 5 個等分 + 少し余白
    if (g_nextROI.valid) {
        const int slotW   = cfg.nextAreaROI.width - 20;
        const int slotH   = (cfg.nextAreaROI.height - 16) / 5 - 14;
        cfg.AutoLayoutNextSlots(slotW, slotH, 8, 14);
    }

    bool ok = cfg.SaveToFile(path);
    if (ok) {
        std::cout << "[Calibration] Saved YAML: " << path << std::endl;
    } else {
        std::cerr << "[Calibration] Save FAILED: " << path << std::endl;
    }
    return ok;
}

int main(int argc, char* argv[]) {
    if (argc < 2) {
        std::cout << "Usage: calibration_tool <screenshot.png> [output.yaml]" << std::endl;
        std::cout << std::endl;
        std::cout << "First capture a screenshot:" << std::endl;
        std::cout << "  tetris_vision --screenshot capture.png" << std::endl;
        return 1;
    }

    std::string imagePath  = argv[1];
    std::string outYamlPath = (argc >= 3) ? argv[2] : "screen_config.yaml";

    g_image = cv::imread(imagePath);

    if (g_image.empty()) {
        std::cerr << "Failed to load: " << imagePath << std::endl;
        return 1;
    }

    std::cout << "Image loaded: " << g_image.cols << "x" << g_image.rows << std::endl;
    std::cout << "Output YAML:  " << outYamlPath << std::endl;
    std::cout << std::endl;
    std::cout << "Keys:" << std::endl;
    std::cout << "  1     : Select BOARD ROI" << std::endl;
    std::cout << "  2     : Select NEXT ROI" << std::endl;
    std::cout << "  3     : Select HOLD ROI" << std::endl;
    std::cout << "  s     : Print config (stdout)" << std::endl;
    std::cout << "  w/ENTER : Save to YAML" << std::endl;
    std::cout << "  r     : Reset all" << std::endl;
    std::cout << "  q/ESC : Quit" << std::endl;
    std::cout << std::endl;

    cv::namedWindow("Calibration Tool", cv::WINDOW_AUTOSIZE);
    cv::setMouseCallback("Calibration Tool", OnMouse, nullptr);
    Redraw();

    while (true) {
        int key = cv::waitKey(30);
        if (key == 'q' || key == 27) break;
        if (key == '1') { g_mode = SelectMode::Board; std::cout << "Mode: BOARD" << std::endl; }
        if (key == '2') { g_mode = SelectMode::Next;  std::cout << "Mode: NEXT" << std::endl; }
        if (key == '3') { g_mode = SelectMode::Hold;  std::cout << "Mode: HOLD" << std::endl; }
        if (key == 'r') {
            g_boardROI.valid = false;
            g_nextROI.valid = false;
            g_holdROI.valid = false;
            std::cout << "Reset all ROIs" << std::endl;
            Redraw();
        }
        if (key == 's') PrintConfig();
        if (key == 'w' || key == 13 /* ENTER */) {
            SaveConfigToYaml(outYamlPath);
        }
    }

    PrintConfig();
    cv::destroyAllWindows();
    return 0;
}
