// ============================================================================
// ICapturer.h — キャプチャバックエンド抽象インターフェース
// ============================================================================
// ScreenCapturer (GDI) と DXGICapturer (DXGI Desktop Duplication) を
// 統一的に扱うための軽量インターフェース。
//
// ■ 使い方:
//   std::unique_ptr<ICapturer> cap = CreateCapturer(config);
//   cap->Init(config);
//   auto result = cap->Capture();
// ============================================================================
#pragma once

#ifdef _WIN32

#include <opencv2/core.hpp>
#include <memory>
#include <string>

struct HWND__;
typedef HWND__* HWND;

namespace vision {

struct ScreenConfig;
struct CaptureResult;

// ============================================================================
// ICapturer — バックエンド共通インターフェース
// ============================================================================
class ICapturer {
public:
    virtual ~ICapturer() = default;

    virtual bool Init(const ScreenConfig& config) = 0;
    virtual bool InitWithHWND(HWND hwnd) = 0;

    virtual CaptureResult Capture() = 0;
    virtual const cv::Mat& CaptureRef() = 0;

    virtual bool   IsValid() const = 0;
    virtual HWND   GetHWND() const = 0;
    virtual int    GetWidth() const = 0;
    virtual int    GetHeight() const = 0;
    virtual double GetLastCaptureTimeMs() const = 0;
    virtual bool   RefreshWindow() = 0;
};

// ============================================================================
// ファクトリ: config.captureBackend に応じてバックエンドを選択
//   "auto" → DXGI を試行、失敗時 GDI へフォールバック
//   "dxgi" → DXGI 強制
//   "gdi"  → GDI 強制
// ============================================================================
std::unique_ptr<ICapturer> CreateCapturer(const ScreenConfig& config);

} // namespace vision

#endif // _WIN32
