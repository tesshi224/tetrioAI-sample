// ============================================================================
// VisionBridge.cpp — Vision ↔ AI 変換ブリッジ 実装
// ============================================================================
#include "VisionBridge.h"

// Vision 側
#include "../vision/ScreenConfig.h"
#include "../vision/BoardAnalyzer.h"

// AI 側
#include "../src/TetrisAI.h"

#include <iostream>
#include <algorithm>
#include <cstring>

namespace {

bool IsConcreteMinoValue(int value) {
    return value >= 0 && value <= 6;
}

MinoType ToConcreteMinoType(int value) {
    return IsConcreteMinoValue(value)
        ? static_cast<MinoType>(value)
        : MinoType::None;
}

void ClearNextQueue(GameState& state) {
    for (int i = 0; i < TetrisConst::NEXT_QUEUE_SIZE; ++i) {
        state.next[i] = MinoType::None;
    }
    state.nextIndex = 0;
}

void FillNextQueue(GameState& state, MinoType current, const MinoType nextMinos[], int nextCount) {
    ClearNextQueue(state);
    if (current == MinoType::None) return;

    state.next[0] = current;
    int write = 1;
    for (int i = 0; i < nextCount && write < TetrisConst::NEXT_QUEUE_SIZE; ++i) {
        state.next[write++] = nextMinos[i];
    }
}

bool AssignSpawnCurrent(GameState& state, MinoType type) {
    if (type == MinoType::None) {
        state.current.type = MinoType::None;
        return false;
    }

    state.current.type     = type;
    state.current.x        = TetrisConst::SPAWN_X;
    state.current.y        = TetrisConst::SPAWN_Y;
    state.current.rot      = 0;
    state.current.lastKick = 0;

    if (state.board.Collision(type, 0, state.current.x, state.current.y)) {
        if (!state.board.Collision(type, 0, state.current.x, state.current.y + 1)) {
            ++state.current.y;
        } else {
            state.current.type = MinoType::None;
            return false;
        }
    }
    return true;
}

} // namespace

// ============================================================================
// コンストラクタ / デストラクタ
// ============================================================================
VisionBridge::VisionBridge() {
    m_prevNext.fill(-1);
}
VisionBridge::~VisionBridge() = default;

// ============================================================================
// 初期化 / リセット
// ============================================================================
void VisionBridge::Init(const BridgeConfig& config) {
    m_config = config;
    Reset();
}

void VisionBridge::Reset() {
    m_prevGrid.clear();
    m_prevNext.fill(-1);
    m_prevHold = -1;
    m_hasPrevFrame = false;
    m_combo = 0;
    m_btb = 0;
    m_gameOver = false;
    m_frameCount = 0;
    m_stableCount = 0;
    m_unstableFrames = 0;
    m_stableGrid.clear();
    m_hasLastValidState = false;
    m_lastValidState = GameState{};
    m_lastDiff = FrameDiff{};
    m_confirmedNext0 = -1;
    m_candidateNext0 = -1;
    m_candidateRunLen = 0;
}

// ============================================================================
// ミノID 変換: vision::MinoID → MinoType
// ============================================================================
MinoType VisionBridge::ToMinoType(vision::MinoID id) {
    // vision::MinoID: I=0, J=1, L=2, O=3, T=4, S=5, Z=6, None=7, Unknown=8, Garbage=9
    // MinoType:       I=0, J=1, L=2, O=3, T=4, S=5, Z=6, None=7
    int val = static_cast<int>(id);
    if (val >= 0 && val <= 6) {
        return static_cast<MinoType>(val);
    }
    return MinoType::None;
}

// ============================================================================
// ミノID 変換: MinoType → vision::MinoID
// ============================================================================
vision::MinoID VisionBridge::ToMinoID(MinoType type) {
    int val = static_cast<int>(type);
    if (val >= 0 && val <= 6) {
        return static_cast<vision::MinoID>(val);
    }
    return vision::MinoID::None;
}

