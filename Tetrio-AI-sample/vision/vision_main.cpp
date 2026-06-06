// ============================================================================
// vision_main.cpp — フェーズ1 メインループ
// ============================================================================
// キャプチャ → 解析 → デバッグ可視化 のパイプライン
//
// ■ 実行方法:
//   1. TETR.IO をブラウザ or デスクトップアプリで起動
//   2. このプログラムを実行
//   3. ウィンドウが見つかればキャプチャ開始
//   4. 'q' キーで終了, 'p' キーでスクリーンショット保存
//   5. 's' キーで ROI 設定モードに入る
//
// ■ ビルド:
//   CMake + OpenCV が必要。詳細は CMakeLists.txt 参照。
//
// ■ コマンドライン引数:
//   --title <ウィンドウ名>   : キャプチャ対象 (デフォルト: "TETR.IO")
//   --interval <ms>          : キャプチャ間隔 (デフォルト: 16ms)
//   --no-debug               : デバッグ描画を無効化
//   --screenshot <path>      : 起動時にスクリーンショットを1枚撮って終了
//   --analyze-image <path>   : 画像1枚を静止画解析して結果を出力
//   --save-overlay <path>    : 静止画解析時のオーバーレイ保存先
// ============================================================================

#ifdef _WIN32

#include "ScreenConfig.h"
#include "ScreenCapturer.h"
#include "BoardAnalyzer.h"
#include "DebugVisualizer.h"

#include <opencv2/highgui.hpp>
#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>
#include <iostream>
#include <string>
#include <chrono>

// ============================================================================
// コマンドライン引数パーサー（簡易版）
// ============================================================================
struct Args {
    std::wstring windowTitle = L"TETR.IO";
    int intervalMs           = 16;
    bool debugDraw           = true;
    std::string screenshotPath;   // 空なら撮らない
    std::string analyzeImagePath; // 静止画解析モード
    std::string saveOverlayPath;  // 解析オーバーレイ保存先
};

static Args ParseArgs(int argc, char* argv[]) {
    Args args;
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--title" && i + 1 < argc) {
            // char* → wstring 変換（ASCII限定の簡易版）
            std::string s = argv[++i];
            args.windowTitle = std::wstring(s.begin(), s.end());
        }
        else if (arg == "--interval" && i + 1 < argc) {
            args.intervalMs = std::stoi(argv[++i]);
        }
        else if (arg == "--no-debug") {
            args.debugDraw = false;
        }
        else if (arg == "--screenshot" && i + 1 < argc) {
            args.screenshotPath = argv[++i];
        }
        else if (arg == "--analyze-image" && i + 1 < argc) {
            args.analyzeImagePath = argv[++i];
        }
        else if (arg == "--save-overlay" && i + 1 < argc) {
            args.saveOverlayPath = argv[++i];
        }
    }
    return args;
}

// ============================================================================
// ROI 調整用マウスコールバック
// ============================================================================
struct MouseState {
    int x = 0, y = 0;
    bool clicking = false;
    int startX = 0, startY = 0;
};
static MouseState g_mouse;

static void OnMouse(int event, int x, int y, int /*flags*/, void* /*userdata*/) {
    g_mouse.x = x;
    g_mouse.y = y;
    if (event == cv::EVENT_LBUTTONDOWN) {
        g_mouse.clicking = true;
        g_mouse.startX = x;
        g_mouse.startY = y;
    }
    if (event == cv::EVENT_LBUTTONUP) {
        g_mouse.clicking = false;
        std::cout << "[ROI] Selected: ("
                  << g_mouse.startX << "," << g_mouse.startY << ") -> ("
                  << x << "," << y << ")"
                  << "  =  {" << g_mouse.startX << ", " << g_mouse.startY
                  << ", " << (x - g_mouse.startX) << ", " << (y - g_mouse.startY) << "}"
                  << std::endl;
    }
}

static int CountBlocks(const vision::BoardState& state) {
    int blocks = 0;
    for (const auto& row : state.grid) {
        for (int v : row) blocks += (v != 0) ? 1 : 0;
    }
    return blocks;
}

static int EstimateStackHeight(const vision::BoardState& state) {
    for (int r = static_cast<int>(state.grid.size()) - 1; r >= 0; --r) {
        for (int v : state.grid[r]) {
            if (v != 0) return r + 1;
        }
    }
    return 0;
}

