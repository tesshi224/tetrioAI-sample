// ============================================================================
// DXGICapturer.cpp — DXGI Desktop Duplication 実装
// ============================================================================
#ifdef _WIN32

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <d3d11.h>
#include <dxgi1_2.h>

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")

#include "DXGICapturer.h"
#include "ScreenCapturer.h"   // CaptureResult 定義
#include "ScreenConfig.h"

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>
#include <chrono>
#include <iostream>

namespace vision {

// ============================================================================
// コンストラクタ / デストラクタ
// ============================================================================
DXGICapturer::DXGICapturer() = default;

DXGICapturer::~DXGICapturer() {
    ReleaseDXGI();
}

// ============================================================================
// DXGI 初期化
// ============================================================================
bool DXGICapturer::InitDXGI() {
    ReleaseDXGI();

    // --- D3D11 デバイス作成 ---
    D3D_FEATURE_LEVEL featureLevel;
    HRESULT hr = D3D11CreateDevice(
        nullptr,                    // デフォルトアダプタ
        D3D_DRIVER_TYPE_HARDWARE,
        nullptr,
        0,                          // フラグなし (デバッグ不要)
        nullptr, 0,                 // フィーチャーレベル自動選択
        D3D11_SDK_VERSION,
        &m_d3dDevice,
        &featureLevel,
        &m_d3dContext
    );
    if (FAILED(hr)) {
        std::cerr << "[DXGICapturer] D3D11CreateDevice failed: 0x"
                  << std::hex << hr << std::dec << std::endl;
        return false;
    }

    // --- DXGI アダプタ → 出力 → OutputDuplication 取得 ---
    IDXGIDevice* dxgiDevice = nullptr;
    hr = m_d3dDevice->QueryInterface(__uuidof(IDXGIDevice), (void**)&dxgiDevice);
    if (FAILED(hr)) {
        std::cerr << "[DXGICapturer] QueryInterface(IDXGIDevice) failed" << std::endl;
        ReleaseDXGI();
        return false;
    }

    IDXGIAdapter* adapter = nullptr;
    hr = dxgiDevice->GetParent(__uuidof(IDXGIAdapter), (void**)&adapter);
    dxgiDevice->Release();
    if (FAILED(hr)) {
        ReleaseDXGI();
        return false;
    }

    // プライマリ出力 (output 0) を取得
    IDXGIOutput* output = nullptr;
    hr = adapter->EnumOutputs(0, &output);
    adapter->Release();
    if (FAILED(hr)) {
        std::cerr << "[DXGICapturer] EnumOutputs(0) failed" << std::endl;
        ReleaseDXGI();
        return false;
    }

    IDXGIOutput1* output1 = nullptr;
    hr = output->QueryInterface(__uuidof(IDXGIOutput1), (void**)&output1);
    output->Release();
    if (FAILED(hr)) {
        std::cerr << "[DXGICapturer] IDXGIOutput1 not available (Windows 8+ required)"
                  << std::endl;
        ReleaseDXGI();
        return false;
    }

    hr = output1->DuplicateOutput(m_d3dDevice, &m_duplication);
    output1->Release();
    if (FAILED(hr)) {
        std::cerr << "[DXGICapturer] DuplicateOutput failed: 0x"
                  << std::hex << hr << std::dec << std::endl;
        ReleaseDXGI();
        return false;
    }

    // --- モニタサイズ取得 ---
    DXGI_OUTDUPL_DESC desc;
    m_duplication->GetDesc(&desc);
    m_screenW = static_cast<int>(desc.ModeDesc.Width);
    m_screenH = static_cast<int>(desc.ModeDesc.Height);

    // --- ステージングテクスチャ作成 (GPU→CPU コピー用) ---
    D3D11_TEXTURE2D_DESC texDesc = {};
    texDesc.Width              = m_screenW;
    texDesc.Height             = m_screenH;
    texDesc.MipLevels          = 1;
    texDesc.ArraySize          = 1;
    texDesc.Format             = DXGI_FORMAT_B8G8R8A8_UNORM;
    texDesc.SampleDesc.Count   = 1;
    texDesc.Usage              = D3D11_USAGE_STAGING;
    texDesc.CPUAccessFlags     = D3D11_CPU_ACCESS_READ;

    hr = m_d3dDevice->CreateTexture2D(&texDesc, nullptr, &m_stagingTex);
    if (FAILED(hr)) {
        std::cerr << "[DXGICapturer] CreateTexture2D (staging) failed" << std::endl;
        ReleaseDXGI();
        return false;
    }

    std::cout << "[DXGICapturer] DXGI initialized: " << m_screenW << "x" << m_screenH
              << std::endl;
    return true;
}

void DXGICapturer::ReleaseDXGI() {
    if (m_stagingTex)  { m_stagingTex->Release();  m_stagingTex  = nullptr; }
    if (m_duplication) { m_duplication->Release(); m_duplication = nullptr; }
    if (m_d3dContext)  { m_d3dContext->Release();  m_d3dContext  = nullptr; }
    if (m_d3dDevice)   { m_d3dDevice->Release();   m_d3dDevice   = nullptr; }
    m_bgrBuffer.release();
}

// ============================================================================
// Init
// ============================================================================
bool DXGICapturer::Init(const ScreenConfig& config) {
    m_useClientArea = config.useClientArea;
    m_windowTitle   = config.windowTitle;

    HWND hwnd = FindTargetWindow(config.windowTitle);
    if (!hwnd) {
        std::wcerr << L"[DXGICapturer] Window not found: "
                   << config.windowTitle << std::endl;
        return false;
    }

    return InitWithHWND(hwnd);
}

bool DXGICapturer::InitWithHWND(HWND hwnd) {
    m_hwnd = hwnd;
    if (!IsWindow(m_hwnd)) {
        m_valid = false;
        return false;
    }

    UpdateWindowRect();

    if (!InitDXGI()) {
        m_valid = false;
        return false;
    }

    m_valid = true;
    std::cout << "[DXGICapturer] Capturing window: "
              << m_width << "x" << m_height
              << " at (" << m_windowX << "," << m_windowY << ")" << std::endl;
    return true;
}

// ============================================================================
// キャプチャ
// ============================================================================
CaptureResult DXGICapturer::Capture() {
    CaptureResult result;
    const cv::Mat& ref = CaptureRef();
    if (ref.empty()) {
        result.success = false;
        return result;
    }
    result.image   = ref.clone();
    result.success = true;
    result.width   = m_width;
    result.height  = m_height;
    result.captureTimeMs = m_lastCaptureTimeMs;
    return result;
}

const cv::Mat& DXGICapturer::CaptureRef() {
    static const cv::Mat empty;

    if (!m_valid || !m_duplication) return empty;

    auto t0 = std::chrono::high_resolution_clock::now();

    // ウィンドウ位置を更新（移動/リサイズ対応）
    UpdateWindowRect();

    // --- フレーム取得 ---
    IDXGIResource* desktopResource = nullptr;
    DXGI_OUTDUPL_FRAME_INFO frameInfo;

    // タイムアウト 0ms: フレームが無ければ即リターン（前回バッファを返す）
    HRESULT hr = m_duplication->AcquireNextFrame(0, &frameInfo, &desktopResource);
    if (hr == DXGI_ERROR_WAIT_TIMEOUT) {
        // 新しいフレームなし → 前回のバッファをそのまま返す
        auto t1 = std::chrono::high_resolution_clock::now();
        m_lastCaptureTimeMs = std::chrono::duration<double, std::milli>(t1 - t0).count();
        return m_bgrBuffer.empty() ? empty : m_bgrBuffer;
    }
    if (FAILED(hr)) {
        // デスクトップモード変更等で再初期化が必要
        if (hr == DXGI_ERROR_ACCESS_LOST) {
            std::cerr << "[DXGICapturer] Access lost, reinitializing..." << std::endl;
            InitDXGI();
        }
        return empty;
    }

    // --- デスクトップテクスチャ → ステージング → CPU マップ ---
    ID3D11Texture2D* desktopTex = nullptr;
    hr = desktopResource->QueryInterface(__uuidof(ID3D11Texture2D), (void**)&desktopTex);
    desktopResource->Release();
    if (FAILED(hr)) {
        m_duplication->ReleaseFrame();
        return empty;
    }

    m_d3dContext->CopyResource(m_stagingTex, desktopTex);
    desktopTex->Release();

    D3D11_MAPPED_SUBRESOURCE mapped;
    hr = m_d3dContext->Map(m_stagingTex, 0, D3D11_MAP_READ, 0, &mapped);
    if (FAILED(hr)) {
        m_duplication->ReleaseFrame();
        return empty;
    }

    // --- ウィンドウ領域だけクロップして BGRA → BGR ---
    // mapped.pData はモニタ全体 (m_screenW × m_screenH) の BGRA ピクセル
    // RowPitch はバイト単位の行ストライド (アラインメントパディング含む)

    // クランプ
    int x0 = std::max(0, m_windowX);
    int y0 = std::max(0, m_windowY);
    int x1 = std::min(m_screenW, m_windowX + m_width);
    int y1 = std::min(m_screenH, m_windowY + m_height);
    int cropW = x1 - x0;
    int cropH = y1 - y0;

    if (cropW <= 0 || cropH <= 0) {
        m_d3dContext->Unmap(m_stagingTex, 0);
        m_duplication->ReleaseFrame();
        return empty;
    }

    // cv::Mat ラッパー (mapped メモリを直接参照、コピーなし)
    cv::Mat fullBGRA(m_screenH, m_screenW, CV_8UC4,
                     mapped.pData, static_cast<size_t>(mapped.RowPitch));

    cv::Rect roi(x0, y0, cropW, cropH);
    cv::Mat windowBGRA = fullBGRA(roi);

    // BGR 変換
    if (m_bgrBuffer.cols != cropW || m_bgrBuffer.rows != cropH) {
        m_bgrBuffer = cv::Mat(cropH, cropW, CV_8UC3);
    }
    cv::cvtColor(windowBGRA, m_bgrBuffer, cv::COLOR_BGRA2BGR);

    m_d3dContext->Unmap(m_stagingTex, 0);
    m_duplication->ReleaseFrame();

    auto t1 = std::chrono::high_resolution_clock::now();
    m_lastCaptureTimeMs = std::chrono::duration<double, std::milli>(t1 - t0).count();

    return m_bgrBuffer;
}

// ============================================================================
// 状態取得
// ============================================================================
bool   DXGICapturer::IsValid() const { return m_valid && IsWindow(m_hwnd); }
HWND   DXGICapturer::GetHWND() const { return m_hwnd; }
int    DXGICapturer::GetWidth() const { return m_width; }
int    DXGICapturer::GetHeight() const { return m_height; }
double DXGICapturer::GetLastCaptureTimeMs() const { return m_lastCaptureTimeMs; }

bool DXGICapturer::RefreshWindow() {
    if (m_windowTitle.empty()) return false;
    HWND hwnd = FindTargetWindow(m_windowTitle);
    if (!hwnd) return false;
    return InitWithHWND(hwnd);
}

// ============================================================================
// ウィンドウ矩形更新
// ============================================================================
void DXGICapturer::UpdateWindowRect() {
    if (!m_hwnd || !IsWindow(m_hwnd)) return;

    RECT rect;
    if (m_useClientArea) {
        // クライアント座標 → スクリーン座標
        GetClientRect(m_hwnd, &rect);
        POINT pt = {0, 0};
        ClientToScreen(m_hwnd, &pt);
        m_windowX = pt.x;
        m_windowY = pt.y;
        m_width   = rect.right  - rect.left;
        m_height  = rect.bottom - rect.top;
    } else {
        GetWindowRect(m_hwnd, &rect);
        m_windowX = rect.left;
        m_windowY = rect.top;
        m_width   = rect.right  - rect.left;
        m_height  = rect.bottom - rect.top;
    }
}

// ============================================================================
// ウィンドウ検索 (ScreenCapturer と同じロジック)
// ============================================================================
struct DXGIEnumWindowData {
    std::wstring targetTitle;
    HWND         result = nullptr;
};

static BOOL CALLBACK DXGIEnumWindowProc(HWND hwnd, LPARAM lParam) {
    auto* data = reinterpret_cast<DXGIEnumWindowData*>(lParam);
    if (!IsWindowVisible(hwnd)) return TRUE;

    wchar_t title[512];
    GetWindowTextW(hwnd, title, 512);
    std::wstring wTitle(title);

    if (wTitle.find(data->targetTitle) != std::wstring::npos) {
        data->result = hwnd;
        return FALSE;
    }
    return TRUE;
}

HWND DXGICapturer::FindTargetWindow(const std::wstring& title) {
    HWND hwnd = FindWindowW(nullptr, title.c_str());
    if (hwnd) return hwnd;

    DXGIEnumWindowData data;
    data.targetTitle = title;
    EnumWindows(DXGIEnumWindowProc, reinterpret_cast<LPARAM>(&data));
    return data.result;
}

} // namespace vision

#endif // _WIN32