// ============================================================================
// 盤面変換: grid (2D int vector) → Board (ビットボード)
// ============================================================================
// 列レイアウトの注意:
//   AI 側 src/TetrisAI.cpp の BitForCol(x) = 1 << (Board::WIDTH - 1 - x)
//   つまり col=0 → bit 9, col=9 → bit 0。
//   以前この関数は `1 << c` を使っており横方向がミラーされていた（＝盤面
//   全体が左右反転して AI に渡っていた）。Phase 2.5 でこれを是正する。
// ============================================================================
Board VisionBridge::ConvertBoard(const std::vector<std::vector<int>>& grid) {
    Board board;
    board.Init();

    int rows = static_cast<int>(grid.size());
    int cols = (rows > 0) ? static_cast<int>(grid[0].size()) : 0;

    for (int r = 0; r < rows && r < Board::HEIGHT; ++r) {
        int bits = 0;
        for (int c = 0; c < cols && c < Board::WIDTH; ++c) {
            if (grid[r][c] != 0) {
                // BitForCol(c) = 1 << (WIDTH - 1 - c)
                bits |= (1 << (Board::WIDTH - 1 - c));
            }
        }
        board.line[r] = bits;
    }

    board.UpdateStackHeight();
    return board;
}

// ============================================================================
// 盤面変換: BoardBits (ビットボード) → Board
// ============================================================================
// BoardBits は BoardAnalyzer が AI と同一レイアウトで生成しているので、
// 単純な行コピー + UpdateStackHeight だけで済む高速パス。
Board VisionBridge::ConvertBoardBits(const vision::BoardBits& bits) {
    Board board;
    board.Init();

    const int rows = std::min<int>(vision::BoardBits::HEIGHT, Board::HEIGHT);
    for (int r = 0; r < rows; ++r) {
        board.line[r] = static_cast<int>(bits.line[r]);
    }
    board.UpdateStackHeight();
    return board;
}

// ============================================================================
// NEXT変換: vision::MinoID[5] → MinoType[]
// ============================================================================
void VisionBridge::ConvertNext(
    const std::array<vision::MinoID, 5>& visionNext,
    int nextCount,
    MinoType outNext[],
    int& outCount
) {
    outCount = 0;
    for (int i = 0; i < nextCount && i < 5; ++i) {
        MinoType mt = ToMinoType(visionNext[i]);
        if (mt != MinoType::None) {
            outNext[outCount++] = mt;
        }
    }
}

// ============================================================================
// メイン変換: BoardState → GameState
// ============================================================================
GameState VisionBridge::Convert(const vision::BoardState& boardState) {
    // ---- 安定性ゲート (Phase 1.7) ----
    // ライン消去や落下中のアニメーションで盤面が揺れている間は、
    // AI に一貫しない状態を渡さないよう、前回の有効スナップショットを返す。
    // stableFramesRequired フレーム連続で食い違えば新しい盤面として採用する。
    if (m_hasLastValidState && !boardState.grid.empty() && !m_stableGrid.empty()) {
        if (!IsBoardStable(boardState.grid)) {
            ++m_unstableFrames;
            if (m_unstableFrames < m_config.stableFramesRequired) {
                // 遷移中: 古い解釈を返す（次フレームの比較用に m_stableGrid は更新しない）
                return m_lastValidState;
            }
            // 閾値を越えた → 新しい盤面を受け入れる
            m_unstableFrames = 0;
        } else {
            m_unstableFrames = 0;
        }
    }

    GameState state;

    // ---- 盤面変換 ----
    // Phase 2.5: BoardAnalyzer が落下ミノ除去済みの BoardBits を生成している
    //            のでそれをそのまま流し込む。boardBits が空でも stackHeight=0
    //            のゼロ盤面として成立するので OK。
    state.board = ConvertBoardBits(boardState.boardBits);

    // ---- NEXT変換 ----
    // TETR.IO の画面上 NEXT は「現在ミノの次」から始まる。
    // AI 側 GameState は next[nextIndex] == current.type を前提にするので、
    // next[0] に current、next[1..] に画面 NEXT を詰める。
    MinoType nextMinos[5];
    int nextCount = 0;
    ConvertNext(boardState.next, boardState.nextCount, nextMinos, nextCount);

    ClearNextQueue(state);

    // BoardAnalyzer が落下中ピースを検出できていればそれを採用する。
    // 失敗時は画面 NEXT[0] を現在ミノ扱いしない。直前フレームの NEXT[0] が
    // 今の current になったと推定できる場合だけ、スポーン位置として補完する。
    const bool hasDetectedPiece =
        boardState.currentPiece.valid &&
        boardState.currentPiece.type != vision::MinoID::None &&
        boardState.currentPiece.type != vision::MinoID::Unknown;

    if (hasDetectedPiece) {
        state.current.type     = ToMinoType(boardState.currentPiece.type);
        state.current.x        = boardState.currentPiece.x;
        state.current.y        = boardState.currentPiece.y;
        state.current.rot      = boardState.currentPiece.rot & 3;
        state.current.lastKick = 0;
        FillNextQueue(state, state.current.type, nextMinos, nextCount);
    } else {
        MinoType inferredCurrent = MinoType::None;
        if (m_hasPrevFrame && nextCount > 0 && IsConcreteMinoValue(m_prevNext[0])) {
            int visibleNext0 = static_cast<int>(boardState.next[0]);
            if (visibleNext0 != m_prevNext[0]) {
                inferredCurrent = ToConcreteMinoType(m_prevNext[0]);
            }
        }

        if (AssignSpawnCurrent(state, inferredCurrent)) {
            FillNextQueue(state, state.current.type, nextMinos, nextCount);
        } else {
            state.current.type = MinoType::None;
            ClearNextQueue(state);
        }
    }

    // ---- HOLD変換 ----
    state.hold = ToMinoType(boardState.hold);
    state.holdUsed = false;

    // ---- ゲーム状態トラッキング（combo/btb）----
    FrameDiff diff = DetectDiff(boardState);
    UpdateTracking(diff);
    m_lastDiff = diff;

    state.combo = m_combo;
    state.btb   = m_btb;

    // ---- 前フレーム情報を更新 ----
    m_prevGrid = boardState.grid;
    for (int i = 0; i < 5; ++i) {
        m_prevNext[i] = static_cast<int>(boardState.next[i]);
    }
    m_prevHold = static_cast<int>(boardState.hold);
    m_hasPrevFrame = true;
    ++m_frameCount;

    // Phase 1.7: 新しい安定盤面として記録する。次フレーム以降の比較基準になる。
    m_stableGrid = boardState.grid;
    m_lastValidState = state;
    m_hasLastValidState = true;

    return state;
}