static int EstimateHoles(const vision::BoardState& state) {
    if (state.grid.empty()) return 0;

    int rows = static_cast<int>(state.grid.size());
    int cols = static_cast<int>(state.grid[0].size());
    int holes = 0;

    for (int c = 0; c < cols; ++c) {
        bool seenBlock = false;
        for (int r = rows - 1; r >= 0; --r) {
            int v = (c < static_cast<int>(state.grid[r].size())) ? state.grid[r][c] : 0;
            if (v != 0) {
                seenBlock = true;
            } else if (seenBlock) {
                ++holes;
            }
        }
    }

    return holes;
}

static void PrintStaticAnalysis(const vision::BoardState& boardState) {
    std::cout << "[AnalyzeImage] valid=" << (boardState.valid ? "true" : "false") << std::endl;
    std::cout << "[AnalyzeImage] hold="
              << vision::DebugVisualizer::MinoIDName(static_cast<int>(boardState.hold))
              << std::endl;

    std::cout << "[AnalyzeImage] nextCount=" << boardState.nextCount << " next=";
    for (int i = 0; i < 5; ++i) {
        if (i) std::cout << " ";
        std::cout << vision::DebugVisualizer::MinoIDName(static_cast<int>(boardState.next[i]));
    }
    std::cout << std::endl;

    std::cout << "[AnalyzeImage] blocks=" << CountBlocks(boardState)
              << " height=" << EstimateStackHeight(boardState)
              << " holes=" << EstimateHoles(boardState)
              << std::endl;
}

