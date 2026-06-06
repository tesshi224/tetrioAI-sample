// ============================================================================
// ScreenConfig.h — 座標・閾値・ROIパラメータの一元管理
// ============================================================================
// ■ 設計方針:
//   - 全ての「マジックナンバー」をここに集約
//   - 解像度やウィンドウ位置が変わっても、ここだけ変えれば済む
//   - バイブコーディング用に constexpr + static で高速アクセス
//   - JSON/INI読み込みへの拡張ポイントも用意
//
// ■ 座標系:
//   - Tetrio のウィンドウ内ローカル座標（左上が原点）
//   - ROI (Region of Interest) は cv::Rect 互換の {x, y, width, height}
//
// ■ 対象:
//   - TETR.IO (デスクトップ版) を想定
//   - 解像度 1920x1080 でのデフォルト値を設定
//   - 他の解像度はスケーリング係数で対応
// ============================================================================
#pragma once

#include <string>
#include <array>

namespace vision {

// ============================================================================
// Rect: cv::Rect に依存せずパラメータだけ保持する軽量構造体
// ============================================================================
struct Rect {
    int x      = 0;
    int y      = 0;
    int width  = 0;
    int height = 0;
};

// ============================================================================
// Point: 2D座標
// ============================================================================
struct Point {
    int x = 0;
    int y = 0;
};

// ============================================================================
// ScreenConfig — 全パラメータの集約クラス
// ============================================================================
// ■ 使い方:
//   1. ScreenConfig cfg;              // デフォルト値で生成
//   2. cfg.windowTitle = L"TETR.IO";  // ウィンドウ名を変更
//   3. cfg.SetScale(0.75);            // 75%スケーリング
//   4. cfg.LoadFromFile("config.json"); // ファイルから読み込み（将来拡張）
//
// ■ パラメータ調整のコツ:
//   cv::imshow でキャプチャ画像を表示し、座標をマウスで確認しながら調整
// ============================================================================
struct ScreenConfig {

    // ================================================================
    // ウィンドウ設定
    // ================================================================
    std::wstring windowTitle = L"TETR.IO";  // FindWindow 用タイトル
    std::wstring windowClass = L"";         // 空ならタイトルで検索

    // ================================================================
    // キャプチャ設定
    // ================================================================
    int captureIntervalMs = 16;  // キャプチャ間隔 (ms)。16 ≈ 60fps
    bool useClientArea    = true; // true: クライアント領域のみキャプチャ

    // キャプチャバックエンド:
    //   "auto" = DXGI を優先し失敗時 GDI にフォールバック
    //   "dxgi" = DXGI Desktop Duplication を強制（最速、Windows 8+）
    //   "gdi"  = GDI BitBlt/PrintWindow を強制（互換性優先）
    std::string captureBackend = "auto";

    // 盤面の遷移中（ライン消去アニメーション等）に連続して食い違うフレーム数が
    // これ以上になったら新しい盤面として採用する。それまでは前回の解釈を返す。
    int stabilityThreshold = 2;

    // ================================================================
    // 解像度 & スケーリング
    // ================================================================
    // 基準解像度（以下の全座標はこの解像度で定義）
    int baseWidth  = 1920;
    int baseHeight = 1080;

    // 実際のウィンドウ解像度（キャプチャ時に自動検出）
    int actualWidth  = 1920;
    int actualHeight = 1080;

    // スケーリング係数（SetScale で一括変更）
    double scaleX = 1.0;
    double scaleY = 1.0;

    // ================================================================
    // 盤面 (Board) ROI — 10列 × 20行のグリッド領域
    // ================================================================
    // TETR.IO 1920x1080 (40 LINES モード、2026春のデフォルトスキン) の実測値。
    // 盤面の左上角と右下角のピクセル座標。縦:横 ≒ 2:1 の 10×20 グリッド。
    // 正確な値は calibration_tool で上書きすること。
    Rect boardROI = { 720, 72, 490, 920 };

    // 個別セルサイズ（boardROI から自動計算）
    // cellWidth  = 490 / 10 = 49
    // cellHeight = 920 / 20 = 46
    int boardCols = 10;
    int boardRows = 20;

    // セル内のサンプリング領域（セルの端を避けて中央部分だけ見る）
    // 背景写真が透けるスキン + グリッド線のノイズを避けるため中央 55% を見る。
    double cellSampleRatioX = 0.55;
    double cellSampleRatioY = 0.55;

    // ================================================================
    // NEXT ミノ ROI — 最大5個分の領域
    // ================================================================
    static constexpr int MAX_NEXT = 5;

    // Next領域全体（大枠）: 盤面右側の縦長ダークパネル
    Rect nextAreaROI = { 1280, 72, 260, 780 };

    // 各Nextスロットの相対オフセット（nextAreaROI.x/y からの相対）。
    // TETR.IO の現行レイアウトは 5 個すべて等サイズで縦に並ぶ
    //（旧コードの「1 個目だけ大きい」は誤り）。
    struct NextSlot {
        Rect roi;         // nextAreaROI 内のローカル座標
        int  minoSize;    // テンプレートマッチング時の期待サイズ
    };
    std::array<NextSlot, MAX_NEXT> nextSlots = {{
        { { 10,   8, 240, 140 }, 72 },  // NEXT 1
        { { 10, 162, 240, 140 }, 72 },  // NEXT 2
        { { 10, 316, 240, 140 }, 72 },  // NEXT 3
        { { 10, 470, 240, 140 }, 72 },  // NEXT 4
        { { 10, 624, 240, 140 }, 72 },  // NEXT 5
    }};

