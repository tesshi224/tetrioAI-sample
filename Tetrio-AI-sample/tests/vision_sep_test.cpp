// ============================================================================
// vision_sep_test.cpp
//
// 目的: vision の落下ピース分離 (SeparateFallingPiece / IsComponentFloating)
//       を OpenCV 抜きで再現し、「実機で current が取れない／盤面に幽霊ブロックが
//       残る」状況を定量化する。
//
// 検証する2つの障害モード:
//   (A) 落下ピースがスタックに接地している (浮いていない) と
//       IsComponentFloating==false → 分離されず currentPiece.valid=false。
//       → AI には current が来ず、盤面には4セルの幽霊ブロックが残る。
//   (B) (A) のときブリッジは前フレーム NEXT からスポーン位置を推測して補完するが、
//       盤面には幽霊ブロックが残ったまま → スポーン地点に壁/穴が生まれ
//       PlanKeySequence が破綻する。
// ============================================================================
#include "TetrisAI.h"
#include <iostream>
#include <vector>
#include <set>
#include <algorithm>
#include <climits>
#include <deque>
#include <utility>

// ---- vision の FALLING_SHAPES と同一 (= PIECE_SHAPES) ----
// PIECE_SHAPES を流用する。

// ---- IsComponentFloating (vision/BoardAnalyzer.cpp と同一ロジック) ----
static bool IsComponentFloating(const std::vector<std::pair<int,int>>& comp,
                                const std::vector<std::vector<int>>& grid) {
    std::set<std::pair<int,int>> s(comp.begin(), comp.end());
    for (auto& p : comp) {
        int nr = p.first - 1, nc = p.second;
        if (nr < 0) return false;
        if (s.count({nr,nc})) continue;
        if (grid[nr][nc] != 0) return false;
    }
    return true;
}

// ---- IsComponentRestingOnTop (修正版 BoardAnalyzer.cpp と同一ロジック) ----
static bool IsComponentRestingOnTop(const std::vector<std::pair<int,int>>& comp,
                                    const std::vector<std::vector<int>>& grid) {
    if (grid.empty()) return false;
    const int rows=(int)grid.size(), cols=(int)grid[0].size();
    std::set<std::pair<int,int>> s(comp.begin(), comp.end());
    for (auto& p : comp) {
        int r=p.first,c=p.second;
        if (c<0||c>=cols) return false;
        for (int rr=r+1; rr<rows; ++rr){
            if (s.count({rr,c})) continue;
            if (grid[rr][c]!=0) return false;
        }
    }
    return true;
}

// grid に 1 ピースを (row=0 最下段) で描画
static void PaintPiece(std::vector<std::vector<int>>& grid, MinoType t, int rot, int ax, int ay) {
    for (int i=0;i<4;++i){
        int cx = ax + PIECE_SHAPES[(int)t][rot].cells[i].x;
        int cy = ay + PIECE_SHAPES[(int)t][rot].cells[i].y;
        if (cy>=0 && cy<(int)grid.size() && cx>=0 && cx<(int)grid[0].size())
            grid[cy][cx] = 1;
    }
}

int main(){
    const int ROWS = 20, COLS = 10;          // vision のグリッド寸法
    const char* NM[7] = {"I","J","L","O","T","S","Z"};

    int floatCases = 0, touchCases = 0, touchFixed = 0;

    // 全 7 種・各ピースを「スポーン直後の高さ」に置いた場合に
    // 直下にブロックがあると浮き判定が false になることを示す。
    std::cout << "===== SeparateFallingPiece floating-gate analysis =====\n";
    for (int t = 0; t < 7; ++t) {
        // ケース1: 完全に空の盤面の上部に落下ピース (浮いている)
        {
            std::vector<std::vector<int>> grid(ROWS, std::vector<int>(COLS,0));
            int rot=0, ax=3, ay=17; // 上部
            PaintPiece(grid, (MinoType)t, rot, ax, ay);
            std::vector<std::pair<int,int>> comp;
            for(int i=0;i<4;++i){
                int cx=ax+PIECE_SHAPES[t][rot].cells[i].x;
                int cy=ay+PIECE_SHAPES[t][rot].cells[i].y;
                comp.emplace_back(cy,cx);
            }
            bool fl = IsComponentFloating(comp, grid);
            if (fl) ++floatCases;
            std::cout << NM[t] << " over-empty: floating=" << (fl?"YES":"NO") << "\n";
        }
        // ケース2: 落下ピースの直下にスタックが1段ある (= ピースが接地している)
        {
            std::vector<std::vector<int>> grid(ROWS, std::vector<int>(COLS,0));
            int rot=0, ax=3, ay=1; // 低い位置
            // ピースの占有セルの真下を全部埋める
            std::vector<std::pair<int,int>> comp;
            for(int i=0;i<4;++i){
                int cx=ax+PIECE_SHAPES[t][rot].cells[i].x;
                int cy=ay+PIECE_SHAPES[t][rot].cells[i].y;
                comp.emplace_back(cy,cx);
            }
            // まず床を作る (row 0 全部埋め) → ピースは row>=1
            for(int c=0;c<COLS;++c) grid[0][c]=1;
            PaintPiece(grid,(MinoType)t,rot,ax,ay);
            bool fl  = IsComponentFloating(comp, grid);
            bool top = IsComponentRestingOnTop(comp, grid);
            bool detected = fl || top;  // 修正版の採用条件
            if (!detected) ++touchCases; else ++touchFixed;
            std::cout << NM[t] << " on-floor : floating=" << (fl?"YES":"NO ")
                      << " restingOnTop=" << (top?"YES":"NO ")
                      << " => " << (detected?"DETECTED (fixed)":"MISSED")
                      << "\n";
        }
    }
    std::cout << "\nfloating-detected (over empty)        : " << floatCases << "/7\n";
    std::cout << "touching pieces now DETECTED (fixed)  : " << touchFixed << "/7\n";
    std::cout << "touching pieces still MISSED          : " << touchCases << "/7\n";
    return 0;
}
