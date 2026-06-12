// ============================================================================
// plan_test.cpp — PlanKeySequence(キー列生成BFS) の到達成否を実測する検証ハーネス
// integrated_main.cpp の PlanKeySequence / FindInputPath ロジックを移植し、
// AI が選んだ bestMove に対して「経路が見つかるか」を自己対戦で計測する。
// ============================================================================
#include "TetrisAI.h"
#include <iostream>
#include <random>
#include <deque>
#include <unordered_map>
#include <vector>
#include <algorithm>

// ---- integrated_main.cpp からの移植 (Win32 非依存部分のみ) ----
enum class LocalKey { Left, Right, SoftDrop, HardDrop, RotLeft, RotRight, Rot180, Hold };

struct PlanState { int x, y, rot, lastKick; };
struct PrevStep { std::uint64_t parent = 0; int action = -1; };

static std::uint64_t EncodePlanState(const PlanState& s) {
    std::uint64_t x = static_cast<std::uint64_t>(s.x + 8) & 0x3f;
    std::uint64_t y = static_cast<std::uint64_t>(s.y + 8) & 0x3f;
    std::uint64_t r = static_cast<std::uint64_t>(s.rot) & 0x3;
    std::uint64_t k = static_cast<std::uint64_t>(s.lastKick) & 0x7;
    return x | (y << 6) | (r << 12) | (k << 14);
}

static bool TryRotateWithSRS(const Board& board, MinoType type, const PlanState& in,
                             bool clockwise, PlanState& out) {
    out = in;
    out.rot = (in.rot + (clockwise ? 1 : 3)) & 3;
    if (!board.Collision(type, out.rot, in.x, in.y)) {
        out.x = in.x; out.y = in.y; out.lastKick = 1; return true;
    }
    if (type == MinoType::O) return false;
    int idx = static_cast<int>(type);
    const KickData& table = clockwise ? SRS_KICK_A[idx][in.rot] : SRS_KICK_B[idx][in.rot];
    for (int i = 0; i < 4; ++i) {
        int nx = in.x + table.offsets[i].x;
        int ny = in.y + table.offsets[i].y;
        if (!board.Collision(type, out.rot, nx, ny)) {
            out.x = nx; out.y = ny; out.lastKick = i + 2; return true;
        }
    }
    return false;
}

static bool MatchesPlacementAfterHardDrop(const Board& board, MinoType piece,
                                          const PlanState& s, const Placement& move) {
    if (s.x != move.x || s.rot != (move.rot & 3)) return false;
    int landingY = s.y - board.CalcDropDistance(piece, s.rot, s.x, s.y);
    return landingY == move.y;
}
static bool MatchesPlacementExact(const PlanState& s, const Placement& move) {
    return s.x == move.x && s.y == move.y && s.rot == (move.rot & 3);
}

