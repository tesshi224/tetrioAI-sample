// ============================================================================
// VisionBridge.h — Vision ↔ AI 変換ブリッジ
// ============================================================================
// ■ 役割:
//   - Vision モジュールの BoardState を AI モジュールの GameState に変換
//   - ミノID の相互変換 (vision::MinoID ↔ MinoType)
//   - 差分検出: 前フレームとの盤面差分から「何が起きたか」を推定
//   - ゲーム状態トラッキング: フレームをまたいだ combo/btb の追跡
//
// ■ 設計方針:
//   - Vision/AI 双方のヘッダに依存するが、変換ロジックをここに閉じ込める
//   - ステートフル: 前フレームの情報を保持して差分検出に使う
//   - パラメータ調整可能な閾値を BridgeConfig に集約
//
// ■ 注意:
//   - Vision の board[row][col] は row=0 が最下段
//   - AI の Board.line[i] も line[0] が最下段 → 座標系は一致
// ============================================================================
#pragma once

#include <vector>
#include <array>
#include <chrono>

// GameState は値メンバとして保持するため、前方宣言ではなく完全型が必要。
#include "../src/TetrisAI.h"

// 前方宣言（循環依存回避）
// -- Vision 側 --
namespace vision {
    struct BoardState;
    struct BoardBits;
    enum class MinoID : int;
}

// ============================================================================
// BridgeConfig — 変換パラメータ
// ============================================================================
struct BridgeConfig {
    // ---- 差分検出 ----
    int minBlockChangeForClear = 8;   // ライン消去と判定する最低変化ブロック数
    int gameOverThreshold      = 15;  // stackHeight がこれ以上ならゲームオーバー疑い

    // ---- フレーム間安定性 ----
    int stableFramesRequired   = 2;   // 盤面が何フレーム安定したら確定とするか
    double maxFrameIntervalMs  = 200; // これ以上間隔が空いたらリセット

    // ---- AI コール制御 ----
    double aiThinkTimeLimitMs  = 500;  // AI思考制限時間(ms)
    int    aiBeamWidth         = 200;  // ビーム幅
    int    aiMaxDepth          = 12;   // 最大探索深さ
};

// ============================================================================
// FrameDiff — フレーム間差分情報
// ============================================================================
struct FrameDiff {
    bool boardChanged    = false;   // 盤面に変化があったか
    int  blocksAdded     = 0;       // 追加されたブロック数
    int  blocksRemoved   = 0;       // 削除されたブロック数
    int  linesCleared    = 0;       // 消去されたライン数（推定）
    bool pieceChanged    = false;   // 操作中ミノが変わった（＝新しいミノ）
    bool holdChanged     = false;   // ホールドが変わった
    bool possibleGameOver = false;  // ゲームオーバーの疑い
};

// ============================================================================
// VisionBridge
// ============================================================================
class VisionBridge {
public:
    VisionBridge();
    ~VisionBridge();

    // ---- 初期化 ----
    void Init(const BridgeConfig& config = BridgeConfig{});
    void Reset();

    // ================================================================
    // メイン変換: BoardState → GameState
    // ================================================================
    // 現在の Vision 解析結果を AI のゲーム状態に変換する
    // combo/btb はフレーム間の差分追跡で推定
    GameState Convert(const vision::BoardState& boardState);

    // ================================================================
    // 差分検出
    // ================================================================
    // 前フレームとの差分を計算
    FrameDiff DetectDiff(const vision::BoardState& current);

    // ================================================================
    // 個別変換ユーティリティ（static）
    // ================================================================

    // vision::MinoID → MinoType
    static MinoType ToMinoType(vision::MinoID id);

    // MinoType → vision::MinoID
    static vision::MinoID ToMinoID(MinoType type);

    // BoardState.grid → Board (ビットボード)
    // NOTE: 列レイアウトは AI 側 BitForCol(x) = 1 << (WIDTH-1-x) に厳密一致
    //       (col0=bit9 .. col9=bit0)。以前の実装は逆順だった。
    static Board ConvertBoard(const std::vector<std::vector<int>>& grid);

    // BoardState.boardBits → Board（Phase 2.5 高速パス）
    // BoardBits はすでに AI と同一ビットレイアウトなので単純コピー。
    static Board ConvertBoardBits(const vision::BoardBits& bits);

    // BoardState.next → MinoType配列
    static void ConvertNext(
        const std::array<vision::MinoID, 5>& visionNext,
        int nextCount,
        MinoType outNext[],
        int& outCount
    );

    // ================================================================
    // ゲーム状態トラッキング
    // ================================================================
    int  GetCombo() const { return m_combo; }
    int  GetBtb()   const { return m_btb; }
    bool IsGameOver() const { return m_gameOver; }
    int  GetFrameCount() const { return m_frameCount; }

    // 手動で combo/btb を設定（補正用）
    void SetCombo(int combo) { m_combo = combo; }
    void SetBtb(int btb)     { m_btb = btb; }

    // ================================================================
    // デバッグ
    // ================================================================
    const FrameDiff& GetLastDiff() const { return m_lastDiff; }

private:
    BridgeConfig m_config;

    // ---- 前フレーム情報 ----
    std::vector<std::vector<int>> m_prevGrid;
    std::array<int, 5> m_prevNext;  // MinoID を int で保持
    int m_prevHold = -1;
    bool m_hasPrevFrame = false;

    // ---- NEXT[0] デバウンス ----
    // NEXT 分類は S/V や H バンド境界で 1 フレーム揺れる (Unknown↔正解) ため、
    // 「直近に確定した NEXT[0]」を別管理し 2 フレーム連続で一致したときだけ
    // 確定扱いにする。pieceChanged の誤発火を防ぐのが目的。
    int m_confirmedNext0 = -1;      // 現在「確定」している NEXT[0]
    int m_candidateNext0 = -1;      // 直前フレームで観測された候補
    int m_candidateRunLen = 0;      // 候補が連続して観測された回数

    // ---- ゲーム状態トラッキング ----
    int m_combo     = 0;
    int m_btb       = 0;
    bool m_gameOver = false;
    int m_frameCount = 0;

    // ---- 安定性チェック ----
    // m_stableGrid: 直近に採用した盤面 (次フレームの安定比較基準)
    // m_unstableFrames: 現在のフレームが安定盤面と食い違ったまま連続している回数
    // m_lastValidState: 最後に AI に渡した GameState (遷移中の代替として返す)
    int m_stableCount = 0;
    int m_unstableFrames = 0;
    std::vector<std::vector<int>> m_stableGrid;
    GameState m_lastValidState{};
    bool m_hasLastValidState = false;

    // ---- 差分結果 ----
    FrameDiff m_lastDiff;

    // ---- 内部関数 ----
    int  EstimateLinesCleared(
        const std::vector<std::vector<int>>& prev,
        const std::vector<std::vector<int>>& curr
    ) const;

    void UpdateTracking(const FrameDiff& diff);
    bool IsBoardStable(const std::vector<std::vector<int>>& grid) const;
};
