// ============================================================================
// DXGICapturer.h — DXGI Desktop Duplication キャプチャ (Windows 8+)
// ============================================================================
// ■ 概要:
//   IDXGIOutputDuplication::AcquireNextFrame で GPU フレームバッファから
//   直接テクスチャを取得し、CPU 側にステージングコピーして cv::Mat に変換。
//   BitBlt/PrintWindow と比較して 3-5 倍高速 (1-3ms vs 8-12ms @1080p)。
//
// ■ 制限:
//   - Windows 8 / Windows Server 2012 以降でのみ利用可能
//   - 対象ウィンドウ単位ではなくモニタ全体を取得 → ROI でクロップ
//   - セキュリティデスクトップ (UAC) では使用不可
//   - Exclusive fullscreen のゲームでは取得できないことがある
//
// ■ フォールバック:
//   Init() 失敗時は呼び出し側 (CreateCapturer) が GDI 版へ切り替える。
// ============================================================================
#pragma once

#ifdef _WIN32

#include "ICapturer.h"
#include <opencv2/core.hpp>

// D3D11/DXGI ポインタの前方宣言 (ヘッダ汚染防止)
struct ID3D11Device;
struct ID3D11DeviceContext;
struct IDXGIOutputDuplication;
struct ID3D11Texture2D;

namespace vision {

class DXGICapturer : public ICapturer {
public:
    DXGICapturer();
    ~DXGICapturer() override;

    DXGICapturer(const DXGICapturer&) = delete;
    DXGICapturer& operator=(const DXGICapturer&) = delete;

    bool Init(const ScreenConfig& config) override;
    bool InitWithHWND(HWND hwnd) override;

    CaptureResult Capture() override;
    const cv::Mat& CaptureRef() override;

    bool   IsValid() const override;
    HWND   GetHWND() const override;
    int    GetWidth() const override;
    int    GetHeight() const override;
    double GetLastCaptureTimeMs() const override;
    bool   RefreshWindow() override;

private:
    bool InitDXGI();
    void ReleaseDXGI();

    // D3D11/DXGI リソース
    ID3D11Device*           m_d3dDevice   = nullptr;
    ID3D11DeviceContext*    m_d3dContext   = nullptr;
    IDXGIOutputDuplication* m_duplication  = nullptr;
    ID3D11Texture2D*        m_stagingTex  = nullptr;

    // ウィンドウ情報
    HWND m_hwnd      = nullptr;
    int  m_screenW   = 0;  // モニタ全体幅
    int  m_screenH   = 0;  // モニタ全体高
    int  m_windowX   = 0;  // ウィンドウ左上 X (モニタ座標)
    int  m_windowY   = 0;  // ウィンドウ左上 Y
    int  m_width     = 0;  // ウィンドウ幅
    int  m_height    = 0;  // ウィンドウ高

    bool   m_valid  = false;
    bool   m_useClientArea = true;
    double m_lastCaptureTimeMs = 0.0;

    std::wstring m_windowTitle;

    // バッファ
    cv::Mat m_bgrBuffer;

    // ウィンドウ検索 (ScreenCapturer と同じロジック)
    HWND FindTargetWindow(const std::wstring& title);
    void UpdateWindowRect();
};

} // namespace vision

#endif // _WIN32
