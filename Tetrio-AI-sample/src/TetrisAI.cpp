// ============================================================================
// TetrisAI.cpp — テトリスAI 思考ルーチン 実装（全面改修版）
// ============================================================================

#include "TetrisAI.h"

#include <unordered_map>
#include <deque>
#include <cmath>
#include <limits>
#include <tuple>
#include <thread>
#include <mutex>
#include <atomic>

// ============================================================================
// ミノ形状データ（7種 × 4回転）
// 座標系: y は上向きを正
// ============================================================================
const PieceShape PIECE_SHAPES[7][4] = {
    // I
    {
        {{{0, 0}, {1, 0}, {2, 0}, {3, 0}}},
        {{{2, 0}, {2, -1}, {2, -2}, {2, -3}}},
        {{{0, -2}, {1, -2}, {2, -2}, {3, -2}}},
        {{{1, 0}, {1, -1}, {1, -2}, {1, -3}}},
    },
    // J
    {
        {{{0, 0}, {0, -1}, {1, -1}, {2, -1}}},
        {{{1, 0}, {2, 0}, {1, -1}, {1, -2}}},
        {{{0, -1}, {1, -1}, {2, -1}, {2, -2}}},
        {{{1, 0}, {1, -1}, {0, -2}, {1, -2}}},
    },
    // L
    {
        {{{2, 0}, {0, -1}, {1, -1}, {2, -1}}},
        {{{1, 0}, {1, -1}, {1, -2}, {2, -2}}},
        {{{0, -1}, {1, -1}, {2, -1}, {0, -2}}},
        {{{0, 0}, {1, 0}, {1, -1}, {1, -2}}},
    },
    // O
    {
        {{{0, 0}, {1, 0}, {0, -1}, {1, -1}}},
        {{{0, 0}, {1, 0}, {0, -1}, {1, -1}}},
        {{{0, 0}, {1, 0}, {0, -1}, {1, -1}}},
        {{{0, 0}, {1, 0}, {0, -1}, {1, -1}}},
    },
    // T
    {
        {{{1, 0}, {0, -1}, {1, -1}, {2, -1}}},
        {{{1, 0}, {1, -1}, {2, -1}, {1, -2}}},
        {{{0, -1}, {1, -1}, {2, -1}, {1, -2}}},
        {{{1, 0}, {0, -1}, {1, -1}, {1, -2}}},
    },
    // S
    {
        {{{1, 0}, {2, 0}, {0, -1}, {1, -1}}},
        {{{1, 0}, {1, -1}, {2, -1}, {2, -2}}},
        {{{1, -1}, {2, -1}, {0, -2}, {1, -2}}},
        {{{0, 0}, {0, -1}, {1, -1}, {1, -2}}},
    },
    // Z
    {
        {{{0, 0}, {1, 0}, {1, -1}, {2, -1}}},
        {{{2, 0}, {1, -1}, {2, -1}, {1, -2}}},
        {{{0, -1}, {1, -1}, {1, -2}, {2, -2}}},
        {{{1, 0}, {0, -1}, {1, -1}, {0, -2}}},
    },
};

// ============================================================================
// SRS 壁蹴りデータ
// 0-offset は別処理し、ここでは追加4パターンのみ保持
// ============================================================================
static const KickData KICK_JLSTZ_CW[4] = {
    {{{-1, 0}, {-1, 1}, {0, -2}, {-1, -2}}},
    {{{ 1, 0}, { 1,-1}, {0,  2}, { 1,  2}}},
    {{{ 1, 0}, { 1, 1}, {0, -2}, { 1, -2}}},
    {{{-1, 0}, {-1,-1}, {0,  2}, {-1,  2}}},
};

static const KickData KICK_JLSTZ_CCW[4] = {
    {{{ 1, 0}, { 1, 1}, {0, -2}, { 1, -2}}},
    {{{ 1, 0}, { 1,-1}, {0,  2}, { 1,  2}}},
    {{{-1, 0}, {-1, 1}, {0, -2}, {-1, -2}}},
    {{{-1, 0}, {-1,-1}, {0,  2}, {-1,  2}}},
};

static const KickData KICK_I_CW[4] = {
    {{{-2, 0}, { 1, 0}, {-2,-1}, { 1, 2}}},
    {{{-1, 0}, { 2, 0}, {-1, 2}, { 2,-1}}},
    {{{ 2, 0}, {-1, 0}, { 2, 1}, {-1,-2}}},
    {{{ 1, 0}, {-2, 0}, { 1,-2}, {-2, 1}}},
};

static const KickData KICK_I_CCW[4] = {
    {{{-1, 0}, { 2, 0}, {-1, 2}, { 2,-1}}},
    {{{ 2, 0}, {-1, 0}, { 2, 1}, {-1,-2}}},
    {{{ 1, 0}, {-2, 0}, { 1,-2}, {-2, 1}}},
    {{{-2, 0}, { 1, 0}, {-2,-1}, { 1, 2}}},
};

const KickData SRS_KICK_A[7][4] = {
    {KICK_I_CW[0], KICK_I_CW[1], KICK_I_CW[2], KICK_I_CW[3]},
    {KICK_JLSTZ_CW[0], KICK_JLSTZ_CW[1], KICK_JLSTZ_CW[2], KICK_JLSTZ_CW[3]},
    {KICK_JLSTZ_CW[0], KICK_JLSTZ_CW[1], KICK_JLSTZ_CW[2], KICK_JLSTZ_CW[3]},
    {{{{0,0},{0,0},{0,0},{0,0}}}, {{{0,0},{0,0},{0,0},{0,0}}}, {{{0,0},{0,0},{0,0},{0,0}}}, {{{0,0},{0,0},{0,0},{0,0}}}},
    {KICK_JLSTZ_CW[0], KICK_JLSTZ_CW[1], KICK_JLSTZ_CW[2], KICK_JLSTZ_CW[3]},
    {KICK_JLSTZ_CW[0], KICK_JLSTZ_CW[1], KICK_JLSTZ_CW[2], KICK_JLSTZ_CW[3]},
    {KICK_JLSTZ_CW[0], KICK_JLSTZ_CW[1], KICK_JLSTZ_CW[2], KICK_JLSTZ_CW[3]},
};

const KickData SRS_KICK_B[7][4] = {
    {KICK_I_CCW[0], KICK_I_CCW[1], KICK_I_CCW[2], KICK_I_CCW[3]},
    {KICK_JLSTZ_CCW[0], KICK_JLSTZ_CCW[1], KICK_JLSTZ_CCW[2], KICK_JLSTZ_CCW[3]},
    {KICK_JLSTZ_CCW[0], KICK_JLSTZ_CCW[1], KICK_JLSTZ_CCW[2], KICK_JLSTZ_CCW[3]},
    {{{{0,0},{0,0},{0,0},{0,0}}}, {{{0,0},{0,0},{0,0},{0,0}}}, {{{0,0},{0,0},{0,0},{0,0}}}, {{{0,0},{0,0},{0,0},{0,0}}}},
    {KICK_JLSTZ_CCW[0], KICK_JLSTZ_CCW[1], KICK_JLSTZ_CCW[2], KICK_JLSTZ_CCW[3]},
    {KICK_JLSTZ_CCW[0], KICK_JLSTZ_CCW[1], KICK_JLSTZ_CCW[2], KICK_JLSTZ_CCW[3]},
    {KICK_JLSTZ_CCW[0], KICK_JLSTZ_CCW[1], KICK_JLSTZ_CCW[2], KICK_JLSTZ_CCW[3]},
};

