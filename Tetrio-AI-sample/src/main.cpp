// ============================================================================
// main.cpp — テトリスAI デモ + 自己テスト
// ============================================================================

#include "TetrisAI.h"

#include <iostream>
#include <random>
#include <iomanip>
#include <string>
#include <vector>

class BagRandomizer {
public:
    explicit BagRandomizer(unsigned int seed = 42) : rng(seed), bagIndex(7) {}

    MinoType Next() {
        if (bagIndex >= 7) {
            for (int i = 0; i < 7; ++i) {
                bag[i] = static_cast<MinoType>(i);
            }
            for (int i = 6; i > 0; --i) {
                std::uniform_int_distribution<int> dist(0, i);
                int j = dist(rng);
                std::swap(bag[i], bag[j]);
            }
            bagIndex = 0;
        }
        return bag[bagIndex++];
    }

private:
    std::mt19937 rng;
    MinoType bag[7];
    int bagIndex;
};

static void ApplyStrongSearchPreset() {
    BeamSearchAI::SearchTuning tuning;
    tuning.enableIterativeDeepening = true;
    tuning.enableTransposition = true;
    tuning.minBeamWidth = 96;
    tuning.beamDecayStartDepth = 9;
    tuning.beamHalfPeriod = 5;
    tuning.highStackWidenThreshold = 13;
    tuning.transpositionMaxEntries = 260000;
    BeamSearchAI::SetTuning(tuning);

    HandlingConfig handling;
    BeamSearchAI::SetHandling(handling);

    EvalWeights weights;
    // 対戦寄り調整（掘りsingleの余地は transition 側で判定）
    weights.lineClearSingle = -20;
    weights.lineClearQuad = 340;
    weights.tSpinSingle = 220;
    weights.tSpinDouble = 520;
    weights.tSpinTriple = 760;
    weights.btbBonus = 100;
    weights.comboBonus = 24;
    weights.attackWeight = 120;
    weights.tSlotReadyBonus = 90;
    weights.digAccessBonus = 28;
    weights.deepHolePenalty = -52;
    EvaluateAI::SetWeights(weights);
}

static int Bit(int x) {
    return 1 << (Board::WIDTH - 1 - x);
}

static int CountHoles(const Board& board) {
    int holes = 0;
    int colHeight[Board::WIDTH];
    board.GetColumnHeights(colHeight);

    for (int x = 0; x < Board::WIDTH; ++x) {
        bool seenBlock = false;
        for (int y = colHeight[x] - 1; y >= 0; --y) {
            bool filled = (board.line[y] & Bit(x)) != 0;
            if (filled) {
                seenBlock = true;
            } else if (seenBlock) {
                ++holes;
            }
        }
    }
    return holes;
}

static bool ApplyMoveForTest(const GameState& src, const Placement& move, GameState& out) {
    out = src;
    return out.ApplyPlacement(move);
}

static bool TestReachableKickPlacement() {
    GameState state{};
    state.board.Init();
    state.hold = MinoType::None;
    state.holdUsed = false;
    state.combo = 0;
    state.btb = 0;
    state.nextIndex = 0;
    for (int i = 0; i < TetrisConst::NEXT_QUEUE_SIZE; ++i) {
        state.next[i] = static_cast<MinoType>(i % 7);
    }

    // 左壁近傍で回転キックが起きやすい地形
    state.board.line[0] = Bit(0) | Bit(1) | Bit(2);
    state.board.line[1] = Bit(0);
    state.board.UpdateStackHeight();

    state.SpawnPiece(MinoType::T);

    std::vector<Placement> placements(512);
    int count = ExpandAI::ExpandPlacements(state, placements.data(), static_cast<int>(placements.size()));
    if (count <= 0) return false;

    for (int i = 0; i < count; ++i) {
        if (placements[i].type == MinoType::T && placements[i].lastKick >= 2) {
            return true;
        }
    }

    return false;
}

static bool TestTSpinDoubleJudgement() {
    Board board;
    board.Init();

    // TSD定番形の簡易盤面（row=0が最下段）
    board.line[0] = Board::FULL_LINE & ~(Bit(4));
    board.line[1] = Board::FULL_LINE & ~(Bit(4) | Bit(5));
    board.line[2] = Bit(3) | Bit(5);
    board.UpdateStackHeight();

    int cleared = board.LockMino(MinoType::T, 1, 3, 2);
    if (cleared != 2) return false;

    auto tspin = board.JudgeTSpin(1, 3, 2, 5);
    bool ok = (cleared == 2 && tspin == Board::TSpinResult::Full);
    if (!ok) {
        std::cout << "[debug] TSpin test cleared=" << cleared << " tspin=" << static_cast<int>(tspin) << std::endl;
    }
    return ok;
}

