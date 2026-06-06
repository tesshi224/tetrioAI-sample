// ============================================================================
// BoardAnalyzer.h — 盤面解析・Next/Hold識別
// ============================================================================
// ■ 役割:
//   1. キャプチャ画像から 10×20 グリッドを切り出す
//   2. 各セルが「空(0)」「ブロック(1)」かを判定 → 2次元配列
//   3. Next ミノ (最大5個) をテンプレートマッチング or 色相で識別
//   4. Hold ミノ を同様に識別
//
// ■ 設計方針:
//   - cv::Mat の ROI (サブマトリクス) を活用してコピーを最小化
//   - 色空間変換は一度だけ行い、使い回す
//   - ScreenConfig のパラメータで座標・閾値を完全制御
//   - テンプレートマッチングはオプション（テンプレ画像がなくても動く）
//
// ■ セル判定アルゴリズム (3段階フォールバック):
//   Stage 1: グレースケール輝度 → 閾値以下なら「空」(最速)
//   Stage 2: HSV 彩度 → 低すぎれば「空」
//   Stage 3: HSV 色相 → ミノ種別まで識別 (色付き判定)
// ============================================================================
#pragma once

#include <vector>
#include <array>
#include <string>
#include <cstdint>
#include <opencv2/core.hpp>

namespace vision {

struct ScreenConfig;

// ============================================================================
// ミノ識別結果
// ============================================================================
// 前回フェーズで定義した MinoType と対応
enum class MinoID : int {
    I = 0, J = 1, L = 2, O = 3, T = 4, S = 5, Z = 6,
    None    = 7,    // 空 / 未識別
    Unknown = 8,    // ブロックだが種別不明
    Garbage = 9,    // おじゃまブロック (灰色)
};

// ============================================================================
// 落下中ミノ（現在ピース）情報
// ============================================================================
// AnalyzeBoard() が盤面から「浮いている色付き 4 セル」を連結成分として検出し、
// ミノ種別・位置・回転を推定して埋める。検出できなければ valid=false。
// 値は AI 側の座標系（Board::y=0 が最下段）で格納する。
struct CurrentPieceInfo {
    MinoID type = MinoID::None;
    int    x    = 0;
    int    y    = 0;
    int    rot  = 0;
    bool   valid = false;
};

// ============================================================================
// BoardBits — ビットボード盤面
// ============================================================================
// row=0 が最下段。各要素の下位 10bit (col0=bit9..col9=bit0) が占有状態。
// AI 側の Board::line と同じレイアウト (BitForCol = 1 << (WIDTH-1-x))。
// VisionBridge::ConvertBoard() は memcpy 1 発で Board::line に流し込める。
// 盤面解析で「落下中ミノ」を分離した後の「スタックのみ」の状態を保持する。
struct BoardBits {
    static constexpr int HEIGHT = 22;  // src/TetrisAI.h の Board::HEIGHT と揃える
    static constexpr int WIDTH  = 10;
    std::array<uint32_t, HEIGHT> line = {};
    int stackHeight = 0;               // 最上段の非空行番号 + 1 (空盤なら 0)
};

// ============================================================================
// 盤面解析結果
// ============================================================================
struct BoardState {
    // 盤面: board[row][col]  (row=0 が最下段, row=19 が最上段)
    // 値: 0 = 空, 1 = ブロック
    std::vector<std::vector<int>> grid;

    // 色付き盤面（オプション）: ミノ種別まで識別
    // colorGrid[row][col] = MinoID
    std::vector<std::vector<MinoID>> colorGrid;

    // ビットボード版（Phase 2.5）: VisionBridge がそのまま Board::line に書ける
    BoardBits boardBits;

    // Next ミノ (最大5個)
    std::array<MinoID, 5> next = {
        MinoID::None, MinoID::None, MinoID::None, MinoID::None, MinoID::None
    };
    int nextCount = 0;

    // Hold ミノ
    MinoID hold = MinoID::None;

    // 落下中ミノ（盤面から分離した 4 連結成分から推定）
    CurrentPieceInfo currentPiece;