namespace {

inline int BitForCol(int x) {
    return 1 << (Board::WIDTH - 1 - x);
}

inline int PopCountFast(int v) {
    v = v - ((v >> 1) & 0x55555555);
    v = (v & 0x33333333) + ((v >> 2) & 0x33333333);
    v = (v + (v >> 4)) & 0x0f0f0f0f;
    return (v * 0x01010101) >> 24;
}

inline bool IsFilled(const Board& board, int x, int y) {
    if (x < 0 || x >= Board::WIDTH || y < 0) return true;
    if (y >= Board::HEIGHT) return false;
    return (board.line[y] & BitForCol(x)) != 0;
}

// BoardStats は TetrisAI.h に移動済（Phase 1.3: キャッシュ共有のため）

int CountTSlotCandidates(const Board& board) {
    int score = 0;

    for (int y = 1; y < TetrisConst::VISIBLE_HEIGHT - 1; ++y) {
        for (int x = 1; x < Board::WIDTH - 1; ++x) {
            if (IsFilled(board, x, y)) continue;

            // 典型的なT-slotの最低条件（左右壁＋床）
            if (!IsFilled(board, x - 1, y) || !IsFilled(board, x + 1, y) || !IsFilled(board, x, y - 1)) {
                continue;
            }

            bool entryOpen = !IsFilled(board, x, y + 1)
                          || !IsFilled(board, x - 1, y + 1)
                          || !IsFilled(board, x + 1, y + 1);
            if (!entryOpen) continue;

            int corners = 0;
            if (IsFilled(board, x - 1, y + 1)) ++corners;
            if (IsFilled(board, x + 1, y + 1)) ++corners;
            if (IsFilled(board, x - 1, y - 1)) ++corners;
            if (IsFilled(board, x + 1, y - 1)) ++corners;

            if (corners >= 2) {
                score += (corners >= 3) ? 2 : 1;
            }
        }
    }

    return score;
}

int CountDonationCandidates(const Board& board) {
    int score = 0;
    for (int y = 1; y < TetrisConst::VISIBLE_HEIGHT - 2; ++y) {
        for (int x = 1; x < Board::WIDTH - 1; ++x) {
            if (IsFilled(board, x, y)) continue;
            if (!IsFilled(board, x - 1, y) || !IsFilled(board, x + 1, y) || !IsFilled(board, x, y - 1)) continue;

            bool entryBlocked = IsFilled(board, x, y + 1);
            bool sideEscape = !IsFilled(board, x - 1, y + 1) || !IsFilled(board, x + 1, y + 1);
            if (!entryBlocked || !sideEscape) continue;

            int support = 0;
            if (IsFilled(board, x - 1, y + 1)) ++support;
            if (IsFilled(board, x + 1, y + 1)) ++support;
            if (IsFilled(board, x - 1, y - 1)) ++support;
            if (IsFilled(board, x + 1, y - 1)) ++support;
            if (support >= 2) ++score;
        }
    }
    return score;
}

int CountUpcomingPiece(const GameState& state, MinoType type, int lookahead) {
    int c = 0;
    int end = std::min(state.nextIndex + 1 + lookahead, TetrisConst::NEXT_QUEUE_SIZE);
    for (int i = state.nextIndex + 1; i < end; ++i) {
        if (state.next[i] == type) ++c;
    }
    return c;
}

int ScorePCOpener(const GameState& state, const BoardStats& st) {
    const int placed = std::max(0, state.nextIndex);
    if (placed > 8) return 0;

    int score = 0;
    if (st.maxHeight <= 4) score += 2;
    if (st.holes == 0) score += 2;
    if ((st.filledCells % 4) == 0) score += 2;
    if (st.parityImbalance <= 2) score += 1;
    if (st.bumpiness <= 10) score += 1;

    if (placed <= 4 && st.holes > 0) score -= 2;
    return std::max(0, score);
}

int ScoreTKIOpener(const GameState& state, const BoardStats& st) {
    const int placed = std::max(0, state.nextIndex);
    if (placed > 8) return 0;

    int score = 0;
    bool hasTResource = (state.hold == MinoType::T) || (CountUpcomingPiece(state, MinoType::T, 6) > 0);
    if (hasTResource) score += 2;
    if (st.maxHeight <= 6) score += 2;
    if (st.tSlotCandidates >= 1) score += 2;
    if (st.holes <= 2) score += 1;

    bool edgeWell = (st.wellColumn == 0 || st.wellColumn == Board::WIDTH - 1);
    if (edgeWell && st.wellDepth >= 2) score += 1;

    if (placed <= 4 && st.holes > 3) score -= 2;
    return std::max(0, score);
}

int ScoreDTCannon(const GameState& state, const BoardStats& st) {
    const int placed = std::max(0, state.nextIndex);
    if (placed > 10) return 0;

    int score = 0;
    bool hasTResource = (state.hold == MinoType::T) || (CountUpcomingPiece(state, MinoType::T, 6) > 0);
    if (hasTResource) score += 2;
    if (st.maxHeight >= 4 && st.maxHeight <= 9) score += 1;
    if (st.tSlotCandidates >= 2) score += 2;
    if (st.donationCandidates > 0) score += 2;
    if (st.wellDepth >= 1) score += 1;

    if (st.deepHoles > 2) score -= 2;
    return std::max(0, score);
}

int EstimateOpeningTemplateAffinity(const GameState& state, const BoardStats& st) {
    const int placed = std::max(0, state.nextIndex);
    if (placed > 10) return 0;

    int tki = ScoreTKIOpener(state, st);
    int dt = ScoreDTCannon(state, st);
    int pc = ScorePCOpener(state, st);

    int affinity = std::max({tki, dt, pc});
    if (placed <= 4 && affinity == 0) {
        return 0;
    }
    return std::min(4, affinity);
}

BoardStats AnalyzeBoard(const Board& board) {
    BoardStats st;
    board.GetColumnHeights(st.colHeight);
    st.maxHeight = board.stackHeight + 1;

    int fillBlack = 0;
    int fillWhite = 0;
    int holeBlack = 0;
    int holeWhite = 0;

    for (int y = 0; y < Board::HEIGHT; ++y) {
        int line = board.line[y];
        st.filledCells += PopCountFast(line);
        for (int x = 0; x < Board::WIDTH; ++x) {
            if (line & BitForCol(x)) {
                if (((x + y) & 1) == 0) ++fillBlack;
                else ++fillWhite;
            }
        }
    }

    for (int x = 0; x < Board::WIDTH - 1; ++x) {
        int d = st.colHeight[x] - st.colHeight[x + 1];
        st.bumpiness += d * d;
    }

    for (int x = 0; x < Board::WIDTH; ++x) {
        bool seenBlock = false;
        int blocksAbove = 0;

        for (int y = st.colHeight[x] - 1; y >= 0; --y) {
            bool filled = (board.line[y] & BitForCol(x)) != 0;
            if (filled) {
                seenBlock = true;
                ++blocksAbove;
            } else if (seenBlock) {
                ++st.holes;
                st.buriedHoleDepth += blocksAbove;
                st.coverCount += blocksAbove;
                if (blocksAbove <= 2) ++st.diggableHoles;
                else ++st.deepHoles;

                if (y + 1 < Board::HEIGHT && (board.line[y + 1] & BitForCol(x)) != 0) {
                    ++st.roofCount;
                }

                if (((x + y) & 1) == 0) ++holeBlack;
                else ++holeWhite;
            }
        }
    }

    st.parityImbalance = std::abs(fillBlack - fillWhite);
    st.holeParityImbalance = std::abs(holeBlack - holeWhite);
    st.oddBlockParity = st.filledCells & 1;
    st.oddHoleParity = st.holes & 1;
    st.tSlotCandidates = CountTSlotCandidates(board);
    st.donationCandidates = CountDonationCandidates(board);

    // Phase 3.4: S4W (stacking 4-wide) 検出
    // 左端 or 右端の 4 列が完全に空で残り 6 列が規則的に積まれていればボーナス。
    // maxHeight < 8 のときのみ有効（高すぎると崩壊リスク大）。
    st.s4wColumn = -1;
    if (st.maxHeight < 8) {
        auto check4w = [&](int emptyStart) {
            // emptyStart..emptyStart+3 の 4 列が高さ 0 か
            for (int i = 0; i < 4; ++i) {
                if (st.colHeight[emptyStart + i] > 0) return false;
            }
            // 残り 6 列が全て高さ > 0
            int stackStart = (emptyStart == 0) ? 4 : 0;
            int filledCount = 0;
            for (int i = 0; i < 6; ++i) {
                if (st.colHeight[stackStart + i] > 0) ++filledCount;
            }
            return filledCount >= 4; // 少なくとも 4/6 列が積まれている
        };
        if (check4w(0))      st.s4wColumn = 0;
        else if (check4w(6)) st.s4wColumn = 6;
    }

    // Phase 3.4: PC 近接度 (残ブロック数に基づく簡易推定)
    // 残 4 セル以下 ＝ 次のミノで PC 可能性あり
    st.pcDistance = -1;
    if (st.filledCells == 0) {
        st.pcDistance = 0; // 既に空盤 = PC 達成済
    } else if (st.filledCells <= 4 && st.holes == 0) {
        // 穴なしで 4 セル以下 → 1 ミノの設置で消えるかもしれない
        st.pcDistance = 1;
    }

    for (int x = 0; x < Board::WIDTH; ++x) {
        int left = (x == 0) ? 24 : st.colHeight[x - 1];
        int right = (x == Board::WIDTH - 1) ? 24 : st.colHeight[x + 1];
        int depth = std::min(left, right) - st.colHeight[x];

        if (depth > st.wellDepth) {
            st.wellDepth = depth;
            st.wellColumn = x;
            st.wellShoulderDelta = std::abs(left - right);
        }
    }

    if (st.wellColumn >= 0 && st.wellDepth > 0) {
        for (int side : {-1, 1}) {
            int sx = st.wellColumn + side;
            if (sx < 0 || sx >= Board::WIDTH) continue;

            int top = std::min(st.colHeight[sx], st.colHeight[st.wellColumn] + st.wellDepth);
            for (int y = 0; y < top; ++y) {
                if (!IsFilled(board, sx, y)) {
                    ++st.wellSurfaceHoles;
                }
            }
        }
    }

    return st;
}

bool TryRotate(
    const Board& board,
    MinoType type,
    int x,
    int y,
    int rot,
    int dir,
    int& outX,
    int& outY,
    int& outRot,
    int& outKick
) {
    if (type == MinoType::None) return false;

    outRot = (rot + (dir > 0 ? 1 : 3)) & 3;

    // キックなし
    if (!board.Collision(type, outRot, x, y)) {
        outX = x;
        outY = y;
        outKick = 1;
        return true;
    }

    if (type == MinoType::O) {
        return false;
    }

    const int idx = static_cast<int>(type);
    const KickData& table = (dir > 0) ? SRS_KICK_A[idx][rot] : SRS_KICK_B[idx][rot];

    for (int i = 0; i < 4; ++i) {
        int nx = x + table.offsets[i].x;
        int ny = y + table.offsets[i].y;
        if (!board.Collision(type, outRot, nx, ny)) {
            outX = nx;
            outY = ny;
            outKick = i + 2;
            return true;
        }
    }

    return false;
}

struct HandlingRuntime {
    int dasMs = 128;
    int arrMs = 33;
    int dcdMs = 33;
    int softDropStepMs = 1;
};

HandlingRuntime g_handling;

int FramesToMs(double frames, double frameRate) {
    double fr = (frameRate > 1.0) ? frameRate : 60.0;
    return std::max(1, static_cast<int>(std::lround((1000.0 * frames) / fr)));
}

struct ReachState {
    int x;
    int y;
    int rot;
    int lastKick;
    int shiftDir;
    int cost;
};

inline std::uint64_t EncodeReach(const ReachState& s) {
    std::uint64_t x = static_cast<std::uint64_t>(s.x + 8) & 0x3f;
    std::uint64_t y = static_cast<std::uint64_t>(s.y + 8) & 0x3f;
    std::uint64_t r = static_cast<std::uint64_t>(s.rot) & 0x3;
    std::uint64_t k = static_cast<std::uint64_t>(s.lastKick) & 0x7;
    std::uint64_t d = static_cast<std::uint64_t>(s.shiftDir + 1) & 0x3;
    return x | (y << 6) | (r << 12) | (k << 14) | (d << 17);
}

inline std::uint64_t EncodePlacement(MinoType type, const ReachState& s, bool usedHold) {
    std::uint64_t t = static_cast<std::uint64_t>(static_cast<int>(type)) & 0x7;
    std::uint64_t x = static_cast<std::uint64_t>(s.x + 8) & 0x3f;
    std::uint64_t y = static_cast<std::uint64_t>(s.y + 8) & 0x3f;
    std::uint64_t r = static_cast<std::uint64_t>(s.rot) & 0x3;
    std::uint64_t k = static_cast<std::uint64_t>(s.lastKick) & 0x7;
    std::uint64_t h = usedHold ? 1ull : 0ull;
    return t | (x << 3) | (y << 9) | (r << 15) | (k << 17) | (h << 20);
}

// Phase 5.4: BFS に固定サイズ循環バッファ + フラット visited 配列を使用。
// EncodeReach のキー空間は最大 2^19 = 524288。visited 配列で O(1) ルックアップ。
// std::deque → std::array<ReachState, 4096> リングバッファで allocation ゼロ。

static constexpr int REACH_KEY_BITS  = 19;
static constexpr int REACH_KEY_COUNT = 1 << REACH_KEY_BITS; // 524288
static constexpr int RING_BUF_SIZE   = 4096;

// placement キーは最大 2^21 = 2097152。フラット配列で管理する。
static constexpr int PLACE_KEY_BITS  = 21;
static constexpr int PLACE_KEY_COUNT = 1 << PLACE_KEY_BITS;

int EnumerateReachablePlacements(
    const Board& board,
    MinoType type,
    bool usedHold,
    int startX,
    int startY,
    int startRot,
    Placement outPlacements[],
    int startIndex,
    int maxPlacements
) {
    if (type == MinoType::None || startIndex >= maxPlacements) {
        return startIndex;
    }

    ReachState start {startX, startY, startRot & 3, 0, 0, 0};

    if (board.Collision(type, start.rot, start.x, start.y)) {
        if (!board.Collision(type, start.rot, start.x, start.y + 1)) {
            start.y += 1;
        } else {
            return startIndex;
        }
    }

    // スレッドローカルな visited / placement テーブル (再利用で allocation 回避)
    // generation カウンターでリセットを O(1) に
    thread_local std::vector<int> visitedCost(REACH_KEY_COUNT, INT_MAX);
    thread_local std::vector<Placement> placementMap(PLACE_KEY_COUNT);
    thread_local std::vector<bool> placementUsed(PLACE_KEY_COUNT, false);
    thread_local int generation = 0;
    thread_local std::vector<int> visitedGen(REACH_KEY_COUNT, -1);
    thread_local std::vector<int> placementGen(PLACE_KEY_COUNT, -1);

    ++generation;

    // 循環バッファ
    std::array<ReachState, RING_BUF_SIZE> ring;
    int ringHead = 0, ringTail = 0;
    int ringCount = 0;

    auto ringPush = [&](const ReachState& s) {
        if (ringCount >= RING_BUF_SIZE) return; // overflow guard
        ring[ringTail] = s;
        ringTail = (ringTail + 1) & (RING_BUF_SIZE - 1);
        ++ringCount;
    };

    auto ringPop = [&]() -> ReachState {
        ReachState s = ring[ringHead];
        ringHead = (ringHead + 1) & (RING_BUF_SIZE - 1);
        --ringCount;
        return s;
    };

    auto enqueue = [&](const ReachState& s) {
        if (s.cost > 6000) return;
        if (board.Collision(type, s.rot, s.x, s.y)) return;

        std::uint64_t key = EncodeReach(s);
        int idx = static_cast<int>(key); // key < REACH_KEY_COUNT guaranteed by bit widths

        if (visitedGen[idx] == generation && visitedCost[idx] <= s.cost) return;

        visitedGen[idx] = generation;
        visitedCost[idx] = s.cost;
        ringPush(s);
    };

    // placement 記録用の収集バッファ
    std::vector<std::uint64_t> placementKeys;
    placementKeys.reserve(128);

    enqueue(start);

    while (ringCount > 0) {
        ReachState cur = ringPop();

        // 接地している状態を着手候補として記録
        if (board.Collision(type, cur.rot, cur.x, cur.y - 1)) {
            Placement pl;
            pl.type = type;
            pl.x = cur.x;
            pl.y = cur.y;
            pl.rot = cur.rot;
            pl.lastKick = cur.lastKick;
            pl.usedHold = usedHold;
            pl.pathCost = cur.cost + (usedHold ? g_handling.dcdMs : 0);

            std::uint64_t pKey = EncodePlacement(type, cur, usedHold);
            int pIdx = static_cast<int>(pKey);

            if (placementGen[pIdx] != generation || pl.pathCost < placementMap[pIdx].pathCost) {
                if (placementGen[pIdx] != generation) {
                    placementKeys.push_back(pKey);
                }
                placementGen[pIdx] = generation;
                placementMap[pIdx] = pl;
            }
        } else {
            // ハードドロップ（到達高速化）
            int drop = board.CalcDropDistance(type, cur.rot, cur.x, cur.y);
            if (drop > 0) {
                ReachState hd = cur;
                hd.y -= drop;
                hd.cost += 1;
                hd.lastKick = 0;
                hd.shiftDir = 0;
                enqueue(hd);
            }
        }

        // 左右移動
        int moveLeftCost = (cur.shiftDir == -1) ? g_handling.arrMs : g_handling.dasMs;
        int moveRightCost = (cur.shiftDir == 1) ? g_handling.arrMs : g_handling.dasMs;
        enqueue({cur.x - 1, cur.y, cur.rot, 0, -1, cur.cost + moveLeftCost});
        enqueue({cur.x + 1, cur.y, cur.rot, 0, 1, cur.cost + moveRightCost});

        // ソフトドロップ
        enqueue({cur.x, cur.y - 1, cur.rot, 0, 0, cur.cost + g_handling.softDropStepMs});

        // 回転CW/CCW
        {
            int nx = 0, ny = 0, nr = 0, nk = 0;
            if (TryRotate(board, type, cur.x, cur.y, cur.rot, +1, nx, ny, nr, nk)) {
                enqueue({nx, ny, nr, nk, 0, cur.cost + g_handling.dcdMs});
            }
            if (TryRotate(board, type, cur.x, cur.y, cur.rot, -1, nx, ny, nr, nk)) {
                enqueue({nx, ny, nr, nk, 0, cur.cost + g_handling.dcdMs});
            }
        }
    }

    // placement を収集・ソート
    std::vector<Placement> placements;
    placements.reserve(placementKeys.size());
    for (std::uint64_t pKey : placementKeys) {
        int pIdx = static_cast<int>(pKey);
        if (placementGen[pIdx] == generation) {
            placements.push_back(placementMap[pIdx]);
        }
    }

    std::sort(placements.begin(), placements.end(), [](const Placement& a, const Placement& b) {
        if (a.pathCost != b.pathCost) return a.pathCost < b.pathCost;
        if (a.y != b.y) return a.y < b.y;
        if (a.x != b.x) return a.x < b.x;
        if (a.rot != b.rot) return a.rot < b.rot;
        return a.lastKick > b.lastKick;
    });

    int count = startIndex;
    for (const Placement& pl : placements) {
        if (count >= maxPlacements) break;
        outPlacements[count++] = pl;
    }

    return count;
}

bool ApplyPlacement(const GameState& input, const Placement& pl, GameState& output, MinoType& lockedPiece) {
    output = input;
    lockedPiece = pl.type;
    return output.ApplyPlacement(pl);
}

std::uint64_t HashState(const GameState& s) {
    std::uint64_t h = 1469598103934665603ull;

    auto mix = [&h](std::uint64_t v) {
        h ^= v + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2);
    };

