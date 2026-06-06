// ============================================================================
// TetrisAI.h — テトリスAI 思考ルーチン ヘッダ
// ============================================================================
#pragma once

#include <cstdint>
#include <cstring>
#include <vector>
#include <array>
#include <algorithm>
#include <chrono>
#include <cassert>
#include <climits>
#include <iostream>

// ============================================================================
// 定数定義
// ============================================================================
namespace TetrisConst {
    constexpr int BOARD_WIDTH  = 10;
    constexpr int BOARD_HEIGHT = 22;  // 表示20行 + バッファ2行
    constexpr int VISIBLE_HEIGHT = 20;

    constexpr int SPAWN_X = 3;
    constexpr int SPAWN_Y = 20;  // 上から数えて20段目（0-indexed）

    constexpr int MAX_NEXT     = 5;   // 見えるNEXTの数
    constexpr int NEXT_QUEUE_SIZE = 28; // 内部キューサイズ
    constexpr int MAX_DEPTH    = 12;  // ビームサーチ最大深さ
    constexpr int BEAM_WIDTH   = 200; // ビーム幅（候補数）
    constexpr int MAX_CHILDREN = 80;  // 1ノードの最大子ノード数
}

// ============================================================================
// ミノの種類
// ============================================================================
enum class MinoType : int {
    I = 0, J, L, O, T, S, Z,
    None = 7
};

// ============================================================================
// ライン消去の種類
// ============================================================================
enum class ClearAction {
    None,
    Single,
    Double,
    Triple,
    Quad,      // テトリス
    TSpinSingle,
    TSpinDouble,
    TSpinTriple,
    TSpinMini,
    PerfectClear,
};

// ============================================================================
// ミノの形状定義（4回転状態 × 4セル座標）
// ============================================================================
struct Cell { int x, y; };

struct PieceShape {
    Cell cells[4];
};

extern const PieceShape PIECE_SHAPES[7][4];

// SRS壁蹴りデータ（回転後の追加オフセット4種）
struct KickData {
    Cell offsets[4];
};
extern const KickData SRS_KICK_A[7][4]; // 右回転(CW)
extern const KickData SRS_KICK_B[7][4]; // 左回転(CCW)

// ============================================================================
// 盤面クラス（ビットボード）
// ============================================================================
class Board {
public:
    static constexpr int WIDTH  = TetrisConst::BOARD_WIDTH;
    static constexpr int HEIGHT = TetrisConst::BOARD_HEIGHT;
    static constexpr int FULL_LINE = 0b11111'11111;

    int line[HEIGHT];
    int stackHeight; // 最も高いブロックがある行 (-1 = 空)

    void Init();
    bool Collision(MinoType m, int rot, int px, int py) const;
    int LockMino(MinoType m, int rot, int px, int py);
    void ClearLines();
    void UpdateStackHeight();
    int GetColumnHeights(int colHeight[WIDTH]) const;
    int PopCount() const;
    int CalcDropDistance(MinoType m, int rot, int px, int py) const;

    enum class TSpinResult { None, Mini, Full };
    TSpinResult JudgeTSpin(int rot, int px, int py, int lastKick) const;
};

// ============================================================================
// 落下ミノ状態
// ============================================================================
struct FallingPiece {
    MinoType type = MinoType::None;
    int x = TetrisConst::SPAWN_X;
    int y = TetrisConst::SPAWN_Y;
    int rot = 0;
    int lastKick = 0; // 0=回転操作なし, 1=回転成功(キックなし), 2..5=キック番号
};

struct Placement;

// ============================================================================
// ゲーム状態
// ============================================================================
struct GameState {
    Board board;
    FallingPiece current;
    MinoType hold = MinoType::None;
    bool holdUsed = false;
    MinoType next[TetrisConst::NEXT_QUEUE_SIZE];
    int nextIndex = 0;

    int combo = 0;
    int btb = 0;
    ClearAction lastAction = ClearAction::None;

    bool LockDown();
    bool SpawnPiece(MinoType type);
    bool ApplyPlacement(const Placement& move);
    int CalcAttack() const;
};

