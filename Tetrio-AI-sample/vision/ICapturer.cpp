// ============================================================================
// ICapturer.cpp — CreateCapturer ファクトリ実装
// ============================================================================
#ifdef _WIN32

#include "ICapturer.h"
#include "ScreenCapturer.h"
#include "DXGICapturer.h"
#include "ScreenConfig.h"

#include <iostream>
#include <memory>

namespace vision {

// GDI 版を ICapturer に適合させるアダプタ。
// ScreenCapturer は ICapturer を直接継承していない（既存 API を壊さないため）
// ので、ここで薄いラッパーを挟む。
class GDICapturerAdapter : public ICapturer {
public:
    bool Init(const ScreenConfig& config) override { return m_impl.Init(config); }
    bool InitWithHWND(HWND hwnd) override          { return m_impl.InitWithHWND(hwnd); }
    CaptureResult Capture() override               { return m_impl.Capture(); }
    const cv::Mat& CaptureRef() override           { return m_impl.CaptureRef(); }
    bool   IsValid() const override                { return m_impl.IsValid(); }
    HWND   GetHWND() const override                { return m_impl.GetHWND(); }
    int    GetWidth() const override               { return m_impl.GetWidth(); }
    int    GetHeight() const override              { return m_impl.GetHeight(); }
    double GetLastCaptureTimeMs() const override   { return m_impl.GetLastCaptureTimeMs(); }
    bool   RefreshWindow() override                { return m_impl.RefreshWindow(); }
private:
    ScreenCapturer m_impl;
};

std::unique_ptr<ICapturer> CreateCapturer(const ScreenConfig& config) {
    const std::string& backend = config.captureBackend;

    if (backend == "dxgi") {
        auto cap = std::make_unique<DXGICapturer>();
        if (cap->Init(config)) {
            std::cout << "[CreateCapturer] Using DXGI backend" << std::endl;
            return cap;
        }
        std::cerr << "[CreateCapturer] DXGI requested but init failed" << std::endl;
        return nullptr;
    }

    if (backend == "gdi") {
        auto cap = std::make_unique<GDICapturerAdapter>();
        if (cap->Init(config)) {
            std::cout << "[CreateCapturer] Using GDI backend" << std::endl;
            return cap;
        }
        return nullptr;
    }

    // "auto": DXGI を試行し、失敗で GDI にフォールバック
    {
        auto dxgi = std::make_unique<DXGICapturer>();
        if (dxgi->Init(config)) {
            std::cout << "[CreateCapturer] Auto: DXGI succeeded" << std::endl;
            return dxgi;
        }
        std::cout << "[CreateCapturer] Auto: DXGI failed, falling back to GDI"
                  << std::endl;
    }

    auto gdi = std::make_unique<GDICapturerAdapter>();
    if (gdi->Init(config)) {
        std::cout << "[CreateCapturer] Auto: GDI succeeded" << std::endl;
        return gdi;
    }

    std::cerr << "[CreateCapturer] All backends failed" << std::endl;
    return nullptr;
}

} // namespace vision

#endif // _WIN32