    for (int y = 0; y < Board::HEIGHT; ++y) {
        mix(static_cast<std::uint64_t>(s.board.line[y] + (y * 1315423911u)));
    }
    mix(static_cast<std::uint64_t>(s.board.stackHeight + 64));

    mix(static_cast<std::uint64_t>(static_cast<int>(s.current.type) + 11));
    mix(static_cast<std::uint64_t>(s.current.x + 32));
    mix(static_cast<std::uint64_t>(s.current.y + 32));
    mix(static_cast<std::uint64_t>(s.current.rot + 8));

    mix(static_cast<std::uint64_t>(static_cast<int>(s.hold) + 11));
    mix(static_cast<std::uint64_t>(s.holdUsed ? 1 : 0));
    mix(static_cast<std::uint64_t>(s.nextIndex + 64));

    for (int i = 0; i < TetrisConst::MAX_NEXT; ++i) {
        int idx = std::min(TetrisConst::NEXT_QUEUE_SIZE - 1, std::max(0, s.nextIndex + i));
        mix(static_cast<std::uint64_t>(static_cast<int>(s.next[idx]) + (i + 1) * 17));
    }

    mix(static_cast<std::uint64_t>(s.combo + 64));
    mix(static_cast<std::uint64_t>(s.btb + 64));
    mix(static_cast<std::uint64_t>(static_cast<int>(s.lastAction) + 3));

