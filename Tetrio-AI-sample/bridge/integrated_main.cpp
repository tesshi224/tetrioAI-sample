// ============================================================================
// integrated_main.cpp — 統合メインループ
// ============================================================================
// キャプチャ → 盤面解析 → AI思考 → 最適手表示 → (任意)キー送信
//
// ■ パイプライン:
//   1. ScreenCapturer:  TETR.IO ウィンドウをキャプチャ (BitBlt)
//   2. BoardAnalyzer:   キャプチャ画像 → BoardState (10×20グリッド + Next/Hold)
//   3. VisionBridge:    BoardState → GameState (AI入力形式)
//   4. BeamSearchAI:    GameState → 最適配置 (Placement)
//   5. Input Planner:   Placement → キー列 (左/右/下/回転/ホールド/ハードドロップ)
//   6. Windows Input:   SendInput でゲームへ送信
//   7. DebugVisualizer: 結果をオーバーレイ表示
// ============================================================================

#ifdef _WIN32

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "../vision/ScreenConfig.h"
#include "../vision/ScreenCapturer.h"
#include "../vision/BoardAnalyzer.h"
#include "../vision/DebugVisualizer.h"

#include "../src/TetrisAI.h"
#include "VisionBridge.h"
#include "InputWorker.h"

#include <opencv2/highgui.hpp>
#include <opencv2/imgproc.hpp>
#include <iostream>
#include <iomanip>
#include <string>
#include <sstream>
#include <chrono>
#include <vector>
#include <deque>
#include <unordered_map>
#include <algorithm>
#include <cmath>

// ============================================================================
// コマンドライン引数
// ============================================================================
struct IntegratedArgs {
    std::wstring windowTitle = L"TETR.IO";
    int  intervalMs    = 33;     // ≈ 30fps
    // 高速・高性能寄りのデフォルト。深さを浅くし短時間で確度の高い手を返す。
    // 500ms/depth=12 では 1 手あたり 15 フレーム以上思考で間に合わず、結果的に
    // ソフトドロップ依存の劣化手が積み重なっていた。
    int  beamWidth     = 400;    // SearchTuning::baseBeamWidth と整合
    int  maxDepth      = 7;
    double aiTimeMs    = 180.0;
    bool debugDraw     = true;
    bool enableAI      = true;
    bool aiLog         = true;   // [AI] テレメトリを stdout へ出すか (--no-ai-log で無効化)

    // 入力制御
    bool enableInput   = true;   // true: AI手をWindows入力送信
    bool dryRunInput   = false;  // true: 送信せずログのみ
    int inputTapMs     = 18;
    int inputGapMs     = 10;

    // handling近似 (TETR.IO)
    double frameRate   = 60.0;
    double dasFrames   = 7.7;
    double arrFrames   = 2.0;
    double dcdFrames   = 2.0;
    double sdfFactor   = 40.0;

    // コンフィグ / キャリブレーション
    std::string configPath = "tetris_config.yaml";
    bool calibrate = false;  // 起動時にキャリブレーションモードに入る
};

static IntegratedArgs ParseArgs(int argc, char* argv[]) {
    IntegratedArgs args;
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--title" && i + 1 < argc) {
            std::string s = argv[++i];
            args.windowTitle = std::wstring(s.begin(), s.end());
        }
        else if (arg == "--interval" && i + 1 < argc) {
            args.intervalMs = std::stoi(argv[++i]);
        }
        else if (arg == "--beam" && i + 1 < argc) {
            args.beamWidth = std::stoi(argv[++i]);
        }
        else if (arg == "--depth" && i + 1 < argc) {
            args.maxDepth = std::stoi(argv[++i]);
        }
        else if (arg == "--time" && i + 1 < argc) {
            args.aiTimeMs = std::stod(argv[++i]);
        }
        else if (arg == "--no-debug") {
            args.debugDraw = false;
        }
        else if (arg == "--no-ai") {
            args.enableAI = false;
        }
        else if (arg == "--no-ai-log") {
            args.aiLog = false;
        }
        else if (arg == "--no-input") {
            args.enableInput = false;
        }
        else if (arg == "--input") {
            args.enableInput = true;
        }
        else if (arg == "--dry-input") {
            args.dryRunInput = true;
        }
        else if (arg == "--input-tap" && i + 1 < argc) {
            args.inputTapMs = std::max(1, std::stoi(argv[++i]));
        }
        else if (arg == "--input-gap" && i + 1 < argc) {
            args.inputGapMs = std::max(0, std::stoi(argv[++i]));
        }
        else if (arg == "--fps" && i + 1 < argc) {
            args.frameRate = std::max(30.0, std::stod(argv[++i]));
        }
        else if (arg == "--dasf" && i + 1 < argc) {
            args.dasFrames = std::max(0.5, std::stod(argv[++i]));
        }
        else if (arg == "--arrf" && i + 1 < argc) {
            args.arrFrames = std::max(0.5, std::stod(argv[++i]));
        }
        else if (arg == "--dcdf" && i + 1 < argc) {
            args.dcdFrames = std::max(0.5, std::stod(argv[++i]));
        }
        else if (arg == "--sdf" && i + 1 < argc) {
            args.sdfFactor = std::max(1.0, std::stod(argv[++i]));
        }
        else if (arg == "--config" && i + 1 < argc) {
            args.configPath = argv[++i];
        }
        else if (arg == "--calibrate") {
            args.calibrate = true;
        }
    }
    return args;
}

// ============================================================================
// 入力キー定義 (ローカル列挙 — BFS経路生成で使用)
// ============================================================================
enum class LocalKey {
    Left,
    Right,
    SoftDrop,
    HardDrop,
    RotLeft,
    RotRight,
    Rot180,
    Hold,
};

static const char* KeyName(LocalKey k) {
    switch (k) {
        case LocalKey::Left:     return "LEFT";
        case LocalKey::Right:    return "RIGHT";
        case LocalKey::SoftDrop: return "DOWN";
        case LocalKey::HardDrop: return "SPACE";
        case LocalKey::RotLeft:  return "Z";
        case LocalKey::RotRight: return "UP/X";
        case LocalKey::Rot180:   return "A";
        case LocalKey::Hold:     return "C";
    }
    return "?";
}

// LocalKey → bridge::GameKey 変換 (InputWorker 用)
static bridge::GameKey ToBridgeKey(LocalKey k) {
    switch (k) {
        case LocalKey::Left:     return bridge::GameKey::Left;
        case LocalKey::Right:    return bridge::GameKey::Right;
        case LocalKey::SoftDrop: return bridge::GameKey::SoftDrop;
        case LocalKey::HardDrop: return bridge::GameKey::HardDrop;
        case LocalKey::RotLeft:  return bridge::GameKey::RotateCCW;
        case LocalKey::RotRight: return bridge::GameKey::RotateCW;
        case LocalKey::Rot180:   return bridge::GameKey::Rotate180;
        case LocalKey::Hold:     return bridge::GameKey::Hold;
    }
    return bridge::GameKey::HardDrop;
}

struct RuntimeHandling {
    int dasMs = 128;
    int arrMs = 33;
    int dcdMs = 33;
    int softDropStepMs = 1;
};

static int FramesToMs(double frames, double frameRate) {
    double fr = (frameRate > 1.0) ? frameRate : 60.0;
    return std::max(1, static_cast<int>(std::lround((1000.0 * frames) / fr)));
}