// ============================================================================
// 配置候補
// ============================================================================
struct Placement {
    MinoType type = MinoType::None;
    int x = 0;
    int y = 0;
    int rot = 0;
    int lastKick = 0;
    bool usedHold = false;
    int pathCost = 0; // 到達操作数（moveDelay相当の内部評価に使用）
};

// ============================================================================
// 盤面統計（評価関数の中間結果をキャッシュして使い回すための共有型）
// ============================================================================
struct BoardStats {
    int colHeight[Board::WIDTH] = {0};
    int maxHeight = 0;
    int filledCells = 0;
    int holes = 0;
    int buriedHoleDepth = 0;
    int coverCount = 0;
    int roofCount = 0;
    int bumpiness = 0;
    int parityImbalance = 0;
    int holeParityImbalance = 0;
    int oddBlockParity = 0;
    int oddHoleParity = 0;
    int diggableHoles = 0;
    int deepHoles = 0;
    int tSlotCandidates = 0;
    int donationCandidates = 0;
    int openingTemplateAffinity = 0;
    int wellColumn = -1;
    int wellDepth = 0;
    int wellShoulderDelta = 0;
    int wellSurfaceHoles = 0;

    // Phase 3.4: S4W / PC 近接度
    int s4wColumn = -1;   // 4-wide スタッキング列 (-1 = なし, 0-6 = 左端列)
    int pcDistance = -1;   // PC までの距離推定 (-1=遠い, 0=達成, 1=1手で可能)
};

// ============================================================================
// 評価関数重み
// ============================================================================
struct EvalWeights {
    // 地形評価
    int maxHeight      = -55;
    int over10         = -120;
    int over15         = -320;
    int bumpiness      = -20;   // stable: 平積み志向をさらに強化
    int holePenalty    = -240;
    int coverPenalty   = -45;
    int roofPenalty    = -80;

    // 井戸評価
    int wellBonus      = 12;    // stable: 井戸吸引を抑え、平積み優先
    int wellDepth      = 8;

    // リソース評価
    int resource       = 0;

    // 行動評価
    int lineClearSingle  = -15; // stable: シングル逃げを許容 (-50→-15)
    int lineClearDouble  = 20;
    int lineClearTriple  = 60;
    int lineClearQuad    = 300;
    int tSpinSingle      = 150;
    int tSpinDouble      = 400;
    int tSpinTriple      = 600;
    int perfectClear     = 1500;
    int btbBonus         = 80;
    int comboBonus       = 20;

    // ホールド / 無駄使い
    int holdI            = 20;
    int holdT            = 15;
    int wasteI           = -80;
    int wasteT           = -60;

    // 探索伝搬
    double nexusFactor   = 0.5;

    // 強化評価（新規）
    int parityPenalty      = -6;   // 偶奇バランス崩れ
    int buriedHolePenalty  = -32;  // 埋没穴深さ
    int digAccessBonus     = 24;   // 掘りやすさ
    int deepHolePenalty    = -60;  // 深い穴
    int oddBlockPenalty    = -24;  // 総ブロック偶奇
    int oddHolePenalty     = -36;  // 穴の偶奇
    int tSlotReadyBonus    = 70;   // T-slot準備
    int donationBuildBonus = 84;   // donation作成
    int donationKeepBonus  = 22;   // donation維持
    int donationBreakPenalty = 96; // donation破壊
    int openingTemplateBonus = 90; // 開幕テンプレ適合
    int openingMismatchPenalty = -45; // 開幕テンプレ不一致
    int wellRoughPenalty   = -12;  // 井戸荒れ
    int attackWeight       = 110;  // 即時火力換算
    int moveCostPenalty    = 3;    // 操作コスト

    // Phase 3.4
    int s4wBonus           = 0;     // stable: 4-wide 追わない (220→0)。opener で個別に 220 を設定する
    int pcNearBonus        = 1500;  // PC 1 手以内ボーナス
};

// ============================================================================
// 重みプロファイル (Phase 3.3)
// ============================================================================
// ルート探索時に BoardStats に基づいてプロファイルを選択し、探索中はその
// 重みを固定して振動を避ける。
enum class WeightProfileID { Stable, Aggressive, Survival, Opener };