    return h;
}

struct TTEntry {
    std::uint64_t key = 0;
    int depthRemaining = -1;
    int familyScore = std::numeric_limits<int>::min();
    bool used = false;
};

class TranspositionTable {
public:
    void Reset(int maxEntries) {
        int cap = std::max(1024, maxEntries);
        slots.assign(static_cast<size_t>(cap), TTEntry{});
    }

    bool Pass(
        const GameState& state,
        int depthRemaining,
        int familyScore,
        const BeamSearchAI::SearchTuning& tuning
    ) {
        if (!tuning.enableTransposition) return true;
        if (slots.empty()) return true;

        std::uint64_t key = HashState(state);
        size_t cap = slots.size();
        size_t base = key % cap;

        int replaceIdx = -1;
        int weakestQuality = std::numeric_limits<int>::max();

        for (size_t probe = 0; probe < 4; ++probe) {
            size_t idx = (base + probe) % cap;
            TTEntry& e = slots[idx];

            if (!e.used) {
                e.key = key;
                e.depthRemaining = depthRemaining;
                e.familyScore = familyScore;
                e.used = true;
                return true;
            }

            if (e.key == key) {
                if (e.depthRemaining >= depthRemaining && e.familyScore >= familyScore) {
                    return false;
                }
                e.depthRemaining = std::max(e.depthRemaining, depthRemaining);
                e.familyScore = std::max(e.familyScore, familyScore);
                return true;
            }

            int q = e.depthRemaining * 4096 + (e.familyScore / 8);
            if (q < weakestQuality) {
                weakestQuality = q;
                replaceIdx = static_cast<int>(idx);
            }
        }

        if (replaceIdx >= 0) {
            int newQ = depthRemaining * 4096 + (familyScore / 8);
            if (newQ >= weakestQuality - 64) {
                TTEntry& e = slots[static_cast<size_t>(replaceIdx)];
                e.key = key;
                e.depthRemaining = depthRemaining;
                e.familyScore = familyScore;
                e.used = true;
            }
        }

        return true;
    }

private:
    std::vector<TTEntry> slots;
};

// Phase 3.2: 動的ビーム幅
// ref の方式を参考に、depth > beamDecayStartDepth で beamHalfPeriod 深さごとに
// 半減する。高 stack 時はベースの 1.5 倍に拡張。
int CalcBeamWidthForDepth(
    int base,
    int depth,
    int currentMaxHeight,
    const BeamSearchAI::SearchTuning& tuning
) {
    int width = base;

    // 深さが一定を超えたら指数的に狭める (半減ステップ)
    if (depth > tuning.beamDecayStartDepth && tuning.beamHalfPeriod > 0) {
        int steps = (depth - tuning.beamDecayStartDepth) / tuning.beamHalfPeriod;
        width >>= steps; // 2^steps で割る
    }

    // 高 stack 時は拡張（ミスが致命的なため候補を広く見る）
    if (currentMaxHeight >= tuning.highStackWidenThreshold) {
        width = std::max(width, base + base / 2);
    }

    return std::clamp(width, tuning.minBeamWidth, tuning.maxBeamWidth);
}

// 事前計算済みの BoardStats を受け取るオーバーロード（Phase 1.3）
// 呼び出し側（BeamSearchAI::Search）で親→子に stats を使い回せるため、
// AnalyzeBoard の呼び出し回数を 1 ノードあたり 1 回に削減できる。
int EvaluateTransitionAction(
    const GameState& prev,
    const BoardStats& prevStatsIn,
    const GameState& next,
    const BoardStats& nextStatsIn,
    ClearAction action,
    MinoType lockedPiece,
    int moveCost
) {
    const EvalWeights& w = EvaluateAI::GetWeights();

    // openingTemplateAffinity は prev/next の nextIndex 依存で書き換えるため、
    // 入力を const のまま保つためにローカルコピーを作る。
    BoardStats prevStats = prevStatsIn;
    BoardStats nextStats = nextStatsIn;

    int score = EvaluateAI::EvaluateAction(next, action, lockedPiece);

    int holeDelta = prevStats.holes - nextStats.holes;
    int buriedDelta = prevStats.buriedHoleDepth - nextStats.buriedHoleDepth;
    int deepDelta = prevStats.deepHoles - nextStats.deepHoles;
    prevStats.openingTemplateAffinity = EstimateOpeningTemplateAffinity(prev, prevStats);
    nextStats.openingTemplateAffinity = EstimateOpeningTemplateAffinity(next, nextStats);
    int donationDelta = nextStats.donationCandidates - prevStats.donationCandidates;

    // Single を掘りに使った場合は積極加点、悪化Singleは減点
    if (action == ClearAction::Single) {
        if (holeDelta > 0 || buriedDelta > 0 || deepDelta > 0) {
            score += 90 + holeDelta * 40 + buriedDelta * 8 + deepDelta * 28;
        } else {
            score += std::min(0, w.lineClearSingle / 2);
        }
    }

    // ライン消去なしでも掘り改善なら少し許容
    if (action == ClearAction::None) {
        score += holeDelta * 30;
        score += buriedDelta * 6;
        score += deepDelta * 20;
    }

    // 悪化は強く罰する
    if (holeDelta < 0) score += holeDelta * 80;
    if (deepDelta < 0) score += deepDelta * 50;

    if (!prevStats.oddBlockParity && nextStats.oddBlockParity) score += w.oddBlockPenalty;
    if (!prevStats.oddHoleParity && nextStats.oddHoleParity) score += w.oddHolePenalty;

    if (donationDelta > 0) {
        score += donationDelta * w.donationBuildBonus;
    } else if (donationDelta < 0) {
        score -= (-donationDelta) * w.donationBreakPenalty;
    } else if (nextStats.donationCandidates > 0) {
        score += w.donationKeepBonus;
    }

    if (next.nextIndex <= 8) {
        int td = nextStats.openingTemplateAffinity - prevStats.openingTemplateAffinity;
        if (td > 0) {
            score += td * w.openingTemplateBonus;
        } else if (td < 0) {
            score += (-td) * w.openingMismatchPenalty;
        }
    }

    if (nextStats.maxHeight > prevStats.maxHeight + 1) {
        score -= 20 * (nextStats.maxHeight - prevStats.maxHeight);
    }

    int attack = next.CalcAttack();
    score += attack * w.attackWeight;

    if (next.btb > prev.btb && attack > 0) {
        score += w.btbBonus;
    }

    if (next.combo > prev.combo && attack > 0) {
        score += next.combo * (w.comboBonus + 8);
    }

    // 到達に重い手順を軽く抑制
    score -= moveCost * w.moveCostPenalty;

    return score;
}

