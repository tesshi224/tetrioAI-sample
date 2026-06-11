// ============================================================================
// coord_test.cpp — Vision の SeparateFallingPiece が返す anchor 座標が
// AI の PIECE_SHAPES アンカー (Board::Collision/LockMino が期待する px,py) と
// 一致するかを検証する。
//
// 手順:
//  1. AI 座標系である型・回転・(px,py) を決める
//  2. その形状を grid (row=0=最下段) に描画
//  3. Vision の MatchPieceShape ロジックを再現し anchorX/anchorY を復元
//  4. 復元した anchor が元の (px,py) と一致するか確認
// ============================================================================
#include "TetrisAI.h"
#include <iostream>
#include <vector>
#include <algorithm>
#include <climits>
#include <utility>

// Vision の FALLING_SHAPES と同一 (= PIECE_SHAPES)
extern const PieceShape PIECE_SHAPES[7][4];

// Vision NormalizeCells / MatchPieceShape の再現
static std::pair<int,int> NormalizeCells(std::vector<std::pair<int,int>>& cells) {
    int mnX = INT_MAX, mnY = INT_MAX;
    for (auto& p : cells) { mnX = std::min(mnX, p.first); mnY = std::min(mnY, p.second); }
    for (auto& p : cells) { p.first -= mnX; p.second -= mnY; }
    std::sort(cells.begin(), cells.end());
    return {mnX, mnY};
}

// comp: (row,col) 4セル  → anchorX/anchorY/rot を復元
// (修正版 MatchPieceShape のロジックを反映)
static bool MatchPieceShape(const std::vector<std::pair<int,int>>& comp, int pieceType,
                            int& outAnchorX, int& outAnchorY, int& outRot) {
    if (comp.size() != 4) return false;
    std::vector<std::pair<int,int>> compXY;
    for (auto& p : comp) compXY.emplace_back(p.second, p.first); // (col,row)=(x,y)
    auto compOff = NormalizeCells(compXY);
    bool found = false; int bestRot=0,bestAX=0,bestAY=0;
    for (int r = 0; r < 4; ++r) {
        std::vector<std::pair<int,int>> shapeXY;
        for (int i = 0; i < 4; ++i)
            shapeXY.emplace_back(PIECE_SHAPES[pieceType][r].cells[i].x,
                                 PIECE_SHAPES[pieceType][r].cells[i].y);
        auto shapeOff = NormalizeCells(shapeXY);
        if (shapeXY != compXY) continue;
        int ax = compOff.first - shapeOff.first;
        int ay = compOff.second - shapeOff.second;
        if (!found || r < bestRot || (r == bestRot && ay > bestAY)) {
            found=true; bestRot=r; bestAX=ax; bestAY=ay;
        }
    }
    if (!found) return false;
    outRot=bestRot; outAnchorX=bestAX; outAnchorY=bestAY;
    return true;
}

int main() {
    int mism = 0, total = 0;
    for (int t = 0; t < 7; ++t) {
        for (int r = 0; r < 4; ++r) {
            // AI 座標で px=4, py=10 に置いた、というセル集合を作る
            int px = 4, py = 10;
            std::vector<std::pair<int,int>> comp; // (row,col)
            for (int i = 0; i < 4; ++i) {
                int cx = px + PIECE_SHAPES[t][r].cells[i].x;
                int cy = py + PIECE_SHAPES[t][r].cells[i].y;
                comp.emplace_back(cy, cx); // (row=y, col=x)
            }
            int ax, ay, rot;
            bool ok = MatchPieceShape(comp, t, ax, ay, rot);
            ++total;
            const char* nm = TetrisUtil::MinoName((MinoType)t);
            if (!ok) {
                std::cout << "[NO MATCH] piece=" << nm << " rot=" << r << "\n";
                ++mism; continue;
            }
            // 復元した (rot, ax, ay) から再構成したセル集合が、
            // 元の comp (=入力した実セル) と完全一致するかを検証する。
            // 対称ミノは rot/y が正規化されるが、占有セルは一致しなければならない。
            std::vector<std::pair<int,int>> recon; // (row,col)
            for (int i = 0; i < 4; ++i) {
                int cx = ax + PIECE_SHAPES[t][rot].cells[i].x;
                int cy = ay + PIECE_SHAPES[t][rot].cells[i].y;
                recon.emplace_back(cy, cx);
            }
            std::sort(recon.begin(), recon.end());
            std::vector<std::pair<int,int>> orig = comp;
            std::sort(orig.begin(), orig.end());
            if (recon != orig) {
                ++mism;
                std::cout << "[CELL MISMATCH] piece=" << nm << " inputRot=" << r
                          << " -> reconstructed cells differ from original"
                          << " (rot=" << rot << " ax=" << ax << " ay=" << ay << ")\n";
            }
        }
    }
    std::cout << "\n==== coord round-trip ====\n";
    std::cout << "total=" << total << " mismatches=" << mism << "\n";
    return 0;
}