static bool TestDiggingPreference() {
    GameState state{};
    state.board.Init();

    // 埋没穴 + シングル掘りが有効な形
    state.board.line[0] = Board::FULL_LINE & ~(Bit(4) | Bit(8) | Bit(9));
    state.board.line[1] = Board::FULL_LINE & ~(Bit(8) | Bit(9));
    state.board.UpdateStackHeight();

    state.hold = MinoType::None;
    state.holdUsed = false;
    state.combo = 0;
    state.btb = 0;

    for (int i = 0; i < TetrisConst::NEXT_QUEUE_SIZE; ++i) {
        state.next[i] = static_cast<MinoType>(i % 7);
    }
    state.nextIndex = 0;
    state.current.type = MinoType::O;
    state.current.x = TetrisConst::SPAWN_X;
    state.current.y = TetrisConst::SPAWN_Y;
    state.current.rot = 0;
    state.current.lastKick = 0;

    auto result = BeamSearchAI::Search(state, 260, 12, 1200.0);
    if (result.gameOver) return false;

    GameState after{};
    if (!ApplyMoveForTest(state, result.bestMove, after)) return false;

    int beforeHoles = CountHoles(state.board);
    int afterHoles = CountHoles(after.board);

    return afterHoles <= beforeHoles;
}

static void InitEvalState(GameState& state, int nextIndex = 12) {
    state.board.Init();
    state.hold = MinoType::None;
    state.holdUsed = false;
    state.combo = 0;
    state.btb = 0;
    state.current.type = MinoType::None;
    state.current.x = TetrisConst::SPAWN_X;
    state.current.y = TetrisConst::SPAWN_Y;
    state.current.rot = 0;
    state.current.lastKick = 0;
    state.nextIndex = std::clamp(nextIndex, 0, TetrisConst::NEXT_QUEUE_SIZE - 1);
    for (int i = 0; i < TetrisConst::NEXT_QUEUE_SIZE; ++i) {
        state.next[i] = MinoType::None;
    }
}

static bool TestParityPenalty() {
    GameState evenState{};
    InitEvalState(evenState, 12);
    evenState.board.line[0] = Bit(0) | Bit(1) | Bit(2) | Bit(3);
    evenState.board.UpdateStackHeight();

    GameState oddState = evenState;
    oddState.board.line[0] |= Bit(4);
    oddState.board.UpdateStackHeight();

    int evenScore = EvaluateAI::EvaluateBoard(evenState);
    int oddScore = EvaluateAI::EvaluateBoard(oddState);

    return oddScore < evenScore;
}

static bool TestDonationSignal() {
    GameState plain{};
    InitEvalState(plain, 12);
    plain.board.line[0] = Bit(3) | Bit(4) | Bit(5);
    plain.board.line[1] = Bit(3) | Bit(5);
    plain.board.line[2] = Bit(5);
    plain.board.UpdateStackHeight();

    GameState donation = plain;
    donation.board.line[2] |= Bit(4);
    donation.board.UpdateStackHeight();

    EvalWeights old = EvaluateAI::GetWeights();
    EvalWeights tuned = old;
    tuned.maxHeight = 0;
    tuned.over10 = 0;
    tuned.over15 = 0;
    tuned.bumpiness = 0;
    tuned.holePenalty = 0;
    tuned.buriedHolePenalty = 0;
    tuned.coverPenalty = 0;
    tuned.roofPenalty = 0;
    tuned.wellBonus = 0;
    tuned.wellDepth = 0;
    tuned.wellRoughPenalty = 0;
    tuned.resource = 0;
    tuned.digAccessBonus = 0;
    tuned.deepHolePenalty = 0;
    tuned.parityPenalty = 0;
    tuned.oddBlockPenalty = 0;
    tuned.oddHolePenalty = 0;
    tuned.tSlotReadyBonus = 0;
    tuned.holdI = 0;
    tuned.holdT = 0;
    tuned.btbBonus = 0;
    tuned.openingTemplateBonus = 0;
    tuned.openingMismatchPenalty = 0;
    tuned.donationKeepBonus = 180;

    EvaluateAI::SetWeights(tuned);
    int plainScore = EvaluateAI::EvaluateBoard(plain);
    int donationScore = EvaluateAI::EvaluateBoard(donation);
    EvaluateAI::SetWeights(old);

    return donationScore > plainScore;
}