BeamSearchAI::SearchTuning g_searchTuning;

} // namespace

// ============================================================================
// Board 実装
// ============================================================================
void Board::Init() {
    std::memset(line, 0, sizeof(line));
    stackHeight = -1;
}

bool Board::Collision(MinoType m, int rot, int px, int py) const {
    if (m == MinoType::None) return true;

    const PieceShape& shape = PIECE_SHAPES[static_cast<int>(m)][rot & 3];
    for (int i = 0; i < 4; ++i) {
        int cx = px + shape.cells[i].x;
        int cy = py + shape.cells[i].y;

        if (cx < 0 || cx >= WIDTH || cy < 0 || cy >= HEIGHT) {
            return true;
        }
        if (line[cy] & BitForCol(cx)) {
            return true;
        }
    }
    return false;
}

int Board::LockMino(MinoType m, int rot, int px, int py) {
    if (m == MinoType::None) return -1;

    const PieceShape& shape = PIECE_SHAPES[static_cast<int>(m)][rot & 3];

    int minY = HEIGHT;
    int maxY = -1;

    for (int i = 0; i < 4; ++i) {
        int cx = px + shape.cells[i].x;
        int cy = py + shape.cells[i].y;

        if (cx < 0 || cx >= WIDTH || cy < 0 || cy >= HEIGHT) return -1;
        if (cy >= TetrisConst::VISIBLE_HEIGHT) return -1;

        line[cy] |= BitForCol(cx);
        minY = std::min(minY, cy);
        maxY = std::max(maxY, cy);
        if (cy > stackHeight) stackHeight = cy;
    }

    int cleared = 0;
    for (int y = minY; y <= maxY; ++y) {
        if (line[y] == FULL_LINE) ++cleared;
    }
    return cleared;
}

void Board::ClearLines() {
    if (stackHeight < 0) return;

    int dst = 0;
    for (int src = 0; src <= stackHeight; ++src) {
        if (line[src] != FULL_LINE) {
            line[dst++] = line[src];
        }
    }
    for (int y = dst; y < HEIGHT; ++y) {
        line[y] = 0;
    }
    stackHeight = dst - 1;
}

void Board::UpdateStackHeight() {
    for (int y = HEIGHT - 1; y >= 0; --y) {
        if (line[y] != 0) {
            stackHeight = y;
            return;
        }
    }
    stackHeight = -1;
}

int Board::GetColumnHeights(int colHeight[WIDTH]) const {
    for (int x = 0; x < WIDTH; ++x) {
        colHeight[x] = 0;
        for (int y = std::min(stackHeight, HEIGHT - 1); y >= 0; --y) {
            if (line[y] & BitForCol(x)) {
                colHeight[x] = y + 1;
                break;
            }
        }
    }

    int garbageHeight = -1;
    for (int y = 0; y <= stackHeight; ++y) {
        if (line[y] == FULL_LINE) garbageHeight = y;
        else break;
    }
    return garbageHeight;
}

int Board::PopCount() const {
    int total = 0;
    for (int y = 0; y <= stackHeight; ++y) {
        total += PopCountFast(line[y]);
    }
    return total;
}

int Board::CalcDropDistance(MinoType m, int rot, int px, int py) const {
    int dist = 0;
    while (!Collision(m, rot, px, py - dist - 1)) {
        ++dist;
    }
    return dist;
}

Board::TSpinResult Board::JudgeTSpin(int rot, int px, int py, int lastKick) const {
    // 最後の操作が回転であること（0は回転していない）
    if (lastKick == 0) return TSpinResult::None;

    int cx = px + 1;
    int cy = py - 1;

    auto blocked = [this](int x, int y) {
        if (x < 0 || x >= WIDTH || y < 0) return true;
        if (y >= HEIGHT) return false;
        return (line[y] & BitForCol(x)) != 0;
    };

    int corners = 0;
    if (blocked(cx - 1, cy + 1)) ++corners;
    if (blocked(cx + 1, cy + 1)) ++corners;
    if (blocked(cx - 1, cy - 1)) ++corners;
    if (blocked(cx + 1, cy - 1)) ++corners;

    if (corners < 3) return TSpinResult::None;

    if (lastKick == 5) return TSpinResult::Full;

    bool frontFilled = false;
    switch (rot & 3) {
        case 0: frontFilled = blocked(cx - 1, cy + 1) && blocked(cx + 1, cy + 1); break;
        case 1: frontFilled = blocked(cx + 1, cy + 1) && blocked(cx + 1, cy - 1); break;
        case 2: frontFilled = blocked(cx - 1, cy - 1) && blocked(cx + 1, cy - 1); break;
        case 3: frontFilled = blocked(cx - 1, cy + 1) && blocked(cx - 1, cy - 1); break;
    }

    return frontFilled ? TSpinResult::Full : TSpinResult::Mini;
}

// ============================================================================
// GameState 実装
// ============================================================================
bool GameState::SpawnPiece(MinoType type) {
    current.type = type;
    current.x = TetrisConst::SPAWN_X;
    current.y = TetrisConst::SPAWN_Y;
    current.rot = 0;
    current.lastKick = 0;

    if (board.Collision(type, 0, current.x, current.y)) {
        current.y += 1;
        if (board.Collision(type, 0, current.x, current.y)) {
            return false;
        }
    }
    return true;
}

bool GameState::ApplyPlacement(const Placement& move) {
    if (move.type == MinoType::None) return false;
    if (move.usedHold) {
        if (holdUsed) return false;

        if (hold == MinoType::None) {
            if (nextIndex + 1 >= TetrisConst::NEXT_QUEUE_SIZE) return false;
            hold = current.type;
            ++nextIndex;
            current.type = next[nextIndex];
        } else {
            MinoType temp = current.type;
            current.type = hold;
            hold = temp;
        }
        holdUsed = true;
    }

    current.type = move.type;
    current.x = move.x;
    current.y = move.y;
    current.rot = move.rot;
    current.lastKick = move.lastKick;

    return LockDown();
}

bool GameState::LockDown() {
    MinoType m = current.type;
    int rot = current.rot;
    int px = current.x;

    int dropDist = board.CalcDropDistance(m, rot, px, current.y);
    int py = current.y - dropDist;

    int cleared = board.LockMino(m, rot, px, py);
    if (cleared < 0) return false;

    Board::TSpinResult tSpin = Board::TSpinResult::None;
    if (m == MinoType::T) {
        tSpin = board.JudgeTSpin(rot, px, py, current.lastKick);
    }

    bool isPc = false;
    if (cleared > 0) {
        Board tmp = board;
        tmp.ClearLines();
        tmp.UpdateStackHeight();
        isPc = (tmp.stackHeight == -1);
    }

    if (isPc) {
        lastAction = ClearAction::PerfectClear;
        ++btb;
        ++combo;
    } else if (cleared == 0) {
        lastAction = ClearAction::None;
        combo = 0;
    } else {
        ++combo;

        if (cleared >= 4) {
            lastAction = ClearAction::Quad;
            ++btb;
        } else if (tSpin == Board::TSpinResult::Full) {
            switch (cleared) {
                case 1: lastAction = ClearAction::TSpinSingle; break;
                case 2: lastAction = ClearAction::TSpinDouble; break;
                case 3: lastAction = ClearAction::TSpinTriple; break;
                default: lastAction = ClearAction::None; break;
            }
            ++btb;
        } else if (tSpin == Board::TSpinResult::Mini) {
            lastAction = (cleared > 0) ? ClearAction::TSpinMini : ClearAction::None;
            ++btb;
        } else {
            switch (cleared) {
                case 1: lastAction = ClearAction::Single; break;
                case 2: lastAction = ClearAction::Double; break;
                case 3: lastAction = ClearAction::Triple; break;
                default: lastAction = ClearAction::None; break;
            }
            btb = 0;
        }
    }

    if (cleared > 0) {
        board.ClearLines();
    }
    board.UpdateStackHeight();

    holdUsed = false;

    ++nextIndex;
    if (nextIndex < TetrisConst::NEXT_QUEUE_SIZE) {
        return SpawnPiece(next[nextIndex]);
    }
    return true;
}