// ============================================================================
// メイン
// ============================================================================
int main(int argc, char* argv[]) {
    std::cout << "=============================================" << std::endl;
    std::cout << "  Tetris Vision Module — Phase 1" << std::endl;
    std::cout << "  OpenCV Screen Capture & Analysis" << std::endl;
    std::cout << "=============================================" << std::endl;
    std::cout << std::endl;

    Args args = ParseArgs(argc, argv);

    // ---- 設定 ----
    vision::ScreenConfig config;
    config.windowTitle = args.windowTitle;
    config.captureIntervalMs = args.intervalMs;
    config.debugDraw = args.debugDraw;

    if (!args.analyzeImagePath.empty()) {
        cv::Mat image = cv::imread(args.analyzeImagePath, cv::IMREAD_COLOR);
        if (image.empty()) {
            std::cerr << "[AnalyzeImage] Failed to load image: " << args.analyzeImagePath << std::endl;
            return 1;
        }

        config.AutoScale(image.cols, image.rows);

        vision::BoardAnalyzer analyzer;
        analyzer.Init(config);
        analyzer.LoadTemplates(config);

        vision::BoardState boardState = analyzer.Analyze(image);
        PrintStaticAnalysis(boardState);

        if (!args.saveOverlayPath.empty()) {
            cv::Mat overlay = vision::DebugVisualizer::DrawOverlay(image, config, boardState);
            if (!cv::imwrite(args.saveOverlayPath, overlay)) {
                std::cerr << "[AnalyzeImage] Failed to save overlay: " << args.saveOverlayPath << std::endl;
                return 1;
            }
            std::cout << "[AnalyzeImage] Overlay saved: " << args.saveOverlayPath << std::endl;
        }

        return boardState.valid ? 0 : 1;
    }

    // ---- ScreenCapturer 初期化 ----
    vision::ScreenCapturer capturer;

    std::cout << "[Main] Searching for window: ";
    std::wcout << config.windowTitle << std::endl;

    if (!capturer.Init(config)) {
        std::cerr << std::endl;
        std::cerr << "=========================================" << std::endl;
        std::cerr << "  ERROR: Target window not found!" << std::endl;
        std::cerr << "=========================================" << std::endl;
        std::cerr << std::endl;
        std::cerr << "Make sure TETR.IO is running." << std::endl;
        std::cerr << "You can specify a different window title with:" << std::endl;
        std::cerr << "  --title \"Window Name\"" << std::endl;
        std::cerr << std::endl;
        std::cerr << "Press Enter to exit..." << std::endl;
        std::cin.get();
        return 1;
    }

    // 実解像度に合わせてスケーリング
    config.AutoScale(capturer.GetWidth(), capturer.GetHeight());

    std::cout << "[Main] Window found: " << capturer.GetWidth() << "x" << capturer.GetHeight() << std::endl;
    std::cout << "[Main] Scale: " << config.scaleX << "x" << config.scaleY << std::endl;

    // ---- BoardAnalyzer 初期化 ----
    vision::BoardAnalyzer analyzer;
    analyzer.Init(config);
    analyzer.LoadTemplates(config);  // テンプレなければ色ベースにフォールバック

    // ---- スクリーンショットモード ----
    if (!args.screenshotPath.empty()) {
        auto result = capturer.Capture();
        if (result.success) {
            cv::imwrite(args.screenshotPath, result.image);
            std::cout << "[Main] Screenshot saved: " << args.screenshotPath << std::endl;
        } else {
            std::cerr << "[Main] Screenshot failed" << std::endl;
        }
        return 0;
    }

    // ---- メインループ ----
    std::cout << std::endl;
    std::cout << "Controls:" << std::endl;
    std::cout << "  q     : Quit" << std::endl;
    std::cout << "  p     : Save screenshot" << std::endl;
    std::cout << "  g     : Toggle grid overlay" << std::endl;
    std::cout << "  r     : Toggle ROI overlay" << std::endl;
    std::cout << "  d     : Toggle debug draw" << std::endl;
    std::cout << "  Space : Pause/Resume" << std::endl;
    std::cout << std::endl;

    cv::namedWindow("Tetris Vision - Capture", cv::WINDOW_AUTOSIZE);
    cv::setMouseCallback("Tetris Vision - Capture", OnMouse, nullptr);

    bool paused = false;
    int frameCount = 0;
    double fps = 0.0;
    auto fpsTimer = std::chrono::high_resolution_clock::now();
    int screenshotCount = 0;

    vision::BoardState lastBoardState;

    while (true) {
        auto loopStart = std::chrono::high_resolution_clock::now();

        // ---- キー入力 ----
        int key = cv::waitKey(1);
        if (key == 'q' || key == 27) break;  // q or ESC

        if (key == 'p') {
            // スクリーンショット
            auto result = capturer.Capture();
            if (result.success) {
                std::string path = "screenshot_" + std::to_string(screenshotCount++) + ".png";
                cv::imwrite(path, result.image);
                std::cout << "[Main] Screenshot saved: " << path << std::endl;
            }
        }
        if (key == 'g') config.debugShowGrid = !config.debugShowGrid;
        if (key == 'r') config.debugShowROI  = !config.debugShowROI;
        if (key == 'd') config.debugDraw     = !config.debugDraw;
        if (key == ' ') paused = !paused;

        if (paused) continue;

        // ---- ウィンドウ有効性チェック ----
        if (!capturer.IsValid()) {
            std::cout << "[Main] Window lost. Searching..." << std::endl;
            if (!capturer.RefreshWindow()) {
                cv::Mat lostScreen(200, 400, CV_8UC3, cv::Scalar(30, 30, 30));
                cv::putText(lostScreen, "Window not found...",
                    cv::Point(20, 100), cv::FONT_HERSHEY_SIMPLEX, 0.7,
                    cv::Scalar(0, 0, 255), 2);
                cv::imshow("Tetris Vision - Capture", lostScreen);
                cv::waitKey(1000);
                continue;
            }
            config.AutoScale(capturer.GetWidth(), capturer.GetHeight());
            analyzer.Init(config);
        }

        // ---- キャプチャ ----
        const cv::Mat& frame = capturer.CaptureRef();
        if (frame.empty()) continue;

        double captureMs = capturer.GetLastCaptureTimeMs();

        // ---- 解析 ----
        vision::BoardState boardState = analyzer.Analyze(frame);
        lastBoardState = boardState;

        // ---- FPS 計算 ----
        ++frameCount;
        auto now = std::chrono::high_resolution_clock::now();
        double elapsed = std::chrono::duration<double>(now - fpsTimer).count();
        if (elapsed >= 1.0) {
            fps = frameCount / elapsed;
            frameCount = 0;
            fpsTimer = now;
        }

        // ---- デバッグ可視化 ----
        vision::DebugVisualizer::Show(frame, config, boardState, captureMs, fps);

        // ---- フレームレート制御 ----
        auto loopEnd = std::chrono::high_resolution_clock::now();
        double loopMs = std::chrono::duration<double, std::milli>(loopEnd - loopStart).count();
        int sleepMs = config.captureIntervalMs - static_cast<int>(loopMs);
        if (sleepMs > 0) {
            cv::waitKey(sleepMs);
        }
    }

    cv::destroyAllWindows();
    std::cout << "[Main] Finished." << std::endl;

    return 0;
}

#else // !_WIN32

#include <iostream>
int main() {
    std::cerr << "This module requires Windows (GDI BitBlt capture)." << std::endl;
    std::cerr << "For other platforms, use DXGI or X11 capture." << std::endl;
    return 1;
}

#endif