static bool TestOpeningTemplateWindow() {
    GameState early{};
    InitEvalState(early, 0);
    early.board.line[0] = Bit(0) | Bit(1) | Bit(2) | Bit(3) | Bit(4) | Bit(5) | Bit(6) | Bit(7);
    early.board.UpdateStackHeight();

    GameState late = early;
    late.nextIndex = 12;

    int earlyScore = EvaluateAI::EvaluateBoard(early);
    int lateScore = EvaluateAI::EvaluateBoard(late);

    return earlyScore > lateScore;
}

static bool TestHoldBoundarySafety() {
    GameState state{};
    state.board.Init();
    state.hold = MinoType::None;
    state.holdUsed = false;
    state.combo = 0;
    state.btb = 0;
    state.nextIndex = TetrisConst::NEXT_QUEUE_SIZE - 1;

    for (int i = 0; i < TetrisConst::NEXT_QUEUE_SIZE; ++i) {
        state.next[i] = static_cast<MinoType>(i % 7);
    }

    state.current.type = MinoType::T;
    state.current.x = TetrisConst::SPAWN_X;
    state.current.y = TetrisConst::SPAWN_Y;
    state.current.rot = 0;
    state.current.lastKick = 0;

    Placement move;
    move.type = MinoType::T;
    move.x = TetrisConst::SPAWN_X;
    move.y = TetrisConst::SPAWN_Y;
    move.rot = 0;
    move.lastKick = 0;
    move.usedHold = true;

    GameState out{};
    return ApplyMoveForTest(state, move, out) == false;
}

static bool TestHoldUsesVisibleNext0() {
    GameState state{};
    state.board.Init();
    state.hold = MinoType::None;
    state.holdUsed = false;
    state.combo = 0;
    state.btb = 0;
    state.nextIndex = 0;

    for (int i = 0; i < TetrisConst::NEXT_QUEUE_SIZE; ++i) {
        state.next[i] = MinoType::None;
    }
    state.current.type = MinoType::T;
    state.current.x = TetrisConst::SPAWN_X;
    state.current.y = TetrisConst::SPAWN_Y;
    state.current.rot = 0;
    state.current.lastKick = 0;
    state.next[0] = MinoType::T;
    state.next[1] = MinoType::I; // Vision の NEXT[0] がここに入る想定
    state.next[2] = MinoType::O;

    std::vector<Placement> placements(256);
    int count = ExpandAI::ExpandPlacements(state, placements.data(), static_cast<int>(placements.size()));
    for (int i = 0; i < count; ++i) {
        if (placements[i].usedHold && placements[i].type == MinoType::I) {
            return true;
        }
    }
    return false;
}

static void RefillLookaheadForTest(GameState& state, BagRandomizer& bag) {
    if (state.nextIndex < 8) return;

    int write = 0;
    for (int i = state.nextIndex; i < TetrisConst::NEXT_QUEUE_SIZE; ++i) {
        state.next[write++] = state.next[i];
    }
    while (write < TetrisConst::NEXT_QUEUE_SIZE) {
        state.next[write++] = bag.Next();
    }

    state.nextIndex = 0;
    state.current.type = state.next[0];
}

static bool TestAutoPlayRegression100Turns() {
    GameState state{};
    state.board.Init();
    state.hold = MinoType::None;
    state.holdUsed = false;
    state.combo = 0;
    state.btb = 0;
    state.nextIndex = 0;

    BagRandomizer bag(202604);
    for (int i = 0; i < TetrisConst::NEXT_QUEUE_SIZE; ++i) {
        state.next[i] = bag.Next();
    }

    if (!state.SpawnPiece(state.next[0])) return false;

    int survived = 0;
    int tspins = 0;

    for (int turn = 0; turn < 100; ++turn) {
        RefillLookaheadForTest(state, bag);

        auto result = BeamSearchAI::Search(state, 260, 12, 220.0);
        if (result.gameOver) break;

        if (state.ApplyPlacement(result.bestMove) == false) break;

        if (state.lastAction == ClearAction::TSpinSingle ||
            state.lastAction == ClearAction::TSpinDouble ||
            state.lastAction == ClearAction::TSpinTriple) {
            ++tspins;
        }

        ++survived;
    }

    int finalHeight = state.board.stackHeight + 1;
    int finalHoles = CountHoles(state.board);
    if (survived < 100 || finalHeight >= 18 || finalHoles > 12) {
        std::cout << "[debug] regression survived=" << survived
                  << " height=" << finalHeight
                  << " holes=" << finalHoles
                  << " tspins=" << tspins << std::endl;
    }
    return survived >= 100 && finalHeight < 18 && finalHoles <= 12;
}