int GameState::CalcAttack() const {
    int atk = 0;
    int btbBonus = (btb > 1) ? 1 : 0;

    switch (lastAction) {
        case ClearAction::None:
        case ClearAction::Single:
        case ClearAction::TSpinMini:
            break;
        case ClearAction::Double:        atk = 1; break;
        case ClearAction::Triple:        atk = 2; break;
        case ClearAction::TSpinSingle:   atk = 2; break;
        case ClearAction::Quad:          atk = 4; break;
        case ClearAction::TSpinDouble:   atk = 4; break;
        case ClearAction::TSpinTriple:   atk = 6; break;
        case ClearAction::PerfectClear:  return 10;
    }

    atk += btbBonus;

    if (combo >= 3)  atk += 1;
    if (combo >= 5)  atk += 1;
    if (combo >= 7)  atk += 1;
    if (combo >= 9)  atk += 1;
    if (combo >= 12) atk += 1;

    return atk;
}

// ============================================================================
// EvaluateAI 実装
// ============================================================================
EvalWeights EvaluateAI::weights;

// ============================================================================
// WeightProfile 実装 (Phase 3.3)
// ============================================================================
WeightProfile WeightProfile::MakeDefault() {
    WeightProfile p;

    // --- stable: 安定地形優先 (デフォルト重みをそのまま使う) ---
    p.stable = EvalWeights{};

    // --- aggressive: T-spin / 高火力寄り ---
    p.aggressive = p.stable;
    p.aggressive.tSpinDouble     = 550;   // T2 を重視
    p.aggressive.tSpinTriple     = 800;
    p.aggressive.tSlotReadyBonus = 120;
    p.aggressive.lineClearSingle = -70;   // 無駄シングルへの嫌悪を強化
    p.aggressive.nexusFactor     = 0.6;

    // --- survival: 穴掘り・高 stack 時の延命 ---
    p.survival = p.stable;
    p.survival.holePenalty       = -280;  // 穴を猛烈に嫌う
    p.survival.coverPenalty      = -60;
    p.survival.deepHolePenalty   = -80;
    p.survival.maxHeight         = -70;
    p.survival.over10            = -150;
    p.survival.over15            = -400;
    p.survival.lineClearSingle   = 10;    // 何でもいいから消す
    p.survival.lineClearDouble   = 80;
    p.survival.lineClearTriple   = 120;
    p.survival.nexusFactor       = 0.3;   // 先読み弱め (即解決優先)

    // --- opener: PC 狙い + 低 stack ---
    p.opener = p.stable;
    p.opener.perfectClear          = 2500;
    p.opener.openingTemplateBonus  = 150;
    p.opener.openingMismatchPenalty = -80;
    p.opener.wellBonus             = 10;   // 開幕は井戸を抑えめに
    p.opener.s4wBonus              = 0;    // 開幕でも 4-wide 誘導より平積み安定を優先

    // aggressive / survival も stable デフォ変更で一部影響を受けるため必要な値は明示しておく
    p.aggressive.bumpiness = -8;   // 攻撃時は平積み志向を緩めて火力配置を優先
    p.aggressive.wellBonus = 25;
    p.aggressive.wellDepth = 15;

    return p;
}

WeightProfileID WeightProfile::SelectID(const BoardStats& stats) {
    // 高 stack ≥ 12 → 延命
    if (stats.maxHeight >= 12) return WeightProfileID::Survival;
    // 開幕: 非常に低 stack かつピース数が少ない (filledCells < 24 ≈ 6 ピース)
    if (stats.maxHeight < 5 && stats.filledCells < 24) return WeightProfileID::Opener;
    // 攻撃: 穴なし + T-slot 候補あり + 中盤以降の高さ
    if (stats.holes == 0 && stats.tSlotCandidates > 0
        && stats.maxHeight >= 4 && stats.maxHeight < 12) {
        return WeightProfileID::Aggressive;
    }
    // それ以外 → 安定
    return WeightProfileID::Stable;
}

const EvalWeights& WeightProfile::Select(
    const WeightProfile& profile,
    const BoardStats& stats)
{
    switch (SelectID(stats)) {
        case WeightProfileID::Survival:   return profile.survival;
        case WeightProfileID::Opener:     return profile.opener;
        case WeightProfileID::Aggressive: return profile.aggressive;
        case WeightProfileID::Stable:
        default:                          return profile.stable;
    }
}

void EvaluateAI::SetWeights(const EvalWeights& w) {
    weights = w;
}

const EvalWeights& EvaluateAI::GetWeights() {
    return weights;
}

int EvaluateAI::EvaluateBoard(const GameState& state) {
    BoardStats st = AnalyzeBoard(state.board);
    return EvaluateBoard(state, st);
}

int EvaluateAI::EvaluateBoard(const GameState& state, const BoardStats& statsIn) {
    const EvalWeights& w = weights;
    // openingTemplateAffinity だけローカルで上書きするためコピー
    BoardStats st = statsIn;

    int score = 0;

    // 高さ
    score += st.maxHeight * w.maxHeight;
    if (st.maxHeight > 10) score += (st.maxHeight - 10) * w.over10;
    if (st.maxHeight > 15) score += (st.maxHeight - 15) * w.over15;

    // 基本地形
    score += st.bumpiness * w.bumpiness;
    score += st.holes * w.holePenalty;
    score += st.buriedHoleDepth * w.buriedHolePenalty;
    score += st.coverCount * w.coverPenalty;
    score += st.roofCount * w.roofPenalty;

    // 掘りしやすさ
    score += st.diggableHoles * w.digAccessBonus;
    score += st.deepHoles * w.deepHolePenalty;

    // パリティ
    score += st.parityImbalance * w.parityPenalty;
    score += st.holeParityImbalance * (w.parityPenalty * 2);
    if (st.oddBlockParity) score += w.oddBlockPenalty;
    if (st.oddHoleParity) score += w.oddHolePenalty;

    // T-slot 準備
    score += st.tSlotCandidates * w.tSlotReadyBonus;

    // donation候補
    score += st.donationCandidates * (w.donationKeepBonus / 2);

    // 開幕テンプレ適合
    st.openingTemplateAffinity = EstimateOpeningTemplateAffinity(state, st);
    if (state.nextIndex <= 8) {
        score += st.openingTemplateAffinity * w.openingTemplateBonus;
        if (st.openingTemplateAffinity == 0) score += w.openingMismatchPenalty;
    }

    // 井戸品質
    if (st.wellDepth >= 2) {
        score += w.wellBonus;
        score += std::min(st.wellDepth, 6) * w.wellDepth;
        score += st.wellShoulderDelta * w.wellRoughPenalty;
        score += st.wellSurfaceHoles * w.wellRoughPenalty;
    }

    // リソース
    score += std::min(st.filledCells, 90) * w.resource;

    // Phase 3.4: S4W ボーナス
    if (st.s4wColumn >= 0) score += w.s4wBonus;

    // Phase 3.4: PC 近接ボーナス
    if (st.pcDistance == 1) score += w.pcNearBonus;

    // リソース保持
    if (state.hold == MinoType::I) score += w.holdI;
    if (state.hold == MinoType::T) score += w.holdT;

    // 継続性
    if (state.btb > 0) score += w.btbBonus;

    return score;
}

int EvaluateAI::EvaluateAction(const GameState& state, ClearAction action, MinoType lockedPiece) {
    int score = 0;

    switch (action) {
        case ClearAction::None:
            if (lockedPiece == MinoType::I) score += weights.wasteI;
            if (lockedPiece == MinoType::T) score += weights.wasteT;
            break;

        // Singleは transition 側で「掘りSingle」かどうかを判定
        case ClearAction::Single:      score += 0; break;
        case ClearAction::Double:      score += weights.lineClearDouble; break;
        case ClearAction::Triple:      score += weights.lineClearTriple; break;
        case ClearAction::Quad:        score += weights.lineClearQuad; break;
        case ClearAction::TSpinSingle: score += weights.tSpinSingle; break;
        case ClearAction::TSpinDouble: score += weights.tSpinDouble; break;
        case ClearAction::TSpinTriple: score += weights.tSpinTriple; break;
        case ClearAction::TSpinMini:   score += weights.lineClearSingle / 2; break;
        case ClearAction::PerfectClear:score += weights.perfectClear; break;
    }

    if (state.btb > 1) {
        switch (action) {
            case ClearAction::Quad:
            case ClearAction::TSpinSingle:
            case ClearAction::TSpinDouble:
            case ClearAction::TSpinTriple:
                score += weights.btbBonus;
                break;
            default:
                break;
        }
    }

    if (state.combo > 1 && action != ClearAction::None) {
        score += state.combo * weights.comboBonus;
    }

    return score;
}

int EvaluateAI::Evaluate(const GameState& state, ClearAction action, MinoType lockedPiece) {
    int boardScore = EvaluateBoard(state);
    int actionScore = EvaluateAction(state, action, lockedPiece);
    return actionScore + static_cast<int>(boardScore * weights.nexusFactor);
}

// ============================================================================
// ExpandAI 実装（到達可能状態BFS）
// ============================================================================
int ExpandAI::EnumeratePlacements(
    const Board& board,
    MinoType type,
    bool usedHold,
    int startX,
    int startY,
    int startRot,
    Placement outPlacements[],
    int startIndex,
    int maxPlacements
) {
    return EnumerateReachablePlacements(
        board, type, usedHold, startX, startY, startRot,
        outPlacements, startIndex, maxPlacements);
}