struct WeightProfile {
    EvalWeights stable;      // 安定地形 (低 stack)
    EvalWeights aggressive;  // T-spin 多め高火力狙い
    EvalWeights survival;    // 高 stack 緊急掘り
    EvalWeights opener;      // 開幕 PC チャンス狙い

    static WeightProfile MakeDefault();
    static const EvalWeights& Select(const WeightProfile& profile,
                                     const BoardStats& stats);
    // 同じロジックで ID のみ返す（テレメトリ用）
    static WeightProfileID SelectID(const BoardStats& stats);
};

struct HandlingConfig {
    double frameRate = 60.0;
    double dasFrames = 7.7;
    double arrFrames = 2.0;
    double dcdFrames = 2.0;
    double sdfFactor = 40.0;
};

// ============================================================================
// 評価AI
// ============================================================================
class EvaluateAI {
public:
    static void SetWeights(const EvalWeights& w);
    static const EvalWeights& GetWeights();
    static int Evaluate(const GameState& state, ClearAction action, MinoType lockedPiece);
    static int EvaluateBoard(const GameState& state);
    // 事前計算済み BoardStats を使うオーバーロード（AnalyzeBoard 再計算を避ける）
    static int EvaluateBoard(const GameState& state, const BoardStats& stats);
    static int EvaluateAction(const GameState& state, ClearAction action, MinoType lockedPiece);

private:
    static EvalWeights weights;
};

// ============================================================================
// 展開AI
// ============================================================================
class ExpandAI {
public:
    static int ExpandPlacements(
        const GameState& state,
        Placement outPlacements[],
        int maxPlacements
    );

private:
    static int EnumeratePlacements(
        const Board& board,
        MinoType type,
        bool usedHold,
        int startX,
        int startY,
        int startRot,
        Placement outPlacements[],
        int startIndex,
        int maxPlacements
    );
};

// ============================================================================
// ビームサーチ用ノード
// ============================================================================
struct SearchNode {
    GameState state;
    BoardStats stats;   // state.board の解析結果をキャッシュ（Phase 1.3）
    int score = 0;
    int familyScore = 0;
    int depth = 0;
    int moveCost = 0;
    Placement firstMove;

    bool operator>(const SearchNode& rhs) const {
        return score > rhs.score;
    }
};

// ============================================================================
// ビームサーチAI
// ============================================================================
class BeamSearchAI {
public:
    struct SearchTuning {
        bool enableIterativeDeepening = true;
        bool enableTransposition = true;
        int minBeamWidth = 64;
        int beamDecayStartDepth = 7;      // depth > 7 で半減開始
        int beamHalfPeriod = 4;           // 4 深さごとに半減
        int highStackWidenThreshold = 13;
        double widthBoostFactor = 1.2;    // 時間余裕があるときの拡張倍率
        int transpositionMaxEntries = 200000;

        // Phase 3.2: 動的ビーム幅 (compat 用に旧フィールド名を残さない)
        int baseBeamWidth = 400;          // デフォルトビーム幅 (200→400)
        int maxBeamWidth  = 1200;         // 時間余裕時の上限
    };

    struct SearchResult {
        Placement bestMove;
        int score = INT_MIN;
        int nodesExplored = 0;
        int depthReached = 0;
        double elapsedMs = 0.0;
        bool gameOver = false;
        WeightProfileID profile = WeightProfileID::Stable;
    };

    static void SetTuning(const SearchTuning& tuning);
    static void SetHandling(const HandlingConfig& handling);

    static SearchResult Search(
        const GameState& state,
        int beamWidth = TetrisConst::BEAM_WIDTH,
        int maxDepth  = TetrisConst::MAX_DEPTH,
        double timeLimitMs = 1000.0
    );
};

// ============================================================================
// ユーティリティ
// ============================================================================
namespace TetrisUtil {
    const char* MinoName(MinoType type);
    const char* ActionName(ClearAction act);
    void PrintBoard(const Board& board, int highlightRow = -1);
    void PrintGameInfo(const GameState& state);
}