// ============================================================================
// 差分検出
// ============================================================================
FrameDiff VisionBridge::DetectDiff(const vision::BoardState& current) {
    FrameDiff diff;

    if (!m_hasPrevFrame || m_prevGrid.empty() || current.grid.empty()) {
        diff.boardChanged = true;  // 初回は「変化あり」とする
        return diff;
    }

    int rows = std::min(static_cast<int>(m_prevGrid.size()),
                        static_cast<int>(current.grid.size()));
    int cols = (rows > 0) ? std::min(static_cast<int>(m_prevGrid[0].size()),
                                      static_cast<int>(current.grid[0].size())) : 0;

    // ブロック数の変化をカウント
    int prevBlocks = 0, currBlocks = 0;
    int changedCells = 0;

    for (int r = 0; r < rows; ++r) {
        for (int c = 0; c < cols; ++c) {
            int pv = m_prevGrid[r][c];
            int cv2 = current.grid[r][c];
            prevBlocks += pv;
            currBlocks += cv2;
            if (pv != cv2) ++changedCells;
        }
    }

    if (changedCells > 0) {
        diff.boardChanged = true;
        diff.blocksAdded   = std::max(0, currBlocks - prevBlocks);
        diff.blocksRemoved = std::max(0, prevBlocks - currBlocks);
    }

    // ---- ライン消去推定 ----
    if (diff.blocksRemoved >= m_config.minBlockChangeForClear) {
        diff.linesCleared = EstimateLinesCleared(m_prevGrid, current.grid);
    }

    // ---- NEXTの変化 ----
    for (int i = 0; i < current.nextCount && i < 5; ++i) {
        if (static_cast<int>(current.next[i]) != m_prevNext[i]) {
            diff.pieceChanged = true;
            break;
        }
    }

    // ---- HOLDの変化 ----
    if (static_cast<int>(current.hold) != m_prevHold) {
        diff.holdChanged = true;
    }

    // ---- ゲームオーバー判定 ----
    // stackHeight が閾値を超え、かつ盤面が大きく変化した場合
    int maxRow = 0;
    for (int r = rows - 1; r >= 0; --r) {
        for (int c = 0; c < cols; ++c) {
            if (current.grid[r][c] != 0) {
                maxRow = r + 1;
                goto heightFound;
            }
        }
    }
    heightFound:
    if (maxRow >= m_config.gameOverThreshold) {
        diff.possibleGameOver = true;
    }

    return diff;
}