int ExpandAI::ExpandPlacements(
    const GameState& state,
    Placement outPlacements[],
    int maxPlacements
) {
    int count = 0;

    count = EnumeratePlacements(
        state.board,
        state.current.type,
        false,
        state.current.x,
        state.current.y,
        state.current.rot,
        outPlacements,
        count,
        maxPlacements
    );

    if (!state.holdUsed) {
        MinoType holdType = MinoType::None;
        if (state.hold != MinoType::None) {
            holdType = state.hold;
        } else if (state.nextIndex + 1 < TetrisConst::NEXT_QUEUE_SIZE) {
            holdType = state.next[state.nextIndex + 1];
        }

        if (holdType != MinoType::None && holdType != state.current.type) {
            count = EnumeratePlacements(
                state.board,
                holdType,
                true,
                TetrisConst::SPAWN_X,
                TetrisConst::SPAWN_Y,
                0,
                outPlacements,
                count,
                maxPlacements
            );
        }
    }

    return count;
}

// ============================================================================
// BeamSearchAI 実装（反復深化 + 動的ビーム + TT）
// ============================================================================
void BeamSearchAI::SetTuning(const SearchTuning& tuning) {
    g_searchTuning = tuning;
    g_searchTuning.minBeamWidth = std::max(8, g_searchTuning.minBeamWidth);
    g_searchTuning.beamDecayStartDepth = std::max(1, g_searchTuning.beamDecayStartDepth);
    g_searchTuning.beamHalfPeriod = std::max(1, g_searchTuning.beamHalfPeriod);
    g_searchTuning.highStackWidenThreshold = std::max(8, g_searchTuning.highStackWidenThreshold);
    g_searchTuning.transpositionMaxEntries = std::max(1000, g_searchTuning.transpositionMaxEntries);
}

void BeamSearchAI::SetHandling(const HandlingConfig& handling) {
    double fr = (handling.frameRate > 1.0) ? handling.frameRate : 60.0;
    g_handling.dasMs = FramesToMs(std::max(0.5, handling.dasFrames), fr);
    g_handling.arrMs = FramesToMs(std::max(0.5, handling.arrFrames), fr);
    g_handling.dcdMs = FramesToMs(std::max(0.5, handling.dcdFrames), fr);

    double sdf = std::max(1.0, handling.sdfFactor);
    double softMs = (1000.0 / fr) / sdf;
    g_handling.softDropStepMs = std::max(1, static_cast<int>(std::lround(softMs)));
}

BeamSearchAI::SearchResult BeamSearchAI::Search(
    const GameState& state,
    int beamWidth,
    int maxDepth,
    double timeLimitMs
) {
    using Clock = std::chrono::high_resolution_clock;
    auto start = Clock::now();

    SearchResult result;
    result.gameOver = false;

    const EvalWeights& w = EvaluateAI::GetWeights();

    // Phase 3.2: beamWidth のデフォルトを SearchTuning::baseBeamWidth から取る
    if (beamWidth == TetrisConst::BEAM_WIDTH) {
        beamWidth = g_searchTuning.baseBeamWidth;
    }
    beamWidth = std::max(8, beamWidth);
    maxDepth = std::max(1, maxDepth);

    std::vector<Placement> placementBuf(std::max(beamWidth * 6, TetrisConst::MAX_CHILDREN * 8));

    std::vector<SearchNode> currentBeam;
    std::vector<SearchNode> nextBeam;

    TranspositionTable transposition;
    transposition.Reset(g_searchTuning.transpositionMaxEntries);

    auto isTimeout = [&]() {
        auto now = Clock::now();
        double elapsed = std::chrono::duration<double, std::milli>(now - start).count();
        return elapsed >= timeLimitMs;
    };

    // 信頼度: 見える NEXT を超える深さでは 0.9^k で減衰。
    // 見えないキュー（バッグ推定）で探索が進むほど、そこからの加算の重みを下げる。
    // depth=1..visibleNext+2 は trust=1.0（フルに信頼）、それ以降は指数減衰。
    const int visibleNext = TetrisConst::MAX_NEXT; // 5
    auto trustRateAt = [visibleNext](int depth) -> double {
        if (depth <= visibleNext + 2) return 1.0;
        double k = static_cast<double>(depth - (visibleNext + 2));
        return std::pow(0.9, k);
    };

    auto pruneBeam = [&](std::vector<SearchNode>& beam, int width) {
        if (beam.empty()) return;
        width = std::max(1, width);

        auto cmp = [](const SearchNode& a, const SearchNode& b) {
            return a.score > b.score;
        };

        if (static_cast<int>(beam.size()) > width) {
            std::partial_sort(beam.begin(), beam.begin() + width, beam.end(), cmp);
            beam.resize(width);
        } else {
            std::sort(beam.begin(), beam.end(), cmp);
        }
    };

    bool hasBest = false;
    SearchNode bestNode;

    auto considerBest = [&](const SearchNode& node) {
        if (!hasBest || node.score > bestNode.score) {
            bestNode = node;
            hasBest = true;
        }
    };

    // ---- depth 1 ----
    int numPlacements = ExpandAI::ExpandPlacements(state, placementBuf.data(), static_cast<int>(placementBuf.size()));
    result.nodesExplored += numPlacements;

    if (numPlacements == 0) {
        result.gameOver = true;
        result.elapsedMs = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
        return result;
    }

    // ルート（=親）の BoardStats を 1 回だけ計算してキャッシュ
    BoardStats rootStats = AnalyzeBoard(state.board);

    // Phase 3.3: ルートノードの盤面状態に基づいて重みプロファイルを選択。
    // 探索中はこの重みを固定して振動を避ける。
    static const WeightProfile defaultProfile = WeightProfile::MakeDefault();
    result.profile = WeightProfile::SelectID(rootStats);
    const EvalWeights& selectedWeights = WeightProfile::Select(defaultProfile, rootStats);
    EvaluateAI::SetWeights(selectedWeights);

    for (int i = 0; i < numPlacements; ++i) {
        if (isTimeout()) break;

        const Placement& pl = placementBuf[i];
        GameState nextState;
        MinoType locked = MinoType::None;

        if (!ApplyPlacement(state, pl, nextState, locked)) continue;

        // 子ノード BoardStats を 1 回だけ計算して使い回す
        BoardStats nextStats = AnalyzeBoard(nextState.board);

        int boardScore = EvaluateAI::EvaluateBoard(nextState, nextStats);
        int transitionScore = EvaluateTransitionAction(
            state, rootStats,
            nextState, nextStats,
            nextState.lastAction,
            locked,
            pl.pathCost
        );

        // 統一された familyScore 伝播: parent(=0) + delta * trust(depth=1)
        double trust = trustRateAt(1);
        int delta = transitionScore
                  + static_cast<int>(boardScore * w.nexusFactor);
        int family = static_cast<int>(delta * trust);
        int total = family;

        if (!transposition.Pass(nextState, maxDepth - 1, family, g_searchTuning)) {
            continue;
        }

        SearchNode node;
        node.state = nextState;
        node.stats = nextStats;
        node.score = total;
        node.familyScore = family;
        node.depth = 1;
        node.moveCost = pl.pathCost;
        node.firstMove = pl;

        currentBeam.push_back(node);
        considerBest(node);
    }

    if (currentBeam.empty()) {
        result.gameOver = true;
        result.elapsedMs = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
        return result;
    }

    pruneBeam(currentBeam, beamWidth);
    result.depthReached = 1;

    // ---- depth 2..maxDepth (Phase 5.1: 並列展開) ----
    const int numThreads = std::max(1, static_cast<int>(std::thread::hardware_concurrency()));

    for (int depth = 2; depth <= maxDepth; ++depth) {
        if (isTimeout()) break;

        nextBeam.clear();

        int currentMaxHeight = -1;
        for (const SearchNode& n : currentBeam) {
            currentMaxHeight = std::max(currentMaxHeight, n.state.board.stackHeight + 1);
        }

        // Phase 3.2: 時間余裕があればビーム幅を拡張
        int effectiveBase = beamWidth;
        {
            auto now = Clock::now();
            double elapsed = std::chrono::duration<double, std::milli>(now - start).count();
            double ratio = elapsed / timeLimitMs;
            if (ratio < 0.5) {
                effectiveBase = std::min(
                    static_cast<int>(beamWidth * g_searchTuning.widthBoostFactor),
                    g_searchTuning.maxBeamWidth);
            }
        }

        int widthThisDepth = CalcBeamWidthForDepth(effectiveBase, depth, currentMaxHeight, g_searchTuning);

        // 親ノードが少数 or スレッド 1 本の場合は並列化のオーバーヘッドを避ける
        int beamSize = static_cast<int>(currentBeam.size());
        int actualThreads = std::min(numThreads, std::max(1, beamSize / 2));

        if (actualThreads <= 1) {
            // --- シングルスレッド (従来同等) ---
            for (int bi = 0; bi < beamSize; ++bi) {
                if (isTimeout()) break;

                const SearchNode& parent = currentBeam[bi];

                int np = ExpandAI::ExpandPlacements(parent.state, placementBuf.data(), static_cast<int>(placementBuf.size()));
                result.nodesExplored += np;

                for (int i = 0; i < np; ++i) {
                    if (isTimeout()) break;

                    const Placement& pl = placementBuf[i];
                    GameState nextState;
                    MinoType locked = MinoType::None;

                    if (!ApplyPlacement(parent.state, pl, nextState, locked)) continue;

                    BoardStats nextStats = AnalyzeBoard(nextState.board);

                    int boardScore = EvaluateAI::EvaluateBoard(nextState, nextStats);
                    int transitionScore = EvaluateTransitionAction(
                        parent.state, parent.stats,
                        nextState, nextStats,
                        nextState.lastAction,
                        locked,
                        pl.pathCost
                    );

                    double trust = trustRateAt(depth);
                    int delta = transitionScore
                              + static_cast<int>(boardScore * w.nexusFactor);
                    int family = parent.familyScore + static_cast<int>(delta * trust);
                    int total = family;

                    int depthRemaining = maxDepth - depth;
                    if (!transposition.Pass(nextState, depthRemaining, family, g_searchTuning)) {
                        continue;
                    }

                    SearchNode node;
                    node.state = nextState;
                    node.stats = nextStats;
                    node.score = total;
                    node.familyScore = family;
                    node.depth = depth;
                    node.moveCost = parent.moveCost + pl.pathCost;
                    node.firstMove = parent.firstMove;

                    nextBeam.push_back(node);
                    considerBest(node);
                }
            }
        } else {
            // --- マルチスレッド (Phase 5.1) ---
            // 各スレッドが独立して子ノードを生成し、後でマージする。
            // 評価関数・ExpandPlacements は read-only なのでロック不要。
            // TranspositionTable はマージ後にシングルスレッドでフィルタする。
            struct ThreadResult {
                std::vector<SearchNode> children;
                int nodesExplored = 0;
            };
            std::vector<ThreadResult> perThread(actualThreads);

            int chunk = (beamSize + actualThreads - 1) / actualThreads;
            std::vector<std::thread> workers;
            workers.reserve(actualThreads);

            std::atomic<bool> timeoutFlag{false};

            for (int t = 0; t < actualThreads; ++t) {
                int tStart = t * chunk;
                int tEnd = std::min(tStart + chunk, beamSize);
                if (tStart >= tEnd) continue;

                workers.emplace_back([&, t, tStart, tEnd, depth]() {
                    ThreadResult& tr = perThread[t];
                    // スレッドローカルな配置バッファ
                    std::vector<Placement> localBuf(std::max(beamWidth * 6, TetrisConst::MAX_CHILDREN * 8));

                    for (int bi = tStart; bi < tEnd; ++bi) {
                        if (timeoutFlag.load(std::memory_order_relaxed)) break;

                        const SearchNode& parent = currentBeam[bi];

                        int np = ExpandAI::ExpandPlacements(
                            parent.state, localBuf.data(), static_cast<int>(localBuf.size()));
                        tr.nodesExplored += np;

                        for (int i = 0; i < np; ++i) {
                            const Placement& pl = localBuf[i];
                            GameState nextState;
                            MinoType locked = MinoType::None;

                            if (!ApplyPlacement(parent.state, pl, nextState, locked)) continue;

                            BoardStats nextStats = AnalyzeBoard(nextState.board);

                            int boardScore = EvaluateAI::EvaluateBoard(nextState, nextStats);
                            int transitionScore = EvaluateTransitionAction(
                                parent.state, parent.stats,
                                nextState, nextStats,
                                nextState.lastAction,
                                locked,
                                pl.pathCost
                            );

                            double trust = trustRateAt(depth);
                            int delta = transitionScore
                                      + static_cast<int>(boardScore * w.nexusFactor);
                            int family = parent.familyScore + static_cast<int>(delta * trust);

                            SearchNode node;
                            node.state = nextState;
                            node.stats = nextStats;
                            node.score = family;
                            node.familyScore = family;
                            node.depth = depth;
                            node.moveCost = parent.moveCost + pl.pathCost;
                            node.firstMove = parent.firstMove;

                            tr.children.push_back(std::move(node));
                        }
                    }
                });
            }

            // タイムアウト検出: 全スレッド完了を待ちつつ、超過したら flag で通知
            for (auto& w : workers) {
                w.join();
            }
            if (isTimeout()) timeoutFlag.store(true, std::memory_order_relaxed);

            // マージ + TT フィルタ (シングルスレッド)
            for (int t = 0; t < actualThreads; ++t) {
                result.nodesExplored += perThread[t].nodesExplored;
                for (auto& node : perThread[t].children) {
                    int depthRemaining = maxDepth - depth;
                    if (!transposition.Pass(node.state, depthRemaining, node.familyScore, g_searchTuning)) {
                        continue;
                    }
                    nextBeam.push_back(std::move(node));
                    considerBest(nextBeam.back());
                }
            }
        }

        if (nextBeam.empty()) break;

        pruneBeam(nextBeam, widthThisDepth);
        currentBeam = std::move(nextBeam);
        result.depthReached = depth;

        if (!g_searchTuning.enableIterativeDeepening) {
            break;
        }
    }

    if (!currentBeam.empty()) {
        // 浅いノードは盤面評価の累積が少なく高く見えやすい。
        // 最後に完了した深さのビームから選ぶことで、実際の先読み結果を返す。
        pruneBeam(currentBeam, static_cast<int>(currentBeam.size()));
        const SearchNode& chosen = currentBeam.front();
        result.bestMove = chosen.firstMove;
        result.score = chosen.score;
        result.gameOver = false;
    } else if (hasBest) {
        result.bestMove = bestNode.firstMove;
        result.score = bestNode.score;
        result.gameOver = false;
    } else {
        result.gameOver = true;
    }

    result.elapsedMs = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
    return result;
}