static bool FindInputPath(const Board& board, MinoType piece, const PlanState& start,
                          const Placement& move, bool allowSoftDrop, std::vector<LocalKey>& outKeys) {
    outKeys.clear();
    std::deque<PlanState> q;
    std::unordered_map<std::uint64_t, PrevStep> prev;
    std::uint64_t rootKey = EncodePlanState(start);
    prev[rootKey] = PrevStep{rootKey, -1};
    q.push_back(start);
    std::uint64_t foundKey = 0; bool found = false;
    while (!q.empty()) {
        PlanState cur = q.front(); q.pop_front();
        bool reached = allowSoftDrop ? MatchesPlacementExact(cur, move)
                                     : MatchesPlacementAfterHardDrop(board, piece, cur, move);
        if (reached) { found = true; foundKey = EncodePlanState(cur); break; }
        int actionCount = allowSoftDrop ? 5 : 4;
        for (int action = 0; action < actionCount; ++action) {
            PlanState nx = cur; bool ok = false;
            if (action == 0) { nx.x = cur.x - 1; nx.lastKick = 0; ok = !board.Collision(piece, nx.rot, nx.x, nx.y); }
            else if (action == 1) { nx.x = cur.x + 1; nx.lastKick = 0; ok = !board.Collision(piece, nx.rot, nx.x, nx.y); }
            else if (action == 2) { ok = TryRotateWithSRS(board, piece, cur, false, nx); }
            else if (action == 3) { ok = TryRotateWithSRS(board, piece, cur, true, nx); }
            else if (action == 4) { nx.y = cur.y - 1; nx.lastKick = 0; ok = !board.Collision(piece, nx.rot, nx.x, nx.y); }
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
        if (a == 0) outKeys.push_back(LocalKey::Left);
        else if (a == 1) outKeys.push_back(LocalKey::Right);
        else if (a == 2) outKeys.push_back(LocalKey::RotLeft);
        else if (a == 3) outKeys.push_back(LocalKey::RotRight);
        else if (a == 4) outKeys.push_back(LocalKey::SoftDrop);
    }
    outKeys.push_back(LocalKey::HardDrop);
    return true;
}

static bool PlanKeySequence(const GameState& state, const Placement& move, std::vector<LocalKey>& outKeys) {
    outKeys.clear();
    if (move.type == MinoType::None) return false;
    Board board = state.board;
    MinoType piece = move.type;
    PlanState start{0,0,0,0};
    if (move.usedHold) start = {TetrisConst::SPAWN_X, TetrisConst::SPAWN_Y, 0, 0};
    else start = {state.current.x, state.current.y, state.current.rot & 3, 0};
    if (board.Collision(piece, start.rot, start.x, start.y)) {
        if (!board.Collision(piece, start.rot, start.x, start.y + 1)) ++start.y;
        else return false;
    }
    std::vector<LocalKey> movement;
    bool found = FindInputPath(board, piece, start, move, false, movement)
              || FindInputPath(board, piece, start, move, true, movement);
    if (!found) return false;
    if (move.usedHold) outKeys.push_back(LocalKey::Hold);
    outKeys.insert(outKeys.end(), movement.begin(), movement.end());
    return true;
}

// ---- bag randomizer ----
class Bag {
public:
    explicit Bag(unsigned s=42):rng(s),idx(7){}
    MinoType Next(){ if(idx>=7){for(int i=0;i<7;++i)bag[i]=(MinoType)i;
        for(int i=6;i>0;--i){std::uniform_int_distribution<int>d(0,i);std::swap(bag[i],bag[d(rng)]);}idx=0;}
        return bag[idx++]; }
private: std::mt19937 rng; MinoType bag[7]; int idx;
};

int main() {
    BeamSearchAI::SearchTuning tuning;
    tuning.enableIterativeDeepening = true;
    BeamSearchAI::SetTuning(tuning);
    BeamSearchAI::SetHandling(HandlingConfig{});
    EvaluateAI::SetWeights(EvalWeights{});

    Bag bag;
    GameState st;
    st.board.Init();
    for (int i = 0; i < TetrisConst::NEXT_QUEUE_SIZE; ++i) st.next[i] = bag.Next();
    st.nextIndex = 0;
    st.current.type = st.next[0];
    st.SpawnPiece(st.current.type);

    int totalMoves = 0, planOK = 0, planFail = 0;
    int xHistogram[10] = {0};

    for (int turn = 0; turn < 60; ++turn) {
        auto res = BeamSearchAI::Search(st, 200, 8, 150.0);
        if (res.gameOver || res.bestMove.type == MinoType::None) {
            std::cout << "Game over at turn " << turn << "\n"; break;
        }
        const Placement& mv = res.bestMove;
        ++totalMoves;

        std::vector<LocalKey> keys;
        bool ok = PlanKeySequence(st, mv, keys);
        if (ok) {
            ++planOK;
            // 最終的に置かれるx位置を記録
            if (mv.x >= 0 && mv.x < 10) xHistogram[mv.x]++;
        } else {
            ++planFail;
            std::cout << "  [PLAN FAIL] turn=" << turn
                      << " piece=" << TetrisUtil::MinoName(mv.type)
                      << " target x=" << mv.x << " y=" << mv.y
                      << " rot=" << mv.rot << " kick=" << mv.lastKick
                      << (mv.usedHold ? " HOLD" : "")
                      << " curX=" << st.current.x << "\n";
        }

        // 実際に適用（AIの内部状態を進める）
        // next キューを補充
        if (st.nextIndex + 6 >= TetrisConst::NEXT_QUEUE_SIZE) {
            // shift not needed for test scale (28 queue, 60 turns) -> refill ahead
        }
        // ensure queue has upcoming pieces
        for (int i = st.nextIndex + 1; i < TetrisConst::NEXT_QUEUE_SIZE; ++i) {
            if (st.next[i] == MinoType::None) st.next[i] = bag.Next();
        }
        st.ApplyPlacement(mv);
        // queue 末尾補充
        for (int i = 0; i < TetrisConst::NEXT_QUEUE_SIZE; ++i)
            if (st.next[i] == MinoType::None) st.next[i] = bag.Next();
    }

    std::cout << "\n===== PlanKeySequence reachability =====\n";
    std::cout << "total moves : " << totalMoves << "\n";
    std::cout << "plan OK     : " << planOK << "\n";
    std::cout << "plan FAIL   : " << planFail << "  ("
              << (totalMoves ? (100.0*planFail/totalMoves) : 0) << "%)\n";
    std::cout << "x-distribution of planned placements:\n";
    for (int x = 0; x < 10; ++x) std::cout << "  col" << x << ": " << xHistogram[x] << "\n";
    return 0;
}