    // メタ情報
    double analyzeTimeMs = 0.0;
    bool   valid = false;
};

// ============================================================================
// BoardAnalyzer
// ============================================================================
class BoardAnalyzer {
public:
    BoardAnalyzer();
    ~BoardAnalyzer();

    // コピー禁止
    BoardAnalyzer(const BoardAnalyzer&) = delete;
    BoardAnalyzer& operator=(const BoardAnalyzer&) = delete;

    // ----------------------------------------------------------------
    // 初期化
    // ----------------------------------------------------------------
    // config: 座標・閾値パラメータ
    void Init(const ScreenConfig& config);

    // テンプレート画像をロード（オプション）
    // テンプレがなくても色相ベースで動作する
    bool LoadTemplates(const ScreenConfig& config);

    // ----------------------------------------------------------------
    // 解析実行
    // ----------------------------------------------------------------
    // fullFrame: ScreenCapturer が返す BGR 画像全体
    // 戻り値:    解析結果
    BoardState Analyze(const cv::Mat& fullFrame);

    // 個別解析（必要に応じて単独呼び出し可能）
    void AnalyzeBoard(const cv::Mat& fullFrame, BoardState& out);
    void AnalyzeNext(const cv::Mat& fullFrame, BoardState& out);
    void AnalyzeHold(const cv::Mat& fullFrame, BoardState& out);

    // ----------------------------------------------------------------
    // 自動 ROI 検出
    // ----------------------------------------------------------------
    // キャプチャ画像からボード領域を自動検出し、config の ROI を更新する。
    // 成功時 true を返す。NEXT/HOLD も盤面位置から推定する。
    static bool AutoDetectROI(const cv::Mat& fullFrame, ScreenConfig& config);

    // ----------------------------------------------------------------
    // デバッグ用: 中間結果へのアクセス
    // ----------------------------------------------------------------
    const cv::Mat& GetBoardROI()  const { return m_boardCrop; }
    const cv::Mat& GetBoardGray() const { return m_boardGray; }
    const cv::Mat& GetBoardHSV()  const { return m_boardHSV; }

private:
    // ---- 設定 (ScreenConfig からコピー) ----
    struct Config {
        cv::Rect boardRect;
        int cols = 10;
        int rows = 20;
        double cellSampleRX = 0.3;
        double cellSampleRY = 0.3;
        int emptyThreshold  = 40;
        int saturationMin   = 50;  // ユーザー仕様: S<50 は背景扱い
        int valueMin        = 50;  // ユーザー仕様: V<50 は背景扱い
        double matchThreshold = 0.70;

        cv::Rect nextAreaRect;
        struct NextSlotRect {
            cv::Rect roi;
            int minoSize;
        };
        std::array<NextSlotRect, 5> nextSlots;
        cv::Rect holdRect;

        struct HueRange { int low; int high; };
        std::array<HueRange, 7> hueRanges;
    };
    Config m_cfg;

    // ---- テンプレート画像 ----
    bool m_hasTemplates = false;
    std::array<cv::Mat, 7> m_templates;      // グレースケール
    std::array<cv::Mat, 7> m_templatesSmall; // Next用縮小版

    // ---- 中間バッファ (フレームごとに使い回し) ----
    cv::Mat m_boardCrop;   // 盤面ROI切り出し (BGR)
    cv::Mat m_boardGray;   // グレースケール
    cv::Mat m_boardHSV;    // HSV

    // ---- 内部関数 ----
    // セル判定: 輝度ベース
    int  ClassifyCellGray(const cv::Mat& grayROI) const;

    // セル判定: HSVベース (MinoID まで返す)
    MinoID ClassifyCellHSV(const cv::Mat& hsvROI) const;

    // テンプレートマッチングでミノ種別を識別
    MinoID MatchTemplate(const cv::Mat& region) const;

    // Next/Hold向けの統合識別（テンプレ + 色相ヒストグラム）
    MinoID ClassifyPieceRegion(const cv::Mat& region) const;
    MinoID ClassifyHueHistogram(const cv::Mat& hsvRegion) const;

    // スケーリング適用済み Rect → cv::Rect 変換
    static cv::Rect ToCvRect(int x, int y, int w, int h);
};

} // namespace vision
