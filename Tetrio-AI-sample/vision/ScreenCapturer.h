// ============================================================================
// ScreenCapturer.h — Windows ウィンドウキャプチャ (GDI BitBlt)
// ============================================================================
// ■ 設計方針:
//   - 特定のウィンドウ (TETR.IO) を HWND で掴み、BitBlt で高速キャプチャ
//   - キャプチャ結果は cv::Mat (BGR) で返す
//   - BGRA → BGR 変換は行うが、それ以外のコピーは最小限
//   - HDC / HBITMAP はクラス内で使い回し（毎フレーム再確保しない）
//
// ■ パフォーマンス:
//   - BitBlt は GPU支援なしの場合 ~1ms / frame (1920x1080)
//   - PrintWindow はもう少し安全だが遅い（DWM composited window向け）
//   - DXGI Desktop Duplication は最速だがセットアップが重い
//   → まず BitBlt で実装し、必要に応じて切り替え可能な設計に
//
// ■ 注意:
//   - このコードは Windows 専用 (#ifdef _WIN32 でガード)
//   - OpenCV の highgui (cv::imshow) も Windows で動作確認済み
// ============================================================================
#pragma once

#ifdef _WIN32

#include <string>
#include <opencv2/core.hpp>

// Windows ヘッダは .cpp 側でのみ include（ヘッダ汚染防止）
// ここでは前方宣言的に HWND 等の型を使うために最小限の定義
struct HWND__;
typedef HWND__* HWND;
struct HDC__;
typedef HDC__* HDC;
struct HBITMAP__;
typedef HBITMAP__* HBITMAP;

namespace vision {

struct ScreenConfig; // 前方宣言

// ============================================================================
// CaptureResult — キャプチャ結果
// ============================================================================
struct CaptureResult {
    cv::Mat image;          // BGR画像 (参照ではなく実体)
    bool    success = false;
    int     width   = 0;
    int     height  = 0;
    double  captureTimeMs = 0.0;  // キャプチャ所要時間
};

// ============================================================================
// ScreenCapturer
// ============================================================================
class ScreenCapturer {
public:
    ScreenCapturer();
    ~ScreenCapturer();

    // コピー禁止
    ScreenCapturer(const ScreenCapturer&) = delete;
    ScreenCapturer& operator=(const ScreenCapturer&) = delete;

    // ----------------------------------------------------------------
    // 初期化: ウィンドウを検索して掴む
    // ----------------------------------------------------------------
    // windowTitle: FindWindow に渡すウィンドウタイトル (部分一致で検索)
    // 戻り値: true = ウィンドウが見つかった
    bool Init(const std::wstring& windowTitle);
    bool Init(const ScreenConfig& config);

    // HWND を直接指定して初期化
    bool InitWithHWND(HWND hwnd);

    // ----------------------------------------------------------------
    // キャプチャ実行
    // ----------------------------------------------------------------
    // 戻り値の CaptureResult.image は内部バッファへの参照ではなく
    // clone() したものを返す（スレッド安全 + 解析側で自由に加工可能）
    CaptureResult Capture();

    // 内部バッファへの直接参照（コピー回避したい高速パス用）
    // ※ 次の Capture() で上書きされるので注意
    const cv::Mat& CaptureRef();

    // ----------------------------------------------------------------
    // 状態取得
    // ----------------------------------------------------------------
    bool   IsValid() const;       // ウィンドウが有効か
    HWND   GetHWND() const;
    int    GetWidth() const;
    int    GetHeight() const;
    double GetLastCaptureTimeMs() const;

    // ----------------------------------------------------------------
    // ウィンドウ再検索
    // ----------------------------------------------------------------
    // ウィンドウが閉じられた場合などに再検索
    bool RefreshWindow();

private:
    // Windows GDI リソース
    HWND    m_hwnd        = nullptr;
    HDC     m_hdcWindow   = nullptr;
    HDC     m_hdcMemory   = nullptr;
    HBITMAP m_hBitmap     = nullptr;
    HBITMAP m_hBitmapOld  = nullptr;

    // 内部バッファ
    cv::Mat m_buffer;      // BGRA (BitBlt の出力)
    cv::Mat m_bgrBuffer;   // BGR  (変換後)

    // 状態
    int     m_width  = 0;
    int     m_height = 0;
    bool    m_valid  = false;
    double  m_lastCaptureTimeMs = 0.0;

    // 設定キャッシュ
    std::wstring m_windowTitle;
    bool m_useClientArea = true;

    // 内部関数
    bool AllocateGDIResources(int width, int height);
    void ReleaseGDIResources();
    HWND FindTargetWindow(const std::wstring& title);
};

} // namespace vision

#endif // _WIN32