static bool RunSelfTests() {
    std::cout << "=========================================" << std::endl;
    std::cout << "  Tetris AI Self Tests" << std::endl;
    std::cout << "=========================================" << std::endl;

    struct TestItem {
        const char* name;
        bool (*fn)();
    };

    const TestItem tests[] = {
        {"Reachable kick placement", TestReachableKickPlacement},
        {"T-Spin Double judgement", TestTSpinDoubleJudgement},
        {"Digging preference", TestDiggingPreference},
        {"Parity penalty", TestParityPenalty},
        {"Donation signal", TestDonationSignal},
        {"Opening template window", TestOpeningTemplateWindow},
        {"Hold boundary safety", TestHoldBoundarySafety},
        {"Hold uses visible NEXT[0]", TestHoldUsesVisibleNext0},
        {"100-turn regression", TestAutoPlayRegression100Turns},
    };

    bool allPassed = true;
    for (const auto& t : tests) {
        bool ok = t.fn();
        std::cout << "[" << (ok ? "PASS" : "FAIL") << "] " << t.name << std::endl;
        allPassed = allPassed && ok;
    }

    std::cout << std::endl;
    std::cout << (allPassed ? "All tests passed." : "Some tests failed.") << std::endl;
    return allPassed;
}

void RunAutoPlayDemo() {
    std::cout << "=========================================" << std::endl;
    std::cout << "  Tetris AI - Beam Search Demo" << std::endl;
    std::cout << "=========================================" << std::endl;
    std::cout << std::endl;

    EvalWeights weights;
    EvaluateAI::SetWeights(weights);

    GameState state{};
    state.board.Init();
    state.hold = MinoType::None;
    state.holdUsed = false;
    state.combo = 0;
    state.btb = 0;
    state.nextIndex = 0;

    BagRandomizer bag(12345);
    for (int i = 0; i < TetrisConst::NEXT_QUEUE_SIZE; ++i) {
        state.next[i] = bag.Next();
    }

    state.SpawnPiece(state.next[0]);

    int totalPieces = 0;
    int totalAttack = 0;
    int tetrisCount = 0;
    int tSpinCount = 0;
    int comboMax = 0;
    int pcCount = 0;

    constexpr int BEAM_WIDTH = 320;
    constexpr int MAX_DEPTH  = 16;
    constexpr double TIME_LIMIT_MS = 1800.0;

    std::cout << "Parameters: beam=" << BEAM_WIDTH
              << " depth=" << MAX_DEPTH
              << " timeLimit=" << TIME_LIMIT_MS << "ms" << std::endl;
    std::cout << std::endl;

    constexpr int MAX_PIECES = 100;

    for (int turn = 0; turn < MAX_PIECES; ++turn) {
        auto result = BeamSearchAI::Search(state, BEAM_WIDTH, MAX_DEPTH, TIME_LIMIT_MS);

        if (result.gameOver) {
            std::cout << std::endl;
            std::cout << "=== GAME OVER (turn " << turn << ") ===" << std::endl;
            break;
        }

        const Placement& move = result.bestMove;

        std::cout << "Turn " << std::setw(3) << turn + 1 << ": ";
        std::cout << TetrisUtil::MinoName(move.type);
        if (move.usedHold) std::cout << "(Hold)";
        std::cout << " -> (" << move.x << "," << move.y << ") rot=" << move.rot;
        std::cout << "  [score=" << result.score
                  << " depth=" << result.depthReached
                  << " nodes=" << result.nodesExplored
                  << " time=" << std::fixed << std::setprecision(1) << result.elapsedMs << "ms]";
        if (state.ApplyPlacement(move) == false) {
            std::cout << std::endl;
            std::cout << "=== GAME OVER (lock failure) ===" << std::endl;
            break;
        }

        if (state.lastAction != ClearAction::None) {
            std::cout << "  >> " << TetrisUtil::ActionName(state.lastAction);
            if (state.combo > 1) {
                std::cout << " (" << state.combo - 1 << " REN)";
            }
            if (state.btb > 1) {
                std::cout << " [BtB]";
            }
        }
        std::cout << std::endl;

        ++totalPieces;
        if (state.lastAction == ClearAction::Quad) ++tetrisCount;
        if (state.lastAction == ClearAction::TSpinSingle ||
            state.lastAction == ClearAction::TSpinDouble ||
            state.lastAction == ClearAction::TSpinTriple) ++tSpinCount;
        if (state.lastAction == ClearAction::PerfectClear) ++pcCount;
        comboMax = std::max(comboMax, state.combo);
        totalAttack += state.CalcAttack();

        if ((turn + 1) % 20 == 0 || turn == MAX_PIECES - 1) {
            std::cout << std::endl;
            TetrisUtil::PrintBoard(state.board);
            TetrisUtil::PrintGameInfo(state);
            std::cout << std::endl;
        }
    }

    std::cout << std::endl;
    std::cout << "=========================================" << std::endl;
    std::cout << "  Final Results" << std::endl;
    std::cout << "=========================================" << std::endl;
    std::cout << "Total Pieces:   " << totalPieces << std::endl;
    std::cout << "Total Attack:   " << totalAttack << std::endl;
    std::cout << "Tetris Count:   " << tetrisCount << std::endl;
    std::cout << "T-Spin Count:   " << tSpinCount << std::endl;
    std::cout << "PC Count:       " << pcCount << std::endl;
    std::cout << "Max Combo:      " << comboMax << std::endl;
    std::cout << "Stack Height:   " << state.board.stackHeight + 1 << std::endl;
    std::cout << std::endl;

    std::cout << "Final Board:" << std::endl;
    TetrisUtil::PrintBoard(state.board);
}