static RuntimeHandling BuildRuntimeHandling(const IntegratedArgs& args) {
    RuntimeHandling rt;
    rt.dasMs = FramesToMs(std::max(0.5, args.dasFrames), args.frameRate);
    rt.arrMs = FramesToMs(std::max(0.5, args.arrFrames), args.frameRate);
    rt.dcdMs = FramesToMs(std::max(0.5, args.dcdFrames), args.frameRate);

    double sdf = std::max(1.0, args.sdfFactor);
    double stepMs = (1000.0 / std::max(30.0, args.frameRate)) / sdf;
    rt.softDropStepMs = std::max(1, static_cast<int>(std::lround(stepMs)));
    return rt;
}

// ============================================================================
// SetForegroundWindow 回避 (Phase 4.4)
// ============================================================================
static void EnsureForeground(HWND targetHwnd) {
    if (!targetHwnd || !IsWindow(targetHwnd)) return;
    if (GetForegroundWindow() == targetHwnd) return;

    // SystemParametersInfo で foreground lock timeout を 0 に (管理者権限推奨)
    SystemParametersInfoA(SPI_SETFOREGROUNDLOCKTIMEOUT, 0, nullptr, SPIF_SENDCHANGE);

    // AttachThreadInput ハック: フォアグラウンドスレッドの入力キューに紐付けて
    // SetForegroundWindow の制限を回避する
    DWORD fgThread = GetWindowThreadProcessId(GetForegroundWindow(), nullptr);
    DWORD myThread = GetCurrentThreadId();
    bool attached = false;
    if (fgThread != myThread) {
        attached = (AttachThreadInput(myThread, fgThread, TRUE) != 0);
    }

    // ALT プレフィックスを送ることで「直前にキーボード入力があった」状態にし、
    // フォアグラウンド制限をさらに緩和する
    INPUT altInput = {};
    altInput.type = INPUT_KEYBOARD;
    altInput.ki.wVk = VK_MENU;
    SendInput(1, &altInput, sizeof(INPUT));
    altInput.ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(1, &altInput, sizeof(INPUT));

    SetForegroundWindow(targetHwnd);

    if (attached) {
        AttachThreadInput(myThread, fgThread, FALSE);
    }
}

// ============================================================================
// Placement -> キー列 変換（到達可能状態BFS）
// ============================================================================
struct PlanState {
    int x;
    int y;
    int rot;
    int lastKick;
};

struct PrevStep {
    std::uint64_t parent = 0;
    int action = -1;
};

static std::uint64_t EncodePlanState(const PlanState& s) {
    std::uint64_t x = static_cast<std::uint64_t>(s.x + 8) & 0x3f;
    std::uint64_t y = static_cast<std::uint64_t>(s.y + 8) & 0x3f;
    std::uint64_t r = static_cast<std::uint64_t>(s.rot) & 0x3;
    std::uint64_t k = static_cast<std::uint64_t>(s.lastKick) & 0x7;
    return x | (y << 6) | (r << 12) | (k << 14);
}

static bool TryRotateWithSRS(
    const Board& board,
    MinoType type,
    const PlanState& in,
    bool clockwise,
    PlanState& out
) {
    out = in;
    out.rot = (in.rot + (clockwise ? 1 : 3)) & 3;

    if (!board.Collision(type, out.rot, in.x, in.y)) {
        out.x = in.x;
        out.y = in.y;
        out.lastKick = 1;
        return true;
    }

    if (type == MinoType::O) {
        return false;
    }

    int idx = static_cast<int>(type);
    const KickData& table = clockwise ? SRS_KICK_A[idx][in.rot] : SRS_KICK_B[idx][in.rot];

    for (int i = 0; i < 4; ++i) {
        int nx = in.x + table.offsets[i].x;
        int ny = in.y + table.offsets[i].y;
        if (!board.Collision(type, out.rot, nx, ny)) {
            out.x = nx;
            out.y = ny;
            out.lastKick = i + 2;
            return true;
        }
    }

    return false;
}

// ■ Bug fix (lastKick 過剰一致による経路探索失敗):
//   従来は s.lastKick != move.lastKick で即不一致としていた。しかし lastKick は
//   「最後にどのキックで入ったか」という到達経路の副産物に過ぎず、最終的に盤面に
//   占める (x, y, rot) が同じなら入力としては等価である（ハードドロップで確定）。
//   横移動主体の BFS では lastKick が move.lastKick (回転キック由来の 1〜5) と
//   一致しないため、AI が選んだ配置への経路がしばしば「見つからない」と誤判定され、
//   その結果ピースが横移動されないまま中央でハードドロップされていた。
//   → lastKick の一致要求を撤廃し、最終的な占有位置 (x, y, rot) のみで判定する。
static bool MatchesPlacementAfterHardDrop(
    const Board& board,
    MinoType piece,
    const PlanState& s,
    const Placement& move
) {
    if (s.x != move.x || s.rot != (move.rot & 3)) return false;
    int landingY = s.y - board.CalcDropDistance(piece, s.rot, s.x, s.y);
    return landingY == move.y;
}

static bool MatchesPlacementExact(const PlanState& s, const Placement& move) {
    return s.x == move.x
        && s.y == move.y
        && s.rot == (move.rot & 3);
}

static bool FindInputPath(
    const Board& board,
    MinoType piece,
    const PlanState& start,
    const Placement& move,
    bool allowSoftDrop,
    std::vector<LocalKey>& outKeys
) {
    outKeys.clear();

    std::deque<PlanState> q;
    std::unordered_map<std::uint64_t, PrevStep> prev;

    std::uint64_t rootKey = EncodePlanState(start);
    prev[rootKey] = PrevStep{rootKey, -1};
    q.push_back(start);

    std::uint64_t foundKey = 0;
    bool found = false;

    while (!q.empty()) {
        PlanState cur = q.front();
        q.pop_front();

        bool reached = allowSoftDrop
            ? MatchesPlacementExact(cur, move)
            : MatchesPlacementAfterHardDrop(board, piece, cur, move);
        if (reached) {
            found = true;
            foundKey = EncodePlanState(cur);
            break;
        }

        // 0:left 1:right 2:rotL 3:rotR 4:softDrop
        int actionCount = allowSoftDrop ? 5 : 4;
        for (int action = 0; action < actionCount; ++action) {
            PlanState nx = cur;
            bool ok = false;

            if (action == 0) {
                nx.x = cur.x - 1;
                nx.lastKick = 0;
                ok = !board.Collision(piece, nx.rot, nx.x, nx.y);
            } else if (action == 1) {
                nx.x = cur.x + 1;
                nx.lastKick = 0;
                ok = !board.Collision(piece, nx.rot, nx.x, nx.y);
            } else if (action == 2) {
                ok = TryRotateWithSRS(board, piece, cur, false, nx);
            } else if (action == 3) {
                ok = TryRotateWithSRS(board, piece, cur, true, nx);
            } else if (action == 4) {
                nx.y = cur.y - 1;
                nx.lastKick = 0;
                ok = !board.Collision(piece, nx.rot, nx.x, nx.y);
            }

            if (!ok) continue;

            std::uint64_t k = EncodePlanState(nx);
            if (prev.find(k) != prev.end()) continue;

            prev[k] = PrevStep{EncodePlanState(cur), action};
            q.push_back(nx);
        }
    }

    if (!found) return false;

    std::vector<int> revActions;
    std::uint64_t cur = foundKey;
    while (cur != rootKey) {
        auto it = prev.find(cur);
        if (it == prev.end()) return false;
        revActions.push_back(it->second.action);
        cur = it->second.parent;
    }
    std::reverse(revActions.begin(), revActions.end());

    for (int a : revActions) {
        if (a == 0)      outKeys.push_back(LocalKey::Left);
        else if (a == 1) outKeys.push_back(LocalKey::Right);
        else if (a == 2) outKeys.push_back(LocalKey::RotLeft);
        else if (a == 3) outKeys.push_back(LocalKey::RotRight);
        else if (a == 4) outKeys.push_back(LocalKey::SoftDrop);
    }
    outKeys.push_back(LocalKey::HardDrop);
    return true;
}

