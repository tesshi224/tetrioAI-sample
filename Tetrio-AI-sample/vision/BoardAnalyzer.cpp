// ============================================================================
// BoardAnalyzer.cpp — 盤面解析・Next/Hold識別 実装
// ============================================================================
#include "BoardAnalyzer.h"
#include "ScreenConfig.h"

#include <opencv2/imgproc.hpp>
#include <opencv2/imgcodecs.hpp>
#include <chrono>
#include <cmath>
#include <iostream>
#include <algorithm>
#include <climits>
#include <deque>
#include <set>
#include <utility>

namespace vision {

// ============================================================================
// Phase 2.3: 落下中ミノ（現在ピース）分離ユーティリティ
// ============================================================================
// TETR.IO ではスポーン直後のピースが盤面の一部として描画される。そのまま AI に
// 渡すと「スポーン地点にブロックがある」と誤解し game over 判定になる。
// ここでは colorGrid から 4 セル連結成分を抽出し、浮いているもの（直下に支えが
// ない）を検出してピース種別 × 回転 × 位置を復元する。
// ============================================================================
namespace {

// PIECE_SHAPES の BoardAnalyzer ローカルコピー。
// src/TetrisAI.cpp の FALLING_SHAPES と同一の座標系（y 上向き正）。
// インデックス順: I=0, J=1, L=2, O=3, T=4, S=5, Z=6 （MinoID と一致）。
constexpr int FALLING_SHAPES[7][4][4][2] = {
    // I
    {
        {{0,0},{1,0},{2,0},{3,0}},
        {{2,0},{2,-1},{2,-2},{2,-3}},
        {{0,-2},{1,-2},{2,-2},{3,-2}},
        {{1,0},{1,-1},{1,-2},{1,-3}},
    },
    // J
    {
        {{0,0},{0,-1},{1,-1},{2,-1}},
        {{1,0},{2,0},{1,-1},{1,-2}},
        {{0,-1},{1,-1},{2,-1},{2,-2}},
        {{1,0},{1,-1},{0,-2},{1,-2}},
    },
    // L
    {
        {{2,0},{0,-1},{1,-1},{2,-1}},
        {{1,0},{1,-1},{1,-2},{2,-2}},
        {{0,-1},{1,-1},{2,-1},{0,-2}},
        {{0,0},{1,0},{1,-1},{1,-2}},
    },
    // O
    {
        {{0,0},{1,0},{0,-1},{1,-1}},
        {{0,0},{1,0},{0,-1},{1,-1}},
        {{0,0},{1,0},{0,-1},{1,-1}},
        {{0,0},{1,0},{0,-1},{1,-1}},
    },
    // T
    {
        {{1,0},{0,-1},{1,-1},{2,-1}},
        {{1,0},{1,-1},{2,-1},{1,-2}},
        {{0,-1},{1,-1},{2,-1},{1,-2}},
        {{1,0},{0,-1},{1,-1},{1,-2}},
    },
    // S
    {
        {{1,0},{2,0},{0,-1},{1,-1}},
        {{1,0},{1,-1},{2,-1},{2,-2}},
        {{1,-1},{2,-1},{0,-2},{1,-2}},
        {{0,0},{0,-1},{1,-1},{1,-2}},
    },
    // Z
    {
        {{0,0},{1,0},{1,-1},{2,-1}},
        {{2,0},{1,-1},{2,-1},{1,-2}},
        {{0,-1},{1,-1},{1,-2},{2,-2}},
        {{1,0},{0,-1},{1,-1},{0,-2}},
    },
};

// 4 近傍連結成分を grid 全面で列挙する。
// grid[r][c] は row=0 が最下段、非 0 がブロック。
void FindComponentsGrid(const std::vector<std::vector<int>>& grid,
                        std::vector<std::vector<std::pair<int,int>>>& outComps)
{
    outComps.clear();
    int rows = static_cast<int>(grid.size());
    if (rows == 0) return;
    int cols = static_cast<int>(grid[0].size());

    std::vector<std::vector<char>> seen(rows, std::vector<char>(cols, 0));
    static const int dr[4] = {-1, 1, 0, 0};
    static const int dc[4] = {0, 0, -1, 1};

    for (int r = 0; r < rows; ++r) {
        for (int c = 0; c < cols; ++c) {
            if (grid[r][c] == 0 || seen[r][c]) continue;

            std::vector<std::pair<int,int>> comp;
            std::deque<std::pair<int,int>> q;
            q.emplace_back(r, c);
            seen[r][c] = 1;

            while (!q.empty()) {
                auto cur = q.front(); q.pop_front();
                comp.push_back(cur);
                for (int d = 0; d < 4; ++d) {
                    int nr = cur.first + dr[d];
                    int nc = cur.second + dc[d];
                    if (nr < 0 || nr >= rows || nc < 0 || nc >= cols) continue;
                    if (grid[nr][nc] == 0 || seen[nr][nc]) continue;
                    seen[nr][nc] = 1;
                    q.emplace_back(nr, nc);
                }
            }
            outComps.push_back(std::move(comp));
        }
    }
}

// 連結成分が「浮いている」（1 行下に重力で落ちられる）かを判定。
// - 床（row-1 < 0）に接していたら浮いていない
// - 真下が非成分ブロックでも浮いていない
// 成分セルの直下がすべて「空」か「成分自身」なら浮いている = 落下中候補。
bool IsComponentFloating(const std::vector<std::pair<int,int>>& comp,
                         const std::vector<std::vector<int>>& grid)
{
    std::set<std::pair<int,int>> compSet(comp.begin(), comp.end());
    for (auto& p : comp) {
        int nr = p.first - 1;
        int nc = p.second;
        if (nr < 0) return false;
        if (compSet.count({nr, nc})) continue;
        if (grid[nr][nc] != 0) return false;
    }
    return true;
}

// ■ Bug fix (落下ピース未分離 → 盤面汚染 → Plan 破綻):
//   旧 SeparateFallingPiece は IsComponentFloating() が true の成分だけを
//   落下ピース候補にしていた。しかし TETR.IO の操作ピースは「スタックに
//   接地している(浮いていない)」フレームが大半を占める。その間は分離されず、
//   ・currentPiece.valid=false で AI に現在ピースが届かない
//   ・落下ピースの4セルが boardBits に幽霊ブロックとして残る
//   → PlanKeySequence の BFS 起点 (current 位置) がその幽霊と衝突し、
//     『no exact path; skip move』でピースが中央スポーン位置に積み上がる。
//   定量検証: 幽霊残留盤面では plan 成功率が CLEAN 100% → 約 68% に低下。
//
//   そこで「浮いている」だけでなく「スタックの最上面に乗っている操作ピース」も
//   分離対象に含める。判定は IsComponentRestingOnTop():
//     成分を取り除いた後、その直下の支えセルを除いて
//     「成分の各列で、成分セルより上に他のブロックが無い」= 露出した最上段に
//     置かれていること。これにより、平らに積まれた途中のミノ(上に別ブロックが
//     乗っている)は誤って剥がさない。
bool IsComponentRestingOnTop(const std::vector<std::pair<int,int>>& comp,
                             const std::vector<std::vector<int>>& grid)
{
    if (grid.empty()) return false;
    const int rows = static_cast<int>(grid.size());
    const int cols = static_cast<int>(grid[0].size());
    std::set<std::pair<int,int>> compSet(comp.begin(), comp.end());

    // 各列で成分の最上 row を求め、その真上に「成分外のブロック」が無いことを確認。
    // (= この成分はスタックの露出表面に乗っており、上に埋もれていない)
    for (auto& p : comp) {
        int r = p.first, c = p.second;
        if (c < 0 || c >= cols) return false;
        for (int rr = r + 1; rr < rows; ++rr) {
            if (compSet.count({rr, c})) continue;     // 成分自身は無視
            if (grid[rr][c] != 0) return false;        // 上に別ブロックがある → 埋もれている
        }
    }
    return true;
}

// (col, row) ペアのリストから重心的に左下隅に揃えて正規化。
// 返り値 = (minCol, minRow)（ソート後のオフセット復元用）。
std::pair<int,int> NormalizeCells(std::vector<std::pair<int,int>>& cells)
{
    int mnX = INT_MAX, mnY = INT_MAX;
    for (auto& p : cells) {
        mnX = std::min(mnX, p.first);
        mnY = std::min(mnY, p.second);
    }
    for (auto& p : cells) {
        p.first  -= mnX;
        p.second -= mnY;
    }
    std::sort(cells.begin(), cells.end());
    return {mnX, mnY};
}

// 連結成分 4 セルを type の 4 回転と照合し、一致する (rot, anchor) を求める。
// comp: (row, col) の 4 セル（vision 側の AI 座標系: row=0 が最下段）
//
// ■ Bug fix (対称ミノの rot/anchor 誤判定):
//   I / O / S / Z は複数の回転状態が「同一のセル集合」になる対称ミノである。
//   従来は最初に形状一致した回転を即 return していたため、例えば I の rot=2 を
//   渡しても rot=0 と誤判定し、anchorY が 2 ずれた値で返っていた。
//   この (rot, anchorY) のズレがそのまま AI の current.rot / current.y となり、
//   PlanKeySequence の BFS 起点が破綻 → ピースが意図しない位置・回転で置かれ、
//   盤面が中央数列に崩れて積み上がる主因になっていた。
//
//   修正方針: 一致する候補を全列挙し、TETR.IO のスポーン直後状態に最も近い
//   ものを選ぶ。優先順位は
//     1) rot が小さい (スポーンは rot=0)
//     2) anchorY が大きい (= より上にある / スポーン直後は盤面上部)
//   これで対称ミノでも一意かつ AI の期待起点に整合する解を返す。
bool MatchPieceShape(const std::vector<std::pair<int,int>>& comp,
                     int pieceType,
                     int& outAnchorX, int& outAnchorY, int& outRot)
{
    if (comp.size() != 4) return false;
    if (pieceType < 0 || pieceType > 6) return false;

    // comp を (col=x, row=y) 順に並び替えた正規化ベクタ
    std::vector<std::pair<int,int>> compXY;
    compXY.reserve(4);
    for (auto& p : comp) compXY.emplace_back(p.second, p.first);
    auto compOff = NormalizeCells(compXY);

    bool found = false;
    int  bestRot = 0, bestAX = 0, bestAY = 0;

    for (int r = 0; r < 4; ++r) {
        std::vector<std::pair<int,int>> shapeXY;
        shapeXY.reserve(4);
        for (int i = 0; i < 4; ++i) {
            shapeXY.emplace_back(FALLING_SHAPES[pieceType][r][i][0],
                                 FALLING_SHAPES[pieceType][r][i][1]);
        }
        auto shapeOff = NormalizeCells(shapeXY);

        if (shapeXY != compXY) continue;

        int ax = compOff.first  - shapeOff.first;
        int ay = compOff.second - shapeOff.second;

        // スポーン直後状態に最も近い候補を採用:
        //  - rot が小さい方を優先
        //  - rot 同値なら anchorY が大きい (より上) 方を優先
        if (!found ||
            r < bestRot ||
            (r == bestRot && ay > bestAY)) {
            found  = true;
            bestRot = r;
            bestAX  = ax;
            bestAY  = ay;
        }
    }

    if (!found) return false;

    outRot     = bestRot;
    outAnchorX = bestAX;
    outAnchorY = bestAY;
    return true;
}

// 成分の「代表色」を colorGrid の多数決で決定する。
// Unknown / Garbage / None は票に数えず、7 種ミノのみ投票対象。
MinoID DominantColor(const std::vector<std::pair<int,int>>& comp,
                     const std::vector<std::vector<MinoID>>& colorGrid)
{
    int votes[7] = {0};
    for (auto& p : comp) {
        int r = p.first, c = p.second;
        if (r < 0 || r >= (int)colorGrid.size()) continue;
        if (c < 0 || c >= (int)colorGrid[0].size()) continue;
        MinoID id = colorGrid[r][c];
        int idx = static_cast<int>(id);
        if (idx >= 0 && idx < 7) ++votes[idx];
    }
    int bestIdx = -1, bestCnt = 0;
    for (int i = 0; i < 7; ++i) {
        if (votes[i] > bestCnt) {
            bestCnt = votes[i];
            bestIdx = i;
        }
    }
    if (bestIdx < 0) return MinoID::Unknown;
    return static_cast<MinoID>(bestIdx);
}

// grid / colorGrid から「落下中ピース」候補を 1 つ見つけて分離する。
// 成功時: out.currentPiece を埋め、grid/colorGrid から該当 4 セルを除去。
// 失敗時: out.currentPiece.valid = false のまま。
void SeparateFallingPiece(BoardState& out)
{
    out.currentPiece.valid = false;

    if (out.grid.empty() || out.colorGrid.empty()) return;

    std::vector<std::vector<std::pair<int,int>>> comps;
    FindComponentsGrid(out.grid, comps);

    struct Candidate {
        std::vector<std::pair<int,int>> cells;
        MinoID color;
        int anchorX;
        int anchorY;
        int rot;
        int topRow;     // 成分中の最大 row（画面上どれだけ高いか）
        bool floating;  // 完全に浮いている (重力で1段落下可能)
    };
    std::vector<Candidate> candidates;
    candidates.reserve(4);

    for (auto& comp : comps) {
        if (comp.size() != 4) continue;

        // 浮いている、または「スタック最上面に乗っている操作ピース」を候補に。
        // 平らに積まれた途中ミノ(上に別ブロックが乗る)は RestingOnTop=false で除外。
        const bool floating = IsComponentFloating(comp, out.grid);
        const bool onTop     = IsComponentRestingOnTop(comp, out.grid);
        if (!floating && !onTop) continue;

        MinoID color = DominantColor(comp, out.colorGrid);
        int colorIdx = static_cast<int>(color);
        if (colorIdx < 0 || colorIdx > 6) continue;

        int anchorX = 0, anchorY = 0, rot = 0;
        if (!MatchPieceShape(comp, colorIdx, anchorX, anchorY, rot)) continue;

        int topRow = -1;
        for (auto& p : comp) topRow = std::max(topRow, p.first);

        candidates.push_back({comp, color, anchorX, anchorY, rot, topRow, floating});
    }

    // ■ Bug fix (横方向にスタックと融合した落下ピースの分離):
    //   落下ピースがスタックと「横に隣接」していると、4 近傍連結成分が
    //   スタックと融合して 4 セルを超え、上の幾何ベース判定では拾えない。
    //   その場合でも TETR.IO は操作ピースを固有色で描画するため、
    //   colorGrid から「同一色・4 連結・ピース形状一致・最上面」のセル群を
    //   探して分離する color ベースのフォールバックを用意する。
    if (candidates.empty()) {
        // 色ごとの 4 近傍連結成分を列挙
        const int rows = (int)out.grid.size();
        const int cols = (int)out.grid[0].size();
        std::vector<std::vector<char>> seen(rows, std::vector<char>(cols, 0));
        static const int dr[4] = {-1,1,0,0}, dc[4] = {0,0,-1,1};
        for (int r = rows - 1; r >= 0; --r) {       // 上(最上段)から探索
            for (int c = 0; c < cols; ++c) {
                if (out.grid[r][c] == 0 || seen[r][c]) continue;
                MinoID col = out.colorGrid[r][c];
                int ci = (int)col;
                std::vector<std::pair<int,int>> grp;
                std::deque<std::pair<int,int>> q; q.push_back({r,c}); seen[r][c]=1;
                while (!q.empty()) {
                    auto cu = q.front(); q.pop_front(); grp.push_back(cu);
                    for (int d=0; d<4; ++d) {
                        int nr=cu.first+dr[d], nc=cu.second+dc[d];
                        if (nr<0||nr>=rows||nc<0||nc>=cols) continue;
                        if (out.grid[nr][nc]==0||seen[nr][nc]) continue;
                        if (out.colorGrid[nr][nc] != col) continue;  // 同一色のみ
                        seen[nr][nc]=1; q.push_back({nr,nc});
                    }
                }
                if (grp.size()!=4 || ci<0 || ci>6) continue;
                int ax,ay,rot;
                if (!MatchPieceShape(grp, ci, ax, ay, rot)) continue;
                if (!IsComponentRestingOnTop(grp, out.grid)) continue;  // 最上面のみ
                int topRow=-1; for (auto&p:grp) topRow=std::max(topRow,p.first);
                candidates.push_back({grp, col, ax, ay, rot, topRow, false});
            }
        }
    }

    if (candidates.empty()) return;

    // 現在ピースの採用優先順位:
    //   1) 浮いている候補を優先 (まだ落下中＝確実に操作ピース)
    //   2) 同条件なら最上段(topRow が大きい)を優先 (直近スポーン)
    // これにより「接地した操作ピース」も拾いつつ、誤検出を最小化する。
    auto best = std::max_element(candidates.begin(), candidates.end(),
        [](const Candidate& a, const Candidate& b) {
            if (a.floating != b.floating) return !a.floating && b.floating;
            return a.topRow < b.topRow;
        });

    out.currentPiece.type  = best->color;
    out.currentPiece.x     = best->anchorX;
    out.currentPiece.y     = best->anchorY;
    out.currentPiece.rot   = best->rot;
    out.currentPiece.valid = true;

    // 採用した 4 セルを盤面から除去
    for (auto& p : best->cells) {
        int r = p.first, c = p.second;
        if (r >= 0 && r < (int)out.grid.size() &&
            c >= 0 && c < (int)out.grid[0].size()) {
            out.grid[r][c]      = 0;
            out.colorGrid[r][c] = MinoID::None;
        }
    }
}

// out.grid（落下ミノ除去後）から out.boardBits を直接構築する。
// bit レイアウト: col=0 → bit9, col=9 → bit0  (AI 側 BitForCol と完全一致)
// row: grid[0] = 最下段 = boardBits.line[0]
void BuildBoardBits(BoardState& out)
{
    // 全行クリア（Phase 2.5）
    out.boardBits.line.fill(0);
    out.boardBits.stackHeight = 0;

    if (out.grid.empty()) return;

    const int rows = std::min<int>((int)out.grid.size(), BoardBits::HEIGHT);
    const int cols = std::min<int>((int)out.grid[0].size(), BoardBits::WIDTH);

    int topRow = -1;
    for (int r = 0; r < rows; ++r) {
        uint32_t bits = 0;
        const auto& row = out.grid[r];
        for (int c = 0; c < cols; ++c) {
            if (row[c] != 0) {
                // AI 側 BitForCol(x) = 1 << (WIDTH-1 - x)
                bits |= (1u << (BoardBits::WIDTH - 1 - c));
            }
        }
        out.boardBits.line[r] = bits;
        if (bits != 0) topRow = r;
    }
    out.boardBits.stackHeight = topRow + 1;
}

} // namespace

// ============================================================================
// コンストラクタ / デストラクタ
// ============================================================================
BoardAnalyzer::BoardAnalyzer() = default;
BoardAnalyzer::~BoardAnalyzer() = default;

// ============================================================================
// 初期化
// ============================================================================
void BoardAnalyzer::Init(const ScreenConfig& config) {
    // ScreenConfig → 内部 Config にコピー（スケーリング適用済み）
    auto sr = config.ScaleRect(config.boardROI);
    m_cfg.boardRect = cv::Rect(sr.x, sr.y, sr.width, sr.height);
    m_cfg.cols = config.boardCols;
    m_cfg.rows = config.boardRows;
    m_cfg.cellSampleRX = config.cellSampleRatioX;
    m_cfg.cellSampleRY = config.cellSampleRatioY;
    m_cfg.emptyThreshold = config.emptyThresholdGray;
    m_cfg.saturationMin  = config.blockSaturationMin;
    m_cfg.valueMin       = config.blockValueMin;
    m_cfg.matchThreshold = config.matchThreshold;

    // Next 領域
    auto sn = config.ScaleRect(config.nextAreaROI);
    m_cfg.nextAreaRect = cv::Rect(sn.x, sn.y, sn.width, sn.height);

    for (int i = 0; i < 5; ++i) {
        auto slot = config.ScaleRect(config.nextSlots[i].roi);
        m_cfg.nextSlots[i].roi = cv::Rect(slot.x, slot.y, slot.width, slot.height);
        m_cfg.nextSlots[i].minoSize = config.ScaleX(config.nextSlots[i].minoSize);
    }

    // Hold 領域
    auto sh = config.ScaleRect(config.holdROI);
    m_cfg.holdRect = cv::Rect(sh.x, sh.y, sh.width, sh.height);

    // 色相範囲
    for (int i = 0; i < 7; ++i) {
        m_cfg.hueRanges[i].low  = config.minoHueRanges[i].low;
        m_cfg.hueRanges[i].high = config.minoHueRanges[i].high;
    }

    std::cout << "[BoardAnalyzer] Initialized. Board ROI: "
              << m_cfg.boardRect.x << "," << m_cfg.boardRect.y << " "
              << m_cfg.boardRect.width << "x" << m_cfg.boardRect.height
              << " (" << m_cfg.cols << "x" << m_cfg.rows << " grid)" << std::endl;
}

// ============================================================================
// テンプレート読み込み
// ============================================================================
bool BoardAnalyzer::LoadTemplates(const ScreenConfig& config) {
    m_hasTemplates = false;
    int loaded = 0;

    for (int i = 0; i < 7; ++i) {
        std::string path = config.templateDir + config.minoTemplateFiles[i];
        cv::Mat tmpl = cv::imread(path, cv::IMREAD_COLOR);

        if (tmpl.empty()) {
            std::cerr << "[BoardAnalyzer] Template not found: " << path << std::endl;
            continue;
        }

        cv::Mat gray;
        cv::cvtColor(tmpl, gray, cv::COLOR_BGR2GRAY);
        m_templates[i] = gray;

        // Next用縮小版
        cv::Mat small;
        cv::resize(gray, small, cv::Size(36, 36));
        m_templatesSmall[i] = small;

        ++loaded;
    }

    if (loaded > 0) {
        m_hasTemplates = true;
        std::cout << "[BoardAnalyzer] Loaded " << loaded << "/7 templates" << std::endl;
    } else {
        std::cout << "[BoardAnalyzer] No templates loaded. Using color-based detection." << std::endl;
    }

    return m_hasTemplates;
}

// ============================================================================
// メイン解析
// ============================================================================
BoardState BoardAnalyzer::Analyze(const cv::Mat& fullFrame) {
    BoardState result;
    auto t0 = std::chrono::high_resolution_clock::now();

    if (fullFrame.empty()) {
        result.valid = false;
        return result;
    }

    AnalyzeBoard(fullFrame, result);
    AnalyzeNext(fullFrame, result);
    AnalyzeHold(fullFrame, result);

    auto t1 = std::chrono::high_resolution_clock::now();
    result.analyzeTimeMs = std::chrono::duration<double, std::milli>(t1 - t0).count();
    result.valid = true;

    return result;
}

// ============================================================================
// 盤面グリッド解析
// ============================================================================
void BoardAnalyzer::AnalyzeBoard(const cv::Mat& fullFrame, BoardState& out) {
    // ROI 切り出し（コピーなし: cv::Mat はヘッダのみコピー）
    cv::Rect boardRect = m_cfg.boardRect;

    // 画像境界チェック
    boardRect &= cv::Rect(0, 0, fullFrame.cols, fullFrame.rows);
    if (boardRect.width <= 0 || boardRect.height <= 0) {
        std::cerr << "[BoardAnalyzer] Board ROI out of bounds" << std::endl;
        return;
    }

    m_boardCrop = fullFrame(boardRect);  // 参照のみ、コピーなし

    // グレースケール & HSV 変換（ボード領域のみなので軽量）
    cv::cvtColor(m_boardCrop, m_boardGray, cv::COLOR_BGR2GRAY);
    cv::cvtColor(m_boardCrop, m_boardHSV,  cv::COLOR_BGR2HSV);

    // グリッド初期化
    // grid[row][col]: row=0 が画像の上 = ゲームの最上段
    // ※ 後で反転して row=0 = 最下段にする
    int rows = m_cfg.rows;
    int cols = m_cfg.cols;
    double cellW = static_cast<double>(m_boardCrop.cols) / cols;
    double cellH = static_cast<double>(m_boardCrop.rows) / rows;

    out.grid.assign(rows, std::vector<int>(cols, 0));
    out.colorGrid.assign(rows, std::vector<MinoID>(cols, MinoID::None));

    for (int r = 0; r < rows; ++r) {
        for (int c = 0; c < cols; ++c) {
            // セル全体の矩形
            int cx = static_cast<int>(c * cellW);
            int cy = static_cast<int>(r * cellH);
            int cw = static_cast<int>(cellW);
            int ch = static_cast<int>(cellH);

            // セル中央のサンプリング領域（端のグリッド線を避ける）
            int sx = cx + static_cast<int>(cw * (0.5 - m_cfg.cellSampleRX * 0.5));
            int sy = cy + static_cast<int>(ch * (0.5 - m_cfg.cellSampleRY * 0.5));
            int sw = std::max(1, static_cast<int>(cw * m_cfg.cellSampleRX));
            int sh = std::max(1, static_cast<int>(ch * m_cfg.cellSampleRY));

            // 境界クランプ
            sx = std::clamp(sx, 0, m_boardGray.cols - 1);
            sy = std::clamp(sy, 0, m_boardGray.rows - 1);
            sw = std::min(sw, m_boardGray.cols - sx);
            sh = std::min(sh, m_boardGray.rows - sy);

            cv::Rect sampleRect(sx, sy, sw, sh);

            // Stage 1: グレースケール輝度判定（最速パス）
            cv::Mat grayCell = m_boardGray(sampleRect);
            int cellVal = ClassifyCellGray(grayCell);

            // 画像上の row=0 → ゲームの最上段 (row=19)
            // 反転して格納: grid[rows-1-r][c]
            int gameRow = rows - 1 - r;
            out.grid[gameRow][c] = cellVal;

            if (cellVal == 0) {
                out.colorGrid[gameRow][c] = MinoID::None;
            } else {
                // Stage 2: HSV で色識別
                cv::Mat hsvCell = m_boardHSV(sampleRect);
                out.colorGrid[gameRow][c] = ClassifyCellHSV(hsvCell);
            }
        }
    }

    // ------------------------------------------------------------------
    // Phase 2.3: 落下中ピースを盤面から分離
    // ------------------------------------------------------------------
    // TETR.IO はスポーン直後のピースを盤面描画に混ぜるため、ここで切り離さない
    // と AI 側が「スポーン地点に壁がある」と誤解する。浮いている 4 連結ブロック
    // を探して out.currentPiece に格納し、out.grid からは除去する。
    SeparateFallingPiece(out);

    // ------------------------------------------------------------------
    // Phase 2.5: BoardBits 直接生成
    // ------------------------------------------------------------------
    // SeparateFallingPiece 後の「スタックのみ」を AI 側 Board::line と同一
    // レイアウト (bit9=col0, bit0=col9) でビットボード化する。
    // VisionBridge::ConvertBoard() はこの boardBits を memcpy するだけで済む。
    BuildBoardBits(out);
}

// ============================================================================
// Next ミノ解析
// ============================================================================
void BoardAnalyzer::AnalyzeNext(const cv::Mat& fullFrame, BoardState& out) {
    out.nextCount = 0;

    for (int i = 0; i < 5; ++i) {
        cv::Rect slotRect(
            m_cfg.nextAreaRect.x + m_cfg.nextSlots[i].roi.x,
            m_cfg.nextAreaRect.y + m_cfg.nextSlots[i].roi.y,
            m_cfg.nextSlots[i].roi.width,
            m_cfg.nextSlots[i].roi.height
        );

        slotRect &= cv::Rect(0, 0, fullFrame.cols, fullFrame.rows);
        if (slotRect.width <= 0 || slotRect.height <= 0) {
            out.next[i] = MinoID::None;
            continue;
        }

        cv::Mat region = fullFrame(slotRect);
        MinoID id = ClassifyPieceRegion(region);

        out.next[i] = id;
        if (id != MinoID::None) {
            out.nextCount = i + 1;
        }
    }
}


// ============================================================================
// Hold ミノ解析
// ============================================================================
void BoardAnalyzer::AnalyzeHold(const cv::Mat& fullFrame, BoardState& out) {
    cv::Rect holdRect = m_cfg.holdRect;
    holdRect &= cv::Rect(0, 0, fullFrame.cols, fullFrame.rows);

    if (holdRect.width <= 0 || holdRect.height <= 0) {
        out.hold = MinoID::None;
        return;
    }

    cv::Mat region = fullFrame(holdRect);
    out.hold = ClassifyPieceRegion(region);
}


// ============================================================================
// セル判定: グレースケール輝度
// ============================================================================
int BoardAnalyzer::ClassifyCellGray(const cv::Mat& grayROI) const {
    // 平均輝度を計算
    cv::Scalar mean = cv::mean(grayROI);
    double avgBrightness = mean[0];

    return (avgBrightness > m_cfg.emptyThreshold) ? 1 : 0;
}

// ============================================================================
// セル判定: HSV ベース
// ============================================================================
MinoID BoardAnalyzer::ClassifyCellHSV(const cv::Mat& hsvROI) const {
    cv::Scalar mean = cv::mean(hsvROI);
    double avgH = mean[0];
    double avgS = mean[1];
    double avgV = mean[2];

    // 彩度・明度チェック
    if (avgS < m_cfg.saturationMin || avgV < m_cfg.valueMin) {
        // 低彩度＋高明度 → おじゃまブロック(灰色)
        if (avgV > m_cfg.emptyThreshold) {
            return MinoID::Garbage;
        }
        return MinoID::None;
    }

    // 色相でミノ種別判定
    int hue = static_cast<int>(avgH);
    for (int m = 0; m < 7; ++m) {
        int lo = m_cfg.hueRanges[m].low;
        int hi = m_cfg.hueRanges[m].high;

        if (lo <= hi) {
            if (hue >= lo && hue <= hi) {
                return static_cast<MinoID>(m);
            }
        } else {
            if (hue >= lo || hue <= hi) {
                return static_cast<MinoID>(m);
            }
        }
    }

    return MinoID::Unknown;
}

// ============================================================================
// テンプレートマッチング
// ============================================================================
MinoID BoardAnalyzer::MatchTemplate(const cv::Mat& region) const {
    if (!m_hasTemplates) return MinoID::Unknown;

    cv::Mat gray;
    cv::cvtColor(region, gray, cv::COLOR_BGR2GRAY);

    double bestScore = 0.0;
    int    bestIdx   = -1;

    for (int i = 0; i < 7; ++i) {
        if (m_templatesSmall[i].empty()) continue;

        // テンプレートがROIより大きい場合はリサイズ
        cv::Mat tmpl = m_templatesSmall[i];
        if (tmpl.cols > gray.cols || tmpl.rows > gray.rows) {
            double scale = std::min(
                static_cast<double>(gray.cols) / tmpl.cols,
                static_cast<double>(gray.rows) / tmpl.rows
            ) * 0.9;
            cv::resize(tmpl, tmpl, cv::Size(), scale, scale);
        }

        if (tmpl.cols > gray.cols || tmpl.rows > gray.rows) continue;

        cv::Mat result;
        cv::matchTemplate(gray, tmpl, result, cv::TM_CCOEFF_NORMED);

        double minVal, maxVal;
        cv::minMaxLoc(result, &minVal, &maxVal);

        if (maxVal > bestScore) {
            bestScore = maxVal;
            bestIdx   = i;
        }
    }

    if (bestScore >= m_cfg.matchThreshold && bestIdx >= 0) {
        return static_cast<MinoID>(bestIdx);
    }

    return MinoID::Unknown;
}

MinoID BoardAnalyzer::ClassifyHueHistogram(const cv::Mat& hsvRegion) const {
    if (hsvRegion.empty()) return MinoID::None;

    cv::Mat mask;
    cv::inRange(
        hsvRegion,
        cv::Scalar(0, m_cfg.saturationMin, m_cfg.valueMin),
        cv::Scalar(179, 255, 255),
        mask
    );

    int area = hsvRegion.rows * hsvRegion.cols;
    int colored = cv::countNonZero(mask);
    int minColored = std::max(10, area / 28);
    if (colored < minColored) {
        return MinoID::None;
    }

    cv::Mat hue;
    cv::extractChannel(hsvRegion, hue, 0);

    int histSize = 180;
    float range[] = {0.0f, 180.0f};
    const float* ranges[] = {range};
    cv::Mat hist;
    cv::calcHist(&hue, 1, nullptr, mask, hist, 1, &histSize, ranges, true, false);

    double maxVal = 0.0;
    int maxIdx[2] = {0, 0};
    cv::minMaxIdx(hist, nullptr, &maxVal, nullptr, maxIdx);
    if (maxVal <= 0.0) {
        return MinoID::Unknown;
    }

    double dominance = maxVal / static_cast<double>(colored);
    if (dominance < 0.08) {
        return MinoID::Unknown;
    }

    int huePeak = maxIdx[0];
    for (int m = 0; m < 7; ++m) {
        int lo = m_cfg.hueRanges[m].low;
        int hi = m_cfg.hueRanges[m].high;

        bool inRange = false;
        if (lo <= hi) {
            inRange = (huePeak >= lo && huePeak <= hi);
        } else {
            inRange = (huePeak >= lo || huePeak <= hi);
        }

        if (!inRange && m == static_cast<int>(MinoID::Z) && lo == 0 && huePeak >= 170) {
            inRange = true;
        }

        if (inRange) {
            return static_cast<MinoID>(m);
        }
    }

    return MinoID::Unknown;
}

// ============================================================================
// ClassifyPieceRegion — テンプレ + 色相ヒストグラム 投票方式 (Phase 2.7)
// ============================================================================
// 従来: テンプレを優先し失敗時に色相へ降格する OR 型。テンプレ誤認の取りこぼし
//       （例えば I と L がテンプレで混同される）を色相側で救えなかった。
// 新方式:
//   1. 色相ヒストグラム (ClassifyHueHistogram) とテンプレマッチ (MatchTemplate)
//      を「両方」実行する
//   2. 一致 → 高信頼で即決
//   3. 不一致 → テンプレを優先、次に色相
//   4. どちらも Unknown → 平均色相で最終フォールバック
// テンプレが無い環境 (テンプレ画像未配置) ではそのまま色相ベースへ流れる。
// ============================================================================
// ClassifyPieceRegion — TETR.IO デフォルトスキン用の直接 Hue バンド判定
// ユーザー仕様: 領域中心付近の数ピクセルを BGR→HSV 変換し、OpenCV の H (0-179)
// を以下のバンドに直接あてはめる。
//   Z  : H <  10 || H >= 165   (赤, 0 またぎ)
//   L  : 10 <= H <  22         (オレンジ)
//   O  : 22 <= H <  38         (黄)
//   S  : 38 <= H <  75         (緑)
//   I  : 75 <= H < 105         (水色)
//   J  : 105<= H < 135         (青)
//   T  : 135<= H < 165         (紫)
// MinoID の index は {I=0, J=1, L=2, O=3, T=4, S=5, Z=6}。
// ノイズ対策で中央 60% 領域に 5×5 グリッドでサンプルし、多数決する。
// S<50 または V<50 のピクセルは背景扱いでスキップ。
MinoID BoardAnalyzer::ClassifyPieceRegion(const cv::Mat& region) const {
    if (region.empty()) return MinoID::None;

    cv::Mat hsv;
    cv::cvtColor(region, hsv, cv::COLOR_BGR2HSV);

    // ユーザー指定の Hue バンドへ直接割り当て (Z は 0 またぎ)
    auto classifyHue = [](int h) -> int {
        if (h < 10 || h >= 165) return 6; // Z (赤)
        if (h <  22)            return 2; // L (オレンジ)
        if (h <  38)            return 3; // O (黄)
        if (h <  75)            return 5; // S (緑)
        if (h < 105)            return 0; // I (水色)
        if (h < 135)            return 1; // J (青)
        if (h < 165)            return 4; // T (紫)
        return -1;
    };

    int votes[7] = {0, 0, 0, 0, 0, 0, 0};
    int coloredSamples = 0;

    const int cx = region.cols / 2;
    const int cy = region.rows / 2;
    const int halfW = std::max(1, region.cols * 3 / 10);
    const int halfH = std::max(1, region.rows * 3 / 10);

    const int N = 5;  // 5x5 = 25 サンプル
    for (int j = 0; j < N; ++j) {
        for (int i = 0; i < N; ++i) {
            int x = cx - halfW + (i * 2 * halfW) / (N - 1);
            int y = cy - halfH + (j * 2 * halfH) / (N - 1);
            if (x < 0) x = 0; else if (x >= region.cols) x = region.cols - 1;
            if (y < 0) y = 0; else if (y >= region.rows) y = region.rows - 1;

            cv::Vec3b p = hsv.at<cv::Vec3b>(y, x);
            if (p[1] < m_cfg.saturationMin || p[2] < m_cfg.valueMin) continue;

            int mino = classifyHue(p[0]);
            if (mino >= 0) {
                votes[mino]++;
                ++coloredSamples;
            }
        }
    }

    if (coloredSamples < 2) {
        return MinoID::None;
    }

    int bestMino = 0;
    for (int m = 1; m < 7; ++m) {
        if (votes[m] > votes[bestMino]) bestMino = m;
    }
    return static_cast<MinoID>(bestMino);
}

// ============================================================================
// ユーティリティ
// ============================================================================
cv::Rect BoardAnalyzer::ToCvRect(int x, int y, int w, int h) {
    return cv::Rect(x, y, w, h);
}

// ============================================================================
// 自動 ROI 検出 — エッジプロファイル方式
// ============================================================================
// TETR.IO の盤面は 10×20 グリッドで、左右と上下に明確なボーダーがある。
// Sobel フィルタで垂直/水平エッジのプロファイルを計算し、ボーダーに対応する
// ピーク対を見つけて盤面位置を推定する。
// NEXT/HOLD は盤面からの相対位置で推定する。
// ============================================================================
bool BoardAnalyzer::AutoDetectROI(const cv::Mat& frame, ScreenConfig& config) {
    if (frame.empty()) return false;

    const int fw = frame.cols;
    const int fh = frame.rows;

    cv::Mat gray;
    cv::cvtColor(frame, gray, cv::COLOR_BGR2GRAY);
    cv::GaussianBlur(gray, gray, cv::Size(3, 3), 0);

    // ---- 1. 垂直エッジ列プロファイル (盤面左右端の検出) ----
    cv::Mat sobelX;
    cv::Sobel(gray, sobelX, CV_32F, 1, 0, 3);

    const int yMargin = fh / 10;
    std::vector<double> colEdge(fw, 0.0);
    for (int x = 0; x < fw; ++x) {
        for (int y = yMargin; y < fh - yMargin; ++y) {
            colEdge[x] += std::abs(sobelX.at<float>(y, x));
        }
    }

    // 平滑化
    const int sk = std::max(3, fw / 200);
    std::vector<double> colSmooth(fw, 0.0);
    for (int x = sk; x < fw - sk; ++x) {
        double s = 0;
        for (int k = -sk; k <= sk; ++k) s += colEdge[x + k];
        colSmooth[x] = s / (2 * sk + 1);
    }

    // ピーク検出
    double colMax = *std::max_element(colSmooth.begin(), colSmooth.end());
    if (colMax <= 0) return false;

    struct Peak { int pos; double val; };
    std::vector<Peak> colPeaks;
    const int minPeakGap = std::max(5, fw / 80);
    for (int x = 5; x < fw - 5; ++x) {
        if (colSmooth[x] > colMax * 0.20 &&
            colSmooth[x] >= colSmooth[x - 1] && colSmooth[x] > colSmooth[x + 1]) {
            if (colPeaks.empty() || x - colPeaks.back().pos > minPeakGap) {
                colPeaks.push_back({x, colSmooth[x]});
            }
        }
    }

    // 最適な左右ペアを探索（幅 = 15〜40% of frame、なるべく中央寄り）
    int bestL = -1, bestR = -1;
    double bestXS = -1;
    for (size_t i = 0; i < colPeaks.size(); ++i) {
        for (size_t j = i + 1; j < colPeaks.size(); ++j) {
            int bw = colPeaks[j].pos - colPeaks[i].pos;
            if (bw < fw * 0.15 || bw > fw * 0.42) continue;

            double cx = (colPeaks[i].pos + colPeaks[j].pos) / 2.0;
            double cScore = std::max(0.0, 1.0 - std::abs(cx - fw * 0.5) / (fw * 0.3));
            double eScore = (colPeaks[i].val + colPeaks[j].val) / (2.0 * colMax);

            double score = cScore * 0.35 + eScore * 0.65;
            if (score > bestXS) {
                bestXS = score;
                bestL = colPeaks[i].pos;
                bestR = colPeaks[j].pos;
            }
        }
    }

    if (bestL < 0) {
        std::cout << "[AutoDetect] Failed: vertical edge pair not found" << std::endl;
        return false;
    }

    int detectedW = bestR - bestL;

    // ---- 2. 水平エッジ行プロファイル (盤面上下端の検出) ----
    cv::Mat sobelY;
    cv::Sobel(gray, sobelY, CV_32F, 0, 1, 3);

    // 検出済み左右範囲内だけを使う
    std::vector<double> rowEdge(fh, 0.0);
    for (int y = 0; y < fh; ++y) {
        for (int x = bestL; x < bestR; ++x) {
            rowEdge[y] += std::abs(sobelY.at<float>(y, x));
        }
    }

    const int skY = std::max(3, fh / 200);
    std::vector<double> rowSmooth(fh, 0.0);
    for (int y = skY; y < fh - skY; ++y) {
        double s = 0;
        for (int k = -skY; k <= skY; ++k) s += rowEdge[y + k];
        rowSmooth[y] = s / (2 * skY + 1);
    }

    double rowMax = *std::max_element(rowSmooth.begin(), rowSmooth.end());
    if (rowMax <= 0) return false;

    std::vector<Peak> rowPeaks;
    const int minRowGap = std::max(5, fh / 50);
    for (int y = 5; y < fh - 5; ++y) {
        if (rowSmooth[y] > rowMax * 0.20 &&
            rowSmooth[y] >= rowSmooth[y - 1] && rowSmooth[y] > rowSmooth[y + 1]) {
            if (rowPeaks.empty() || y - rowPeaks.back().pos > minRowGap) {
                rowPeaks.push_back({y, rowSmooth[y]});
            }
        }
    }

    // アスペクト比 1.7〜2.3 の範囲で最適ペア
    const int minH = static_cast<int>(detectedW * 1.7);
    const int maxH = static_cast<int>(detectedW * 2.3);

    int bestT = -1, bestB = -1;
    double bestYS = -1;
    for (size_t i = 0; i < rowPeaks.size(); ++i) {
        for (size_t j = i + 1; j < rowPeaks.size(); ++j) {
            int bh = rowPeaks[j].pos - rowPeaks[i].pos;
            if (bh < minH || bh > maxH) continue;

            double aspect = static_cast<double>(bh) / detectedW;
            double aScore = 1.0 - std::abs(aspect - 2.0) / 0.3;
            double eScore = (rowPeaks[i].val + rowPeaks[j].val) / (2.0 * rowMax);
            double sScore = static_cast<double>(bh) / fh;

            double score = aScore * 0.4 + eScore * 0.3 + sScore * 0.3;
            if (score > bestYS) {
                bestYS = score;
                bestT = rowPeaks[i].pos;
                bestB = rowPeaks[j].pos;
            }
        }
    }

    if (bestT < 0) {
        std::cout << "[AutoDetect] Failed: horizontal edge pair not found" << std::endl;
        return false;
    }

    int detectedH = bestB - bestT;

    // ---- 3. セルサイズ補正 (なるべく正方形セルに) ----
    int cellW = detectedW / 10;
    int cellH = detectedH / 20;
    int cellSize = (cellW + cellH + 1) / 2;
    int boardW = cellSize * 10;
    int boardH = cellSize * 20;

    // フレーム外にはみ出さないようクランプ
    if (bestL + boardW > fw) boardW = fw - bestL;
    if (bestT + boardH > fh) boardH = fh - bestT;

    // ---- 4. 基準座標系に変換して ScreenConfig に書き込み ----
    double sx = static_cast<double>(config.baseWidth) / fw;
    double sy = static_cast<double>(config.baseHeight) / fh;

    config.boardROI = {
        static_cast<int>(bestL * sx),
        static_cast<int>(bestT * sy),
        static_cast<int>(boardW * sx),
        static_cast<int>(boardH * sy)
    };

    // ---- 5. NEXT / HOLD を盤面から相対推定 ----
    int gap = static_cast<int>(cellSize * 1.5);
    int sideW = cellSize * 5;

    // NEXT: 盤面の右側
    int nextX = bestL + boardW + gap;
    int nextH = static_cast<int>(boardH * 0.85);
    if (nextX + sideW > fw) sideW = fw - nextX;
    config.nextAreaROI = {
        static_cast<int>(nextX * sx),
        static_cast<int>(bestT * sy),
        static_cast<int>(sideW * sx),
        static_cast<int>(nextH * sy)
    };

    // HOLD: 盤面の左側
    int holdW = cellSize * 5;
    int holdX = std::max(0, bestL - gap - holdW);
    int holdH = cellSize * 3;
    config.holdROI = {
        static_cast<int>(holdX * sx),
        static_cast<int>(bestT * sy),
        static_cast<int>(holdW * sx),
        static_cast<int>(holdH * sy)
    };

    // NEXT スロット自動レイアウト
    int slotW = config.nextAreaROI.width - 20;
    int slotH = config.nextAreaROI.height / 5 - 10;
    config.AutoLayoutNextSlots(slotW, slotH, 8, 8);

    std::cout << "[AutoDetect] Board detected: "
              << bestL << "," << bestT << " " << boardW << "x" << boardH
              << " (cell=" << cellSize << "px, aspect="
              << (static_cast<double>(boardH) / std::max(1, boardW)) << ")"
              << std::endl;

    return true;
}

} // namespace vision