// ============================================================================
// ライン消去数の推定
// ============================================================================
// アルゴリズム:
//   「前フレーム → 現フレーム」の間にミノ 1 個（= 4 セル）が着地した前提で、
//   ブロック総数の減少量からライン消去数を逆算する。
//
//   1 ミノ設置のみ (消去 0): curr = prev + 4 → diff = prev + 4 - curr = 0
//   N ラインクリア: curr = prev + 4 - N*10 → diff = N*10
//   よって N ≈ diff / 10（画像ノイズ許容のため四捨五入）
//
//   呼び出し側 (Convert) は IsBoardStable() が true のときだけこれを呼ぶ前提。
// ============================================================================
namespace {
int CountBlocksInGrid(const std::vector<std::vector<int>>& grid) {
    int n = 0;
    for (const auto& row : grid) {
        for (int v : row) {
            if (v != 0) ++n;
        }
    }
    return n;
}
} // namespace

int VisionBridge::EstimateLinesCleared(
    const std::vector<std::vector<int>>& prev,
    const std::vector<std::vector<int>>& curr
) const {
    if (prev.empty() || curr.empty()) return 0;

    const int prevBlocks = CountBlocksInGrid(prev);
    const int currBlocks = CountBlocksInGrid(curr);

    // 1 ミノ (4 セル) が新たに着地した想定で差分を計算
    const int diff = prevBlocks + 4 - currBlocks;

    // 単純な 1 ミノ設置（消去なし）は diff ≈ 0。
    // 5 未満は誤差扱いで 0 行とみなす。
    if (diff < 5) return 0;

    // 四捨五入風の丸め: (diff + 4) / 10
    //   diff =  5..13 → 1 行
    //   diff = 14..23 → 2 行
    //   diff = 24..33 → 3 行
    //   diff ≥   34   → 4 行（テトリス上限）
    int estimated = (diff + 4) / 10;
    if (estimated < 0) estimated = 0;
    if (estimated > 4) estimated = 4;
    return estimated;
}

// ============================================================================
// ゲーム状態トラッキング更新
// ============================================================================
void VisionBridge::UpdateTracking(const FrameDiff& diff) {
    if (diff.linesCleared > 0) {
        // コンボ継続
        ++m_combo;

        // BtB 判定: 4ライン消し（テトリス）か T-Spin なら BtB 継続
        // ※ Vision からは T-Spin かどうかの判定は困難
        //    → 4ライン消しのみ BtB 対象とする（保守的推定）
        if (diff.linesCleared == 4) {
            ++m_btb;
        } else if (diff.linesCleared == 1) {
            // シングルの場合は BtB 途切れ（T-Spin の可能性はあるが判定困難）
            // → 保守的に BtB リセットはしない（T-Spin Single の可能性）
            // 厳密な判定は、操作中ミノが T だったかの追跡が必要
        } else {
            // ダブル・トリプルは BtB 途切れ
            m_btb = 0;
        }
    } else if (diff.boardChanged && diff.blocksAdded > 0 && diff.blocksRemoved == 0) {
        // ミノを置いたがライン消去なし → コンボ途切れ
        m_combo = 0;
    }

    // ゲームオーバー検出
    if (diff.possibleGameOver && diff.boardChanged) {
        // 複数フレーム連続で検出したら確定
        // （ここでは単純にフラグだけセット、呼び出し側で判定）
    }
}

// ============================================================================
// 盤面安定性チェック
// ============================================================================
bool VisionBridge::IsBoardStable(const std::vector<std::vector<int>>& grid) const {
    if (m_stableGrid.empty() || grid.empty()) return false;
    if (m_stableGrid.size() != grid.size()) return false;

    for (int r = 0; r < static_cast<int>(grid.size()); ++r) {
        if (m_stableGrid[r].size() != grid[r].size()) return false;
        for (int c = 0; c < static_cast<int>(grid[r].size()); ++c) {
            if (m_stableGrid[r][c] != grid[r][c]) return false;
        }
    }
    return true;
}