// ============================================================================
// ユーティリティ
// ============================================================================
namespace TetrisUtil {

const char* MinoName(MinoType type) {
    switch (type) {
        case MinoType::I: return "I";
        case MinoType::J: return "J";
        case MinoType::L: return "L";
        case MinoType::O: return "O";
        case MinoType::T: return "T";
        case MinoType::S: return "S";
        case MinoType::Z: return "Z";
        default:          return "?";
    }
}

const char* ActionName(ClearAction act) {
    switch (act) {
        case ClearAction::None:          return "None";
        case ClearAction::Single:        return "Single";
        case ClearAction::Double:        return "Double";
        case ClearAction::Triple:        return "Triple";
        case ClearAction::Quad:          return "TETRIS";
        case ClearAction::TSpinSingle:   return "T-Spin Single";
        case ClearAction::TSpinDouble:   return "T-Spin Double";
        case ClearAction::TSpinTriple:   return "T-Spin Triple";
        case ClearAction::TSpinMini:     return "T-Spin Mini";
        case ClearAction::PerfectClear:  return "Perfect Clear";
    }
    return "Unknown";
}

void PrintBoard(const Board& board, int highlightRow) {
    std::cout << "  +--------------------+" << std::endl;
    for (int y = TetrisConst::VISIBLE_HEIGHT - 1; y >= 0; --y) {
        std::cout << (y < 10 ? " " : "") << y << "|";
        for (int x = 0; x < Board::WIDTH; ++x) {
            if (board.line[y] & BitForCol(x)) {
                std::cout << "[]";
            } else {
                std::cout << " .";
            }
        }
        std::cout << "|" << (y == highlightRow ? " <--" : "") << std::endl;
    }
    std::cout << "  +--------------------+" << std::endl;
    std::cout << "   0 1 2 3 4 5 6 7 8 9" << std::endl;
}

void PrintGameInfo(const GameState& state) {
    std::cout << "=== Game Info ===" << std::endl;
    std::cout << "Current: " << MinoName(state.current.type)
              << " at (" << state.current.x << "," << state.current.y
              << ") rot=" << state.current.rot << std::endl;
    std::cout << "Hold: " << MinoName(state.hold) << std::endl;
    std::cout << "Next: ";
    for (int i = state.nextIndex + 1; i < std::min(state.nextIndex + 6, TetrisConst::NEXT_QUEUE_SIZE); ++i) {
        std::cout << MinoName(state.next[i]) << " ";
    }
    std::cout << std::endl;
    std::cout << "Combo: " << state.combo << "  BtB: " << state.btb << std::endl;
    std::cout << "Stack Height: " << state.board.stackHeight + 1 << std::endl;
}

} // namespace TetrisUtil