static bool PlanKeySequence(
    const GameState& state,
    const Placement& move,
    std::vector<LocalKey>& outKeys
) {
    outKeys.clear();

    if (move.type == MinoType::None) {
        return false;
    }

    Board board = state.board;
    MinoType piece = move.type;

    PlanState start{0, 0, 0, 0};
    if (move.usedHold) {
        start = {TetrisConst::SPAWN_X, TetrisConst::SPAWN_Y, 0, 0};
    } else {
        start = {state.current.x, state.current.y, state.current.rot & 3, 0};
    }

    // ■ Bug fix (起点衝突で move を捨てない):
    //   vision が返す current 位置は、落下ピースの分離漏れ(幽霊ブロック)や
    //   認識ノイズで board と衝突することがある。旧実装は 1 段上げて駄目なら
    //   即 return false → 『skip move』でピースが中央に積み上がっていた。
    //   操作ピースは必ずスポーン地点から動かせるはずなので、起点が衝突したら
    //   数段上げ、最後は正規スポーン状態へフォールバックして経路探索を続ける。
    auto resolveStart = [&](PlanState& s) -> bool {
        if (!board.Collision(piece, s.rot, s.x, s.y)) return true;
        for (int up = 1; up <= 3; ++up) {
            if (!board.Collision(piece, s.rot, s.x, s.y + up)) { s.y += up; return true; }
        }
        return false;
    };

    if (!resolveStart(start)) {
        // 認識起点が解決不能 → 正規スポーン状態から計画し直す
        PlanState spawn{TetrisConst::SPAWN_X, TetrisConst::SPAWN_Y, 0, 0};
        if (!resolveStart(spawn)) {
            return false;  // スポーンすら埋まっている = 実質ゲームオーバー
        }
        start = spawn;
    }

    std::vector<LocalKey> movement;
    bool found = FindInputPath(board, piece, start, move, false, movement)
              || FindInputPath(board, piece, start, move, true, movement);

    // それでも見つからなければ、最後の保険として正規スポーン起点で再探索。
    if (!found && !move.usedHold &&
        !(start.x == TetrisConst::SPAWN_X && start.y == TetrisConst::SPAWN_Y && start.rot == 0)) {
        PlanState spawn{TetrisConst::SPAWN_X, TetrisConst::SPAWN_Y, 0, 0};
        if (resolveStart(spawn)) {
            found = FindInputPath(board, piece, spawn, move, false, movement)
                 || FindInputPath(board, piece, spawn, move, true, movement);
        }
    }
    if (!found) return false;

    if (move.usedHold) {
        outKeys.push_back(LocalKey::Hold);
    }
    outKeys.insert(outKeys.end(), movement.begin(), movement.end());
    return true;
}

// ============================================================================
// 非同期入力送信 (Phase 4.1)
// ============================================================================
// LocalKey シーケンスを bridge::GameKey に変換して InputWorker に Submit する。
// メインループは即座に戻るため、AI 思考と入力送信が並行して実行できる。
static bool SubmitKeySequence(
    bridge::InputWorker& worker,
    HWND targetHwnd,
    const std::vector<LocalKey>& seq,
    bool dryRun,
    int tapMs,
    int gapMs
) {
    if (seq.empty()) return false;

    std::ostringstream ss;
    ss << "[INPUT] ";
    for (size_t i = 0; i < seq.size(); ++i) {
        if (i) ss << " -> ";
        ss << KeyName(seq[i]);
    }

    if (dryRun) {
        std::cout << ss.str() << " (dry-run)" << std::endl;
        return true;
    }

    // Phase 4.4: フォアグラウンド強制
    EnsureForeground(targetHwnd);

    // LocalKey → bridge::GameKey に変換
    std::vector<bridge::GameKey> bridgeKeys;
    bridgeKeys.reserve(seq.size());
    for (const auto& k : seq) {
        bridgeKeys.push_back(ToBridgeKey(k));
    }

    // InputWorker に非同期投入
    worker.Submit(bridgeKeys, tapMs, gapMs);

    std::cout << ss.str() << " [queued, pending=" << worker.PendingTasks() << "]" << std::endl;
    return true;
}