void RunSingleQueryDemo() {
    std::cout << std::endl;
    std::cout << "=========================================" << std::endl;
    std::cout << "  Single Query Demo" << std::endl;
    std::cout << "=========================================" << std::endl;
    std::cout << std::endl;

    EvalWeights weights;
    EvaluateAI::SetWeights(weights);

    GameState state{};
    state.board.Init();

    for (int y = 0; y < 4; ++y) {
        state.board.line[y] = 0b11111'11110;
    }
    state.board.stackHeight = 3;

    state.next[0]  = MinoType::I;
    state.next[1]  = MinoType::T;
    state.next[2]  = MinoType::S;
    state.next[3]  = MinoType::Z;
    state.next[4]  = MinoType::J;
    state.next[5]  = MinoType::L;
    state.next[6]  = MinoType::O;
    for (int i = 7; i < TetrisConst::NEXT_QUEUE_SIZE; ++i) {
        state.next[i] = static_cast<MinoType>(i % 7);
    }

    state.nextIndex = 0;
    state.SpawnPiece(MinoType::I);
    state.hold = MinoType::None;
    state.combo = 0;
    state.btb = 0;

    std::cout << "Board (well on column 9, 4-high):" << std::endl;
    TetrisUtil::PrintBoard(state.board);
    TetrisUtil::PrintGameInfo(state);
    std::cout << std::endl;

    auto result = BeamSearchAI::Search(state, 360, 16, 2500.0);

    if (result.gameOver) {
        std::cout << "AI says: Game Over!" << std::endl;
    } else {
        std::cout << "AI recommends:" << std::endl;
        std::cout << "  Piece: " << TetrisUtil::MinoName(result.bestMove.type);
        if (result.bestMove.usedHold) std::cout << " (Hold)";
        std::cout << std::endl;
        std::cout << "  Position: (" << result.bestMove.x << ", " << result.bestMove.y << ")" << std::endl;
        std::cout << "  Rotation: " << result.bestMove.rot << std::endl;
        std::cout << "  Score: " << result.score << std::endl;
        std::cout << "  Depth: " << result.depthReached << std::endl;
        std::cout << "  Nodes: " << result.nodesExplored << std::endl;
        std::cout << "  Time: " << std::fixed << std::setprecision(1)
                  << result.elapsedMs << "ms" << std::endl;
    }
}

int main(int argc, char* argv[]) {
    ApplyStrongSearchPreset();

    bool runSelfTest = false;
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--self-test") {
            runSelfTest = true;
        }
    }

    if (runSelfTest) {
        return RunSelfTests() ? 0 : 1;
    }

    std::cout << "=============================================" << std::endl;
    std::cout << "  PuyoPuyo Tetris AI - Beam Search Engine" << std::endl;
    std::cout << "  (C++ Sample Implementation)" << std::endl;
    std::cout << "=============================================" << std::endl;
    std::cout << std::endl;

    RunSingleQueryDemo();

    std::cout << std::endl;
    std::cout << "=============================================" << std::endl;
    std::cout << std::endl;

    RunAutoPlayDemo();

    return 0;
}