    // ================================================================
    // HOLD ミノ ROI
    // ================================================================
    // 盤面左側のダークパネル。NEXT と同じ意匠で縁取りされている。
    Rect holdROI = { 380, 72, 260, 140 };

    // ================================================================
    // 色判定閾値
    // ================================================================
    // セルが「空」か「ブロック」かの判定（グレースケール輝度平均）
    // 背景写真が透ける暗いスキンに対応するため 40 → 55 に引き上げ。
    int emptyThresholdGray = 55;

    // HSV空間での判定（色相ベース識別用）
    // ユーザー仕様 (TETR.IO デフォルトスキン): S<50 または V<50 は背景扱い。
    int blockSaturationMin = 50;
    int blockValueMin      = 50;

    // ================================================================
    // テンプレートマッチング設定
    // ================================================================
    std::string templateDir = "templates/";  // テンプレート画像ディレクトリ
    double matchThreshold   = 0.82;          // 0.70 は誤認多し → 0.82 に引き上げ

    // テンプレート画像ファイル名
    // ミノ種類: I=0, J=1, L=2, O=3, T=4, S=5, Z=6
    std::array<std::string, 7> minoTemplateFiles = {{
        "mino_I.png",
        "mino_J.png",
        "mino_L.png",
        "mino_O.png",
        "mino_T.png",
        "mino_S.png",
        "mino_Z.png",
    }};

    // ================================================================
    // ミノ色定義 (HSV Hue 範囲)
    // ================================================================
    // TETR.IO のデフォルトスキン色 (HSV の H)
    // テンプレートマッチングが使えない場合のフォールバック
    struct HueRange {
        int low;
        int high;
    };
    // I=シアン, J=青, L=オレンジ, O=黄, T=紫, S=緑, Z=赤
    // TETR.IO 2026 デフォルトスキンでの実測値（画像分析に基づく）。
    // Z は low > high の場合「ラップ」(low..180 と 0..high) として扱うこと。
    // 色相範囲の外にある場合は Unknown 扱い。
    std::array<HueRange, 7> minoHueRanges = {{
        {  85,  95 },   // I: 鮮シアン
        { 108, 122 },   // J: 青
        {   8,  18 },   // L: オレンジ
        {  22,  32 },   // O: 黄
        { 138, 152 },   // T: 紫
        {  55,  75 },   // S: 緑
        { 170,   5 },   // Z: 赤 (ラップ: 170..180 + 0..5)
    }};

    // ================================================================
    // デバッグ設定
    // ================================================================
    bool debugDraw       = true;   // cv::imshow にデバッグ描画を重ねるか
    bool debugShowGrid   = true;   // グリッド線を描画
    bool debugShowROI    = true;   // ROI枠を描画
    bool debugShowValues = false;  // セル値をテキスト描画
    int  debugFontScale  = 1;     // フォントスケール

    // ================================================================
    // ユーティリティ関数
    // ================================================================

    // スケーリング一括適用
    void SetScale(double sx, double sy) {
        scaleX = sx;
        scaleY = sy;
    }
    void SetScale(double s) { SetScale(s, s); }

    // 基準座標をスケーリングして返す
    int ScaleX(int x) const { return static_cast<int>(x * scaleX); }
    int ScaleY(int y) const { return static_cast<int>(y * scaleY); }

    Rect ScaleRect(const Rect& r) const {
        return {
            ScaleX(r.x), ScaleY(r.y),
            ScaleX(r.width), ScaleY(r.height)
        };
    }

    // 実解像度に合わせてスケーリングを自動設定
    void AutoScale(int windowWidth, int windowHeight) {
        actualWidth  = windowWidth;
        actualHeight = windowHeight;
        scaleX = static_cast<double>(windowWidth)  / baseWidth;
        scaleY = static_cast<double>(windowHeight) / baseHeight;
    }

    // セルサイズ取得
    double CellWidth()  const { return ScaleX(boardROI.width)  / static_cast<double>(boardCols); }
    double CellHeight() const { return ScaleY(boardROI.height) / static_cast<double>(boardRows); }

    // (col, row) → ピクセル座標（盤面ROI内ローカル）
    Point CellToPixel(int col, int row) const {
        return {
            static_cast<int>(col * CellWidth()),
            static_cast<int>(row * CellHeight())
        };
    }

    // ファイル永続化 (OpenCV cv::FileStorage / YAML)
    // 戻り値: 成功したら true
    // - LoadFromFile: 存在しない/壊れたファイルなら false を返し、現在値を維持
    // - SaveToFile: 書き込み失敗時は false を返す
    // 実装は ScreenConfig.cpp (OpenCV 依存)
    bool LoadFromFile(const std::string& path);
    bool SaveToFile(const std::string& path) const;

    // NEXT スロットを Rect から等分計算で自動生成するユーティリティ。
    // calibration_tool が 1 個分の高さを指定して 5 スロットを一発で作るのに使う。
    void AutoLayoutNextSlots(int slotWidth, int slotHeight, int topMargin, int gap);
};

} // namespace vision