// ============================================================================
// AI結果パネル描画
// ============================================================================
static cv::Mat DrawAIResult(
    const BeamSearchAI::SearchResult& aiResult,
    const FrameDiff& diff,
    bool aiEnabled,
    bool inputEnabled,
    bool dryInput,
    int gameOverStreak,
    int gameOverConfirmFrames,
    bool gameOverConfirmed
) {
    int panelW = 300;
    int panelH = 380;
    cv::Mat panel(panelH, panelW, CV_8UC3, cv::Scalar(25, 25, 35));

    auto putLine = [&](int row, const std::string& text,
                       cv::Scalar color = cv::Scalar(200, 200, 200),
                       double scale = 0.42) {
        cv::putText(panel, text, cv::Point(8, 18 + row * 18),
            cv::FONT_HERSHEY_SIMPLEX, scale, color, 1);
    };

    int row = 0;
    putLine(row++, "=== AI Search Result ===", cv::Scalar(0, 200, 255), 0.48);
    row++;

    putLine(row++, std::string("AI: ") + (aiEnabled ? "ON" : "OFF"),
        aiEnabled ? cv::Scalar(80, 220, 120) : cv::Scalar(120, 120, 120));
    putLine(row++, std::string("Input: ") + (inputEnabled ? "ON" : "OFF"),
        inputEnabled ? cv::Scalar(0, 255, 255) : cv::Scalar(120, 120, 120));
    putLine(row++, std::string("Mode: ") + (dryInput ? "DRY" : "LIVE"),
        dryInput ? cv::Scalar(180, 180, 180) : cv::Scalar(120, 255, 180));

    row++;

    if (!aiEnabled) {
        putLine(row++, "AI disabled", cv::Scalar(120, 120, 120));
        return panel;
    }

    if (gameOverConfirmed) {
        std::ostringstream gs;
        gs << "STATUS: GAME OVER (" << gameOverStreak << "/" << gameOverConfirmFrames << ")";
        putLine(row++, gs.str(), cv::Scalar(0, 0, 255));
        return panel;
    }
    if (aiResult.gameOver || gameOverStreak > 0) {
        std::ostringstream gs;
        gs << "STATUS: suspect GO (" << gameOverStreak << "/" << gameOverConfirmFrames << ")";
        putLine(row++, gs.str(), cv::Scalar(0, 165, 255));
        // 確定前は以降の通常表示も続ける（スコア等を見せる）
    }

    std::ostringstream ss;
    if (aiResult.score != INT_MIN) {
        const auto& mv = aiResult.bestMove;
        ss << "Piece: " << TetrisUtil::MinoName(mv.type);
        if (mv.usedHold) ss << " (HOLD)";
        putLine(row++, ss.str(), cv::Scalar(0, 255, 100)); ss.str(""); ss.clear();

        ss << "Position: (" << mv.x << ", " << mv.y << ") rot=" << mv.rot;
        putLine(row++, ss.str()); ss.str(""); ss.clear();

        ss << "lastKick: " << mv.lastKick << "  pathCost: " << mv.pathCost;
        putLine(row++, ss.str()); ss.str(""); ss.clear();

        ss << "Score: " << aiResult.score;
        putLine(row++, ss.str(), cv::Scalar(255, 255, 0)); ss.str(""); ss.clear();

        ss << "Nodes: " << aiResult.nodesExplored;
        putLine(row++, ss.str()); ss.str(""); ss.clear();

        ss << "Depth: " << aiResult.depthReached;
        putLine(row++, ss.str()); ss.str(""); ss.clear();

        ss << "Time: " << std::fixed << std::setprecision(1) << aiResult.elapsedMs << " ms";
        putLine(row++, ss.str()); ss.str(""); ss.clear();
    } else {
        putLine(row++, "No valid move found", cv::Scalar(0, 0, 200));
    }

    row++;
    putLine(row++, "--- Frame Diff ---", cv::Scalar(180, 180, 180));

    ss << "Changed: " << (diff.boardChanged ? "Yes" : "No");
    putLine(row++, ss.str()); ss.str(""); ss.clear();

    if (diff.linesCleared > 0) {
        ss << "Lines Cleared: " << diff.linesCleared;
        putLine(row++, ss.str(), cv::Scalar(0, 255, 255)); ss.str(""); ss.clear();
    }

    ss << "+Blocks: " << diff.blocksAdded << "  -Blocks: " << diff.blocksRemoved;
    putLine(row++, ss.str()); ss.str(""); ss.clear();

    if (diff.holdChanged) {
        putLine(row++, "Hold: CHANGED", cv::Scalar(255, 200, 0));
    }

    return panel;
}

// ============================================================================
// 推奨配置のオーバーレイ
// ============================================================================
static void DrawPlacementOverlay(
    cv::Mat& canvas,
    const vision::ScreenConfig& config,
    const Placement& move
) {
    if (move.type == MinoType::None) return;

    auto sr = config.ScaleRect(config.boardROI);
    double cellW = sr.width  / static_cast<double>(config.boardCols);
    double cellH = sr.height / static_cast<double>(config.boardRows);

    int pieceIdx = static_cast<int>(move.type);
    if (pieceIdx < 0 || pieceIdx > 6) return;

    const PieceShape& shape = PIECE_SHAPES[pieceIdx][move.rot & 3];

    for (int i = 0; i < 4; ++i) {
        int col = move.x + shape.cells[i].x;
        int row = move.y + shape.cells[i].y;

        if (col < 0 || col >= 10 || row < 0 || row >= 20) continue;

        int drawRow = config.boardRows - 1 - row;

        int px = sr.x + static_cast<int>(col * cellW) + 1;
        int py = sr.y + static_cast<int>(drawRow * cellH) + 1;
        int pw = static_cast<int>(cellW) - 2;
        int ph = static_cast<int>(cellH) - 2;

        if (px < 0 || py < 0 || px + pw > canvas.cols || py + ph > canvas.rows) continue;

        cv::Mat roi = canvas(cv::Rect(px, py, pw, ph));

        cv::Scalar ghostColor(255, 255, 255);
        cv::Mat overlay(roi.size(), roi.type(), ghostColor);
        cv::addWeighted(overlay, 0.5, roi, 0.5, 0, roi);

        cv::rectangle(canvas, cv::Rect(px, py, pw, ph), cv::Scalar(0, 255, 255), 2);
    }

    std::string label = std::string("AI: ") + TetrisUtil::MinoName(move.type);
    if (move.usedHold) label += " (H)";
    label += " x=" + std::to_string(move.x) + " r=" + std::to_string(move.rot);

    cv::putText(canvas, label,
        cv::Point(sr.x, sr.y - 10),
        cv::FONT_HERSHEY_SIMPLEX, 0.5, cv::Scalar(0, 255, 255), 1);
}

// ============================================================================
// インタラクティブキャリブレーション
// ============================================================================
// ユーザーがキャプチャ画像上でボード左上/右下をクリックして ROI を設定する。
// NEXT/HOLD はボード位置から自動推定。結果はコンフィグファイルに保存。
// ============================================================================
struct CalibClick {
    int phase = 0;   // 0=board TL, 1=board BR, 2=done
    cv::Point pts[2];           // frame (original) 座標で保持
    int mouseX = 0, mouseY = 0; // 表示（スケール後）座標
    double dispScale = 1.0;     // 表示スケール (display = frame * dispScale)
};
static CalibClick g_calib;

static void CalibMouseCB(int event, int x, int y, int, void*) {
    g_calib.mouseX = x;
    g_calib.mouseY = y;
    if (event == cv::EVENT_LBUTTONDOWN && g_calib.phase < 2) {
        // 表示座標 -> オリジナル frame 座標へ逆変換して保存
        double inv = (g_calib.dispScale > 1e-6) ? (1.0 / g_calib.dispScale) : 1.0;
        g_calib.pts[g_calib.phase] = {
            static_cast<int>(x * inv + 0.5),
            static_cast<int>(y * inv + 0.5)
        };
        g_calib.phase++;
    }
}

static bool RunCalibration(
    vision::ScreenCapturer& capturer,
    vision::ScreenConfig& config,
    const std::string& savePath
) {
    auto result = capturer.Capture();
    if (!result.success) {
        std::cerr << "[Calibration] Capture failed" << std::endl;
        return false;
    }

    g_calib.phase = 0;
    g_calib.dispScale = 1.0;

    // モニタ内に収まる表示上限を決める。
    // Windows では SPI_GETWORKAREA（タスクバー除外）から
    // ウィンドウ枠・タイトルバー分を引いた "中身に使える領域" を求める。
    // FHD (1920x1080) で実測: workArea = 1920x1040 → 枠引いて ~1904x980 使える。
    int screenW = 1280, screenH = 720;
#ifdef _WIN32
    RECT workArea = {0, 0, 0, 0};
    if (SystemParametersInfoW(SPI_GETWORKAREA, 0, &workArea, 0)) {
        int waW = workArea.right  - workArea.left;
        int waH = workArea.bottom - workArea.top;
        // ウィンドウ枠(左右 8px×2) + タイトルバー(約 32px) + 下余白
        int frameX = GetSystemMetrics(SM_CXSIZEFRAME) * 2 + 4;
        int titleY = GetSystemMetrics(SM_CYCAPTION)
                   + GetSystemMetrics(SM_CYSIZEFRAME) * 2 + 8;
        screenW = std::max(640, waW - frameX);
        screenH = std::max(480, waH - titleY);
    } else {
        int sw = GetSystemMetrics(SM_CXSCREEN);
        int sh = GetSystemMetrics(SM_CYSCREEN);
        if (sw > 100 && sh > 100) {
            screenW = static_cast<int>(sw * 0.92);
            screenH = static_cast<int>(sh * 0.85);
        }
    }
#endif

    auto computeDispScale = [&](int w, int h) -> double {
        double sx = static_cast<double>(screenW) / std::max(1, w);
        double sy = static_cast<double>(screenH) / std::max(1, h);
        double s = std::min({1.0, sx, sy});
        return (s > 1e-3) ? s : 1.0;
    };

    const char* kWin = "Calibration - Click board corners";
    cv::namedWindow(kWin, cv::WINDOW_NORMAL);
    cv::setMouseCallback(kWin, CalibMouseCB, nullptr);
    {
        g_calib.dispScale = computeDispScale(result.image.cols, result.image.rows);
        int winW = static_cast<int>(result.image.cols * g_calib.dispScale);
        int winH = static_cast<int>(result.image.rows * g_calib.dispScale);
        cv::resizeWindow(kWin, std::max(320, winW), std::max(240, winH));
#ifdef _WIN32
        // 作業領域の左上に寄せる（タイトルバーが画面外に行かないように）
        cv::moveWindow(kWin,
            workArea.left > 0 ? workArea.left + 4 : 0,
            workArea.top  > 0 ? workArea.top  + 4 : 0);
#endif
    }
    bool fullscreen = false;

    std::cout << std::endl;
    std::cout << "=============================================" << std::endl;
    std::cout << "  Calibration Mode" << std::endl;
    std::cout << "  1. Click the TOP-LEFT corner of the board" << std::endl;
    std::cout << "  2. Click the BOTTOM-RIGHT corner" << std::endl;
    std::cout << "  f   : toggle fullscreen" << std::endl;
    std::cout << "  ESC : cancel" << std::endl;
    std::cout << "=============================================" << std::endl;

    while (g_calib.phase < 2) {
        // 毎ループでライブキャプチャ。失敗時は直前の result を再利用。
        auto live = capturer.Capture();
        if (live.success) result = live;

        cv::Mat disp = result.image.clone();

        // 表示スケールを毎回更新（キャプチャサイズが変わる可能性に備えて）
        g_calib.dispScale = computeDispScale(disp.cols, disp.rows);
        double inv = 1.0 / g_calib.dispScale;

        // クロスヘア（表示座標 → frame 座標で描画したいので frame 空間で描いてからスケール）
        int mxF = static_cast<int>(g_calib.mouseX * inv + 0.5);
        int myF = static_cast<int>(g_calib.mouseY * inv + 0.5);
        cv::line(disp, cv::Point(mxF, 0), cv::Point(mxF, disp.rows),
                 cv::Scalar(100, 100, 100), 1);
        cv::line(disp, cv::Point(0, myF), cv::Point(disp.cols, myF),
                 cv::Scalar(100, 100, 100), 1);

        const char* msgs[] = {
            "Click TOP-LEFT corner of the board",
            "Click BOTTOM-RIGHT corner of the board",
        };
        cv::putText(disp, msgs[g_calib.phase], cv::Point(20, 30),
            cv::FONT_HERSHEY_SIMPLEX, 0.8, cv::Scalar(0, 255, 255), 2);

        // 座標表示（frame 座標を見せる）
        std::string coord = "frame(" + std::to_string(mxF) + ", " + std::to_string(myF) + ")";
        cv::putText(disp, coord, cv::Point(mxF + 15, myF - 10),
            cv::FONT_HERSHEY_SIMPLEX, 0.5, cv::Scalar(255, 255, 255), 1);

        // 既にクリックした点を描画（frame 座標で保持済み）
        if (g_calib.phase >= 1) {
            cv::circle(disp, g_calib.pts[0], 8, cv::Scalar(0, 255, 0), -1);
            cv::rectangle(disp, g_calib.pts[0], cv::Point(mxF, myF),
                          cv::Scalar(0, 255, 0), 2);
        }

        // モニタに収まるように等比スケール
        cv::Mat show;
        if (g_calib.dispScale < 0.999) {
            cv::resize(disp, show, cv::Size(), g_calib.dispScale, g_calib.dispScale);
        } else {
            show = disp;
        }
        cv::imshow(kWin, show);

        int key = cv::waitKey(16);
        if (key == 27) { // ESC
            cv::destroyWindow(kWin);
            std::cout << "[Calibration] Cancelled." << std::endl;
            return false;
        }
        if (key == 'f' || key == 'F') {
            fullscreen = !fullscreen;
            cv::setWindowProperty(kWin, cv::WND_PROP_FULLSCREEN,
                fullscreen ? cv::WINDOW_FULLSCREEN : cv::WINDOW_NORMAL);
        }
    }

    cv::destroyWindow(kWin);

    // ---- ボード ROI 計算 ----
    // TETR.IO の盤面は必ず 10×20 セル・セルは正方形。ユーザーが微妙にズレてクリック
    // しても高さを 21 行分取り込まないよう、幅から正方セル単位で高さを強制補正する。
    // 前フレームで「上 1 行が常に埋まっている」と誤認して "No valid move found" が出て
    // いた原因はここ。bh を cellSize*20 に丸めることで上部の縁/影の誤取込を防ぐ。
    int bx = g_calib.pts[0].x;
    int by = g_calib.pts[0].y;
    int bw = g_calib.pts[1].x - bx;
    int rawBh = g_calib.pts[1].y - by;

    if (bw <= 20 || rawBh <= 20) {
        std::cerr << "[Calibration] Invalid rectangle. Try again." << std::endl;
        return false;
    }

    double cellSizeF = static_cast<double>(bw) / 10.0;
    int bh = static_cast<int>(cellSizeF * 20.0 + 0.5);
    // ユーザーが縦を少し大きく取っていた場合は下方向に余った分を切り捨てる
    // (下端がモニタ外に出ないよう一応クランプ)
    if (by + bh > result.height) bh = result.height - by;

    // 基準座標系に変換
    int frameW = result.width;
    int frameH = result.height;
    double sx = static_cast<double>(config.baseWidth) / frameW;
    double sy = static_cast<double>(config.baseHeight) / frameH;

    config.boardROI = {
        static_cast<int>(bx * sx), static_cast<int>(by * sy),
        static_cast<int>(bw * sx), static_cast<int>(bh * sy)
    };

    // ---- NEXT/HOLD をボードから相対推定 ----
    int cellSize = static_cast<int>(cellSizeF + 0.5);

    // NEXT: 盤面右側。従来 gap=1.5cs で右にズレていた → 0.3cs まで詰める。
    // 幅は 4 セル (TETR.IO 実装で各ミノプレビューは 4cs 幅の枠内に収まる)
    int nextGap  = static_cast<int>(cellSizeF * 0.3);
    int sideW    = static_cast<int>(cellSizeF * 4.2);
    int nextX    = bx + bw + nextGap;
    int nextH    = static_cast<int>(cellSizeF * 16.0);  // 5 スロット × ~3cs + 余白
    if (nextX + sideW > frameW) sideW = std::max(50, frameW - nextX);
    config.nextAreaROI = {
        static_cast<int>(nextX * sx), static_cast<int>(by * sy),
        static_cast<int>(sideW * sx), static_cast<int>(nextH * sy)
    };

    // HOLD: 盤面左側。プレビューのミノ本体はラベル "HOLD" の下に来るため、
    // 上に 1 セル分オフセットして「ラベルではなくミノ」をキャプチャする。
    // 幅 ~4cs・高さ ~2cs のプレビュー領域を狙う。
    int holdW = static_cast<int>(cellSizeF * 4.0);
    int holdH = static_cast<int>(cellSizeF * 2.0);
    int holdX = std::max(0, bx - holdW - static_cast<int>(cellSizeF * 0.3));
    int holdY = by + static_cast<int>(cellSizeF * 1.0);
    config.holdROI = {
        static_cast<int>(holdX * sx), static_cast<int>(holdY * sy),
        static_cast<int>(holdW * sx), static_cast<int>(holdH * sy)
    };

    // NEXT スロット自動配置
    config.AutoLayoutNextSlots(
        config.nextAreaROI.width - 20,
        config.nextAreaROI.height / 5 - 10,
        8, 8
    );

    // ---- 保存 ----
    if (!savePath.empty()) {
        config.SaveToFile(savePath);
        std::cout << "[Calibration] Config saved: " << savePath << std::endl;
    }

    std::cout << "[Calibration] Board ROI: "
              << config.boardROI.x << "," << config.boardROI.y << " "
              << config.boardROI.width << "x" << config.boardROI.height
              << " (base " << config.baseWidth << "x" << config.baseHeight << ")"
              << std::endl;

    return true;
}

// ============================================================================
// メイン
// ============================================================================
int main(int argc, char* argv[]) {
#ifdef _WIN32
    // DPI awareness を有効化。
    // これがないと Windows は DPI 非対応プロセスの座標を仮想化するため、
    // 125% / 150% スケーリングの FHD モニタでは GetClientRect が論理ピクセル
    // (1536x864 / 1280x720) を返し、BitBlt/PrintWindow もその範囲しかキャプチャ
    // せず TETR.IO の右側が切れる。main の冒頭 (他の Win32 API より前) で設定。
    {
        bool dpiSet = false;
        if (HMODULE user32 = LoadLibraryW(L"user32.dll")) {
            using SetDpiCtxFn = BOOL (WINAPI*)(void*);
            auto setDpiCtx = reinterpret_cast<SetDpiCtxFn>(
                GetProcAddress(user32, "SetProcessDpiAwarenessContext"));
            if (setDpiCtx) {
                // -4 = DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 (Win10 1703+)
                dpiSet = setDpiCtx(reinterpret_cast<void*>(-4)) != FALSE;
                if (!dpiSet) {
                    // -3 = DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE (V1)
                    dpiSet = setDpiCtx(reinterpret_cast<void*>(-3)) != FALSE;
                }
            }
        }
        if (!dpiSet) {
            if (HMODULE shcore = LoadLibraryW(L"Shcore.dll")) {
                using SetDpiAwFn = HRESULT (WINAPI*)(int);
                auto setDpiAw = reinterpret_cast<SetDpiAwFn>(
                    GetProcAddress(shcore, "SetProcessDpiAwareness"));
                if (setDpiAw) {
                    // 2 = PROCESS_PER_MONITOR_DPI_AWARE (Win8.1+)
                    dpiSet = SUCCEEDED(setDpiAw(2));
                }
            }
        }
        if (!dpiSet) {
            SetProcessDPIAware();  // Vista+ 最終フォールバック
        }
    }
#endif

    std::cout << "==============================================" << std::endl;
    std::cout << "  Tetris AI — Integrated Pipeline" << std::endl;
    std::cout << "  Capture -> Analyze -> AI Think -> Input" << std::endl;
    std::cout << "==============================================" << std::endl;
    std::cout << std::endl;

    IntegratedArgs args = ParseArgs(argc, argv);

    HandlingConfig aiHandling;
    aiHandling.frameRate = args.frameRate;
    aiHandling.dasFrames = args.dasFrames;
    aiHandling.arrFrames = args.arrFrames;
    aiHandling.dcdFrames = args.dcdFrames;
    aiHandling.sdfFactor = args.sdfFactor;
    BeamSearchAI::SetHandling(aiHandling);

    RuntimeHandling runtimeHandling = BuildRuntimeHandling(args);

    // Phase 4.1: 非同期入力ワーカー
    bridge::InputWorker inputWorker;
    if (args.enableInput && !args.dryRunInput) {
        inputWorker.Start();
    }

    vision::ScreenConfig visionConfig;
    visionConfig.windowTitle = args.windowTitle;
    visionConfig.captureIntervalMs = args.intervalMs;
    visionConfig.debugDraw = args.debugDraw;

    vision::ScreenCapturer capturer;

    std::cout << "[Main] Searching for window: ";
    std::wcout << visionConfig.windowTitle << std::endl;

    if (!capturer.Init(visionConfig)) {
        std::cerr << std::endl;
        std::cerr << "ERROR: Target window not found!" << std::endl;
        std::cerr << "Make sure TETR.IO (or target game) is running." << std::endl;
        std::cerr << "  --title \"Window Name\" to specify a different window." << std::endl;
        std::cerr << std::endl;
        std::cerr << "Press Enter to exit..." << std::endl;
        std::cin.get();
        return 1;
    }

    std::cout << "[Main] Window: " << capturer.GetWidth() << "x" << capturer.GetHeight();
#ifdef _WIN32
    if (HDC hdc = GetDC(nullptr)) {
        int dpiX = GetDeviceCaps(hdc, LOGPIXELSX);
        ReleaseDC(nullptr, hdc);
        std::cout << " (DPI=" << dpiX << ", " << (dpiX * 100 / 96) << "%)";
    }
#endif
    std::cout << std::endl;

    // ================================================================
    // コンフィグ読み込み / 自動検出 / キャリブレーション
    // ================================================================
    bool configLoaded = visionConfig.LoadFromFile(args.configPath);
    if (configLoaded) {
        std::cout << "[Main] Config loaded from: " << args.configPath << std::endl;
    }

    // --calibrate フラグ、またはコンフィグが無い場合
    if (args.calibrate || !configLoaded) {
        if (!configLoaded) {
            // まず自動検出を試みる
            std::cout << "[Main] No config file. Attempting auto-detection..." << std::endl;
            const cv::Mat& firstFrame = capturer.CaptureRef();
            if (!firstFrame.empty() &&
                vision::BoardAnalyzer::AutoDetectROI(firstFrame, visionConfig)) {
                std::cout << "[Main] Auto-detection succeeded!" << std::endl;
                visionConfig.SaveToFile(args.configPath);
                std::cout << "[Main] Config saved: " << args.configPath << std::endl;
            } else {
                std::cout << "[Main] Auto-detection failed. Entering calibration mode..." << std::endl;
                args.calibrate = true;
            }
        }

        if (args.calibrate) {
            if (!RunCalibration(capturer, visionConfig, args.configPath)) {
                std::cerr << "[Main] Calibration cancelled. Using default ROI values." << std::endl;
            }
        }
    }

    // スケーリング適用
    visionConfig.AutoScale(capturer.GetWidth(), capturer.GetHeight());
    std::cout << "[Main] Scale: " << visionConfig.scaleX << "x" << visionConfig.scaleY << std::endl;

    vision::BoardAnalyzer analyzer;
    analyzer.Init(visionConfig);
    analyzer.LoadTemplates(visionConfig);

    BridgeConfig bridgeConfig;
    bridgeConfig.aiThinkTimeLimitMs = args.aiTimeMs;
    bridgeConfig.aiBeamWidth = args.beamWidth;
    bridgeConfig.aiMaxDepth = args.maxDepth;

    VisionBridge bridge;
    bridge.Init(bridgeConfig);

    std::cout << "[Main] AI Config: beam=" << args.beamWidth
              << " depth=" << args.maxDepth
              << " time=" << args.aiTimeMs << "ms"
              << " enabled=" << (args.enableAI ? "true" : "false")
              << std::endl;

    std::cout << "[Main] Input Config: enabled=" << (args.enableInput ? "true" : "false")
              << " dryRun=" << (args.dryRunInput ? "true" : "false")
              << " tap=" << args.inputTapMs << "ms"
              << " gap=" << args.inputGapMs << "ms"
              << std::endl;

    std::cout << "[Main] Handling: DAS=" << args.dasFrames << "F"
              << " ARR=" << args.arrFrames << "F"
              << " DCD=" << args.dcdFrames << "F"
              << " SDF=" << args.sdfFactor << "x"
              << " (approx: das=" << runtimeHandling.dasMs << "ms"
              << " arr=" << runtimeHandling.arrMs << "ms"
              << " dcd=" << runtimeHandling.dcdMs << "ms"
              << " sdfStep=" << runtimeHandling.softDropStepMs << "ms)"
              << std::endl;

    std::cout << std::endl;
    std::cout << "Controls:" << std::endl;
    std::cout << "  q/ESC : Quit" << std::endl;
    std::cout << "  a     : Toggle AI on/off" << std::endl;
    std::cout << "  k     : Toggle input on/off" << std::endl;
    std::cout << "  m     : Toggle dry-input on/off" << std::endl;
    std::cout << "  g     : Toggle grid overlay" << std::endl;
    std::cout << "  r     : Toggle ROI overlay" << std::endl;
    std::cout << "  d     : Toggle debug draw" << std::endl;
    std::cout << "  p     : Save screenshot" << std::endl;
    std::cout << "  c     : Re-calibrate ROI" << std::endl;
    std::cout << "  Space : Pause/Resume" << std::endl;
    std::cout << std::endl;

    cv::namedWindow("Tetris AI - Main", cv::WINDOW_AUTOSIZE);
    cv::namedWindow("Tetris AI - Board", cv::WINDOW_AUTOSIZE);
    cv::namedWindow("Tetris AI - Info", cv::WINDOW_AUTOSIZE);

    bool paused = false;
    bool aiEnabled = args.enableAI;
    bool inputEnabled = args.enableInput;
    bool dryInput = args.dryRunInput;

    int frameCount = 0;
    double fps = 0.0;
    auto fpsTimer = std::chrono::high_resolution_clock::now();
    int screenshotCount = 0;

    BeamSearchAI::SearchResult lastAIResult;
    lastAIResult.score = INT_MIN;

    bool needAIUpdate = true;
    int nextReadWarnCooldown = 0;

    // AI の gameOver は 1 フレーム誤認識（ROI ズレ / OUT OF FOCUS 等）でも立つため、
    // 連続 N 回観測されるまで確定扱いしないヒステリシス。
    // frameRate 基準で約 0.3〜0.4 秒分（最低 6 フレーム）。
    const int kGameOverConfirmFrames = std::max(6, static_cast<int>(args.frameRate / 3.0));
    int gameOverStreak = 0;
    bool gameOverConfirmed = false;

    while (true) {
        auto loopStart = std::chrono::high_resolution_clock::now();

        int key = cv::waitKey(1);
        if (key == 'q' || key == 27) break;

        if (key == 'a') {
            aiEnabled = !aiEnabled;
            needAIUpdate = true;
            std::cout << "[Main] AI: " << (aiEnabled ? "ON" : "OFF") << std::endl;
        }
        if (key == 'k') {
            inputEnabled = !inputEnabled;
            if (!inputEnabled) {
                inputWorker.ClearQueue();
                inputWorker.Stop();
            } else if (!dryInput) {
                inputWorker.Start();
            }
            std::cout << "[Main] Input: " << (inputEnabled ? "ON" : "OFF") << std::endl;
        }
        if (key == 'm') {
            dryInput = !dryInput;
            if (dryInput) {
                inputWorker.ClearQueue();
                inputWorker.Stop();
            } else if (inputEnabled) {
                inputWorker.Start();
            }
            std::cout << "[Main] Input Mode: " << (dryInput ? "DRY" : "LIVE") << std::endl;
        }
        if (key == 'g') visionConfig.debugShowGrid = !visionConfig.debugShowGrid;
        if (key == 'r') visionConfig.debugShowROI  = !visionConfig.debugShowROI;
        if (key == 'd') visionConfig.debugDraw     = !visionConfig.debugDraw;
        if (key == ' ') paused = !paused;

        if (key == 'c') {
            // Re-calibration
            if (RunCalibration(capturer, visionConfig, args.configPath)) {
                visionConfig.AutoScale(capturer.GetWidth(), capturer.GetHeight());
                analyzer.Init(visionConfig);
                analyzer.LoadTemplates(visionConfig);
                needAIUpdate = true;
                // 再キャリブ直後は直前の gameOver 履歴が無効なのでクリア
                gameOverStreak = 0;
                gameOverConfirmed = false;
                std::cout << "[Main] ROI re-calibrated and analyzer re-initialized." << std::endl;
            }
        }

        if (key == 'p') {
            auto result = capturer.Capture();
            if (result.success) {
                std::string path = "integrated_screenshot_" + std::to_string(screenshotCount++) + ".png";
                cv::imwrite(path, result.image);
                std::cout << "[Main] Screenshot: " << path << std::endl;
            }
        }

        if (paused) continue;

        if (!capturer.IsValid()) {
            std::cout << "[Main] Window lost. Searching..." << std::endl;
            if (!capturer.RefreshWindow()) {
                cv::Mat lostScreen(200, 500, CV_8UC3, cv::Scalar(30, 30, 30));
                cv::putText(lostScreen, "Target window not found...",
                    cv::Point(20, 100), cv::FONT_HERSHEY_SIMPLEX, 0.7,
                    cv::Scalar(0, 0, 255), 2);
                cv::imshow("Tetris AI - Main", lostScreen);
                cv::waitKey(1000);
                continue;
            }
            visionConfig.AutoScale(capturer.GetWidth(), capturer.GetHeight());
            analyzer.Init(visionConfig);
        }

        // STEP 1: キャプチャ
        const cv::Mat& frame = capturer.CaptureRef();
        if (frame.empty()) continue;
        double captureMs = capturer.GetLastCaptureTimeMs();

        // STEP 2: 解析
        vision::BoardState boardState = analyzer.Analyze(frame);

        // STEP 3: 変換 + 差分
        GameState gameState = bridge.Convert(boardState);
        FrameDiff diff = bridge.GetLastDiff();

        // falling piece の揺れで毎フレーム再探索しない
        if (bridge.GetFrameCount() <= 1 || diff.pieceChanged || diff.holdChanged || diff.linesCleared > 0) {
            needAIUpdate = true;
        }

        // Nextが読めない状態が続く場合は警告
        if (boardState.nextCount <= 0) {
            if (--nextReadWarnCooldown <= 0) {
                std::cout << "[Vision] WARNING: NEXT not detected. Check ROI/templates/calibration." << std::endl;
                nextReadWarnCooldown = 120;
            }
        } else {
            nextReadWarnCooldown = 30;
        }

        // STEP 4: AI
        double aiMs = 0.0;
        bool aiUpdatedThisFrame = false;

        if (aiEnabled && needAIUpdate && boardState.valid) {
            bool hasValidPiece = (gameState.current.type != MinoType::None);

            if (hasValidPiece) {
                auto aiStart = std::chrono::high_resolution_clock::now();

                lastAIResult = BeamSearchAI::Search(
                    gameState,
                    args.beamWidth,
                    args.maxDepth,
                    args.aiTimeMs
                );

                auto aiEnd = std::chrono::high_resolution_clock::now();
                aiMs = std::chrono::duration<double, std::milli>(aiEnd - aiStart).count();

                needAIUpdate = false;
                aiUpdatedThisFrame = true;

                // ゲームオーバーのヒステリシス更新
                if (lastAIResult.gameOver) {
                    if (gameOverStreak < kGameOverConfirmFrames) ++gameOverStreak;
                    if (gameOverStreak >= kGameOverConfirmFrames) gameOverConfirmed = true;
                } else {
                    // 合法手が1回でも見えたらストリーク即リセット
                    gameOverStreak = 0;
                    gameOverConfirmed = false;
                }
            }
        }

        // STEP 4.5: 入力送信 (非同期 — InputWorker 経由)
        // 1 フレーム限りの gameOver (bestMove 未初期化) は送らず、確定 gameOver でも送らない。
        // 確定前 (gameOverStreak < N) に 1 フレームでも合法手が返ればゲートは自動で再び開く。
        if (aiUpdatedThisFrame && aiEnabled && inputEnabled
            && !lastAIResult.gameOver && !gameOverConfirmed
            && lastAIResult.score != INT_MIN) {
            // InputWorker が前の操作を消化しきっていない場合はキューをクリアして最新手に切替
            if (inputWorker.PendingTasks() > 1) {
                inputWorker.ClearQueue();
            }

            // InputWorker がまだ起動していなければ起動 (ホットキー切替対応)
            if (!dryInput && !inputWorker.IsRunning()) {
                inputWorker.Start();
            }

            std::vector<LocalKey> keys;
            bool exactPlan = PlanKeySequence(gameState, lastAIResult.bestMove, keys);
            bool sent = false;
            if (exactPlan) {
                sent = SubmitKeySequence(inputWorker, capturer.GetHWND(), keys, dryInput, args.inputTapMs, args.inputGapMs);
            } else {
                const Placement& mv = lastAIResult.bestMove;
                std::cout << "[Input] no exact path; skip move "
                          << TetrisUtil::MinoName(mv.type)
                          << " x=" << mv.x << " y=" << mv.y
                          << " rot=" << mv.rot
                          << " kick=" << mv.lastKick
                          << (mv.usedHold ? " HOLD" : "")
                          << std::endl;
            }

            std::cout << "[Input] plan=" << (exactPlan ? "exact" : "missing")
                      << " sent=" << (sent ? "yes" : "no")
                      << std::endl;
        }

        // STEP 5: 可視化
        ++frameCount;
        auto now = std::chrono::high_resolution_clock::now();
        double elapsed = std::chrono::duration<double>(now - fpsTimer).count();
        if (elapsed >= 1.0) {
            fps = frameCount / elapsed;
            frameCount = 0;
            fpsTimer = now;
        }

        if (visionConfig.debugDraw) {
            cv::Mat overlay = vision::DebugVisualizer::DrawOverlay(frame, visionConfig, boardState);

            if (aiEnabled && lastAIResult.score != INT_MIN) {
                DrawPlacementOverlay(overlay, visionConfig, lastAIResult.bestMove);
            }

            int maxW = 960;
            if (overlay.cols > maxW) {
                double s = static_cast<double>(maxW) / overlay.cols;
                cv::resize(overlay, overlay, cv::Size(), s, s);
            }
            cv::imshow("Tetris AI - Main", overlay);

            cv::Mat minimap = vision::DebugVisualizer::DrawBoardMinimap(boardState);
            cv::imshow("Tetris AI - Board", minimap);

            cv::Mat infoPanel = vision::DebugVisualizer::DrawInfoPanel(
                boardState, captureMs, boardState.analyzeTimeMs + aiMs, fps);
            cv::Mat aiPanel = DrawAIResult(
                lastAIResult, diff, aiEnabled, inputEnabled, dryInput,
                gameOverStreak, kGameOverConfirmFrames, gameOverConfirmed);

            int maxH = std::max(infoPanel.rows, aiPanel.rows);
            cv::Mat infoPadded, aiPadded;
            cv::copyMakeBorder(infoPanel, infoPadded, 0, maxH - infoPanel.rows, 0, 0,
                cv::BORDER_CONSTANT, cv::Scalar(30, 30, 30));
            cv::copyMakeBorder(aiPanel, aiPadded, 0, maxH - aiPanel.rows, 0, 0,
                cv::BORDER_CONSTANT, cv::Scalar(25, 25, 35));

            cv::Mat combinedPanel;
            cv::hconcat(infoPadded, aiPadded, combinedPanel);
            cv::imshow("Tetris AI - Info", combinedPanel);
        }

        if (aiUpdatedThisFrame && aiEnabled && args.aiLog && lastAIResult.score != INT_MIN) {
            auto profileName = [](WeightProfileID id) -> const char* {
                switch (id) {
                    case WeightProfileID::Stable:     return "stable";
                    case WeightProfileID::Aggressive: return "aggressive";
                    case WeightProfileID::Survival:   return "survival";
                    case WeightProfileID::Opener:     return "opener";
                }
                return "?";
            };
            const auto& mv = lastAIResult.bestMove;
            std::cout << "[AI] Best: " << TetrisUtil::MinoName(mv.type)
                      << " x=" << mv.x << " y=" << mv.y << " rot=" << mv.rot
                      << (mv.usedHold ? " (HOLD)" : "")
                      << " score=" << lastAIResult.score
                      << " depth=" << lastAIResult.depthReached
                      << " nodes=" << lastAIResult.nodesExplored
                      << " profile=" << profileName(lastAIResult.profile)
                      << " time=" << std::fixed << std::setprecision(1)
                      << lastAIResult.elapsedMs << "ms"
                      << std::endl;
        }

        auto loopEnd = std::chrono::high_resolution_clock::now();
        double loopMs = std::chrono::duration<double, std::milli>(loopEnd - loopStart).count();
        int sleepMs = args.intervalMs - static_cast<int>(loopMs);
        if (sleepMs > 0) {
            cv::waitKey(sleepMs);
        }
    }

    // InputWorker の停止 (デストラクタでも呼ばれるが明示的に)
    inputWorker.Stop();

    cv::destroyAllWindows();
    std::cout << "[Main] Finished." << std::endl;
    return 0;
}

#else // !_WIN32

#include <iostream>
int main() {
    std::cerr << "This program requires Windows (GDI BitBlt capture/input)." << std::endl;
    return 1;
}

#endif
