// ============================================================================
// ScreenCapturer.cpp — Windows GDI BitBlt キャプチャ実装
// ============================================================================
#ifdef _WIN32

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <dwmapi.h>

#include "ScreenCapturer.h"
#include "ScreenConfig.h"

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>
#include <chrono>
#include <iostream>

#pragma comment(lib, "dwmapi.lib")

namespace vision {

// ============================================================================
// コンストラクタ / デストラクタ
// ============================================================================
ScreenCapturer::ScreenCapturer() = default;

ScreenCapturer::~ScreenCapturer() {
    ReleaseGDIResources();
}

// ============================================================================
// 初期化
// ============================================================================
bool ScreenCapturer::Init(const std::wstring& windowTitle) {
    m_windowTitle = windowTitle;

    HWND hwnd = FindTargetWindow(windowTitle);
    if (!hwnd) {
        std::wcerr << L"[ScreenCapturer] Window not found: " << windowTitle << std::endl;
        return false;
    }

    return InitWithHWND(hwnd);
}

bool ScreenCapturer::Init(const ScreenConfig& config) {
    m_useClientArea = config.useClientArea;
    return Init(config.windowTitle);
}

bool ScreenCapturer::InitWithHWND(HWND hwnd) {
    ReleaseGDIResources();

    m_hwnd = hwnd;

    if (!IsWindow(m_hwnd)) {
        std::cerr << "[ScreenCapturer] Invalid HWND" << std::endl;
        m_valid = false;
        return false;
    }

    // ウィンドウサイズ取得
    RECT rect;
    if (m_useClientArea) {
        GetClientRect(m_hwnd, &rect);
    } else {
        GetWindowRect(m_hwnd, &rect);
    }

    m_width  = rect.right  - rect.left;
    m_height = rect.bottom - rect.top;

    if (m_width <= 0 || m_height <= 0) {
        std::cerr << "[ScreenCapturer] Invalid window size: "
                  << m_width << "x" << m_height << std::endl;
        m_valid = false;
        return false;
    }

    // GDI リソース確保
    if (!AllocateGDIResources(m_width, m_height)) {
        m_valid = false;
        return false;
    }

    m_valid = true;
    std::cout << "[ScreenCapturer] Initialized: " << m_width << "x" << m_height << std::endl;
    return true;
}

// ============================================================================
// キャプチャ実行
// ============================================================================
CaptureResult ScreenCapturer::Capture() {
    CaptureResult result;

    const cv::Mat& ref = CaptureRef();
    if (ref.empty()) {
        result.success = false;
        return result;
    }

    // clone() して返す（スレッド安全）
    result.image   = ref.clone();
    result.success = true;
    result.width   = m_width;
    result.height  = m_height;
    result.captureTimeMs = m_lastCaptureTimeMs;
    return result;
}

const cv::Mat& ScreenCapturer::CaptureRef() {
    static const cv::Mat empty;

    if (!m_valid || !IsWindow(m_hwnd)) {
        m_valid = false;
        return empty;
    }

    auto t0 = std::chrono::high_resolution_clock::now();

    // ウィンドウサイズが変わっていないかチェック
    RECT rect;
    if (m_useClientArea) {
        GetClientRect(m_hwnd, &rect);
    } else {
        GetWindowRect(m_hwnd, &rect);
    }

    int newW = rect.right  - rect.left;
    int newH = rect.bottom - rect.top;

    if (newW != m_width || newH != m_height) {
        // リサイズ発生 → GDI リソース再確保
        std::cout << "[ScreenCapturer] Window resized: "
                  << m_width << "x" << m_height << " -> "
                  << newW << "x" << newH << std::endl;
        m_width  = newW;
        m_height = newH;
        if (!AllocateGDIResources(m_width, m_height)) {
            m_valid = false;
            return empty;
        }
    }

    // ---- 1段目: PrintWindow(PW_RENDERFULLCONTENT) ----
    // TETR.IO は Electron/Chromium で DWM 合成なので BitBlt だと黒画面になる。
    // PW_RENDERFULLCONTENT (0x00000002) は Windows 8.1+ で DWM 合成ウィンドウも
    // 正しく取れる。こちらを既定パスにし、BitBlt はフォールバックに回す。
    // SDK によっては未定義の場合があるのでローカルで再定義する。
#ifndef PW_RENDERFULLCONTENT
    constexpr UINT PW_RENDERFULLCONTENT = 0x00000002;
#endif

    BOOL pwResult = PrintWindow(m_hwnd, m_hdcMemory, PW_RENDERFULLCONTENT);

    if (!pwResult) {
        // フォールバック: BitBlt
        HDC hdcSource = nullptr;
        if (m_useClientArea) {
            hdcSource = GetDC(m_hwnd);
        } else {
            hdcSource = GetWindowDC(m_hwnd);
        }

        if (!hdcSource) {
            return empty;
        }

        BOOL bltResult = BitBlt(
            m_hdcMemory,
            0, 0,
            m_width, m_height,
            hdcSource,
            0, 0,
            SRCCOPY
        );

        ReleaseDC(m_hwnd, hdcSource);

        if (!bltResult) {
            // 最後の手段: PW_CLIENTONLY (古い Windows 向け)
            PrintWindow(m_hwnd, m_hdcMemory, 0x00000001 /* PW_CLIENTONLY */);
        }
    }

    // HBITMAP → cv::Mat (BGRA)
    BITMAPINFOHEADER bi = {};
    bi.biSize        = sizeof(BITMAPINFOHEADER);
    bi.biWidth       = m_width;
    bi.biHeight      = -m_height;  // トップダウン
    bi.biPlanes      = 1;
    bi.biBitCount    = 32;
    bi.biCompression = BI_RGB;

    // m_buffer に直接書き込み（コピー回避）
    if (m_buffer.empty() || m_buffer.cols != m_width || m_buffer.rows != m_height) {
        m_buffer = cv::Mat(m_height, m_width, CV_8UC4);
    }

    GetDIBits(
        m_hdcMemory,
        m_hBitmap,
        0, m_height,
        m_buffer.data,
        reinterpret_cast<BITMAPINFO*>(&bi),
        DIB_RGB_COLORS
    );

    // BGRA → BGR
    if (m_bgrBuffer.empty() || m_bgrBuffer.cols != m_width || m_bgrBuffer.rows != m_height) {
        m_bgrBuffer = cv::Mat(m_height, m_width, CV_8UC3);
    }
    cv::cvtColor(m_buffer, m_bgrBuffer, cv::COLOR_BGRA2BGR);

    auto t1 = std::chrono::high_resolution_clock::now();
    m_lastCaptureTimeMs = std::chrono::duration<double, std::milli>(t1 - t0).count();

    return m_bgrBuffer;
}

// ============================================================================
// 状態取得
// ============================================================================
bool   ScreenCapturer::IsValid() const { return m_valid && IsWindow(m_hwnd); }
HWND   ScreenCapturer::GetHWND() const { return m_hwnd; }
int    ScreenCapturer::GetWidth() const { return m_width; }
int    ScreenCapturer::GetHeight() const { return m_height; }
double ScreenCapturer::GetLastCaptureTimeMs() const { return m_lastCaptureTimeMs; }

bool ScreenCapturer::RefreshWindow() {
    if (m_windowTitle.empty()) return false;
    return Init(m_windowTitle);
}

// ============================================================================
// GDI リソース管理
// ============================================================================
bool ScreenCapturer::AllocateGDIResources(int width, int height) {
    ReleaseGDIResources();

    // ウィンドウ DC を一時取得してメモリ DC を作成
    HDC hdcScreen = GetDC(nullptr); // スクリーンDC
    if (!hdcScreen) return false;

    m_hdcMemory = CreateCompatibleDC(hdcScreen);
    if (!m_hdcMemory) {
        ReleaseDC(nullptr, hdcScreen);
        return false;
    }

    m_hBitmap = CreateCompatibleBitmap(hdcScreen, width, height);
    if (!m_hBitmap) {
        DeleteDC(m_hdcMemory);
        m_hdcMemory = nullptr;
        ReleaseDC(nullptr, hdcScreen);
        return false;
    }

    m_hBitmapOld = static_cast<HBITMAP>(SelectObject(m_hdcMemory, m_hBitmap));

    ReleaseDC(nullptr, hdcScreen);

    // cv::Mat バッファも事前確保
    m_buffer    = cv::Mat(height, width, CV_8UC4);
    m_bgrBuffer = cv::Mat(height, width, CV_8UC3);

    return true;
}

void ScreenCapturer::ReleaseGDIResources() {
    if (m_hdcMemory) {
        if (m_hBitmapOld) {
            SelectObject(m_hdcMemory, m_hBitmapOld);
            m_hBitmapOld = nullptr;
        }
        DeleteDC(m_hdcMemory);
        m_hdcMemory = nullptr;
    }
    if (m_hBitmap) {
        DeleteObject(m_hBitmap);
        m_hBitmap = nullptr;
    }
    m_buffer.release();
    m_bgrBuffer.release();
}

// ============================================================================
// ウィンドウ検索
// ============================================================================
// EnumWindows コールバック用構造体
struct EnumWindowData {
    std::wstring targetTitle;
    HWND         result = nullptr;
};

static BOOL CALLBACK EnumWindowProc(HWND hwnd, LPARAM lParam) {
    auto* data = reinterpret_cast<EnumWindowData*>(lParam);

    if (!IsWindowVisible(hwnd)) return TRUE;

    wchar_t title[512];
    GetWindowTextW(hwnd, title, 512);

    std::wstring wTitle(title);

    // 部分一致検索
    if (wTitle.find(data->targetTitle) != std::wstring::npos) {
        data->result = hwnd;
        return FALSE; // 見つかったので列挙中断
    }

    return TRUE;
}

HWND ScreenCapturer::FindTargetWindow(const std::wstring& title) {
    // まず完全一致で検索
    HWND hwnd = FindWindowW(nullptr, title.c_str());
    if (hwnd) return hwnd;

    // 部分一致で列挙検索
    EnumWindowData data;
    data.targetTitle = title;
    EnumWindows(EnumWindowProc, reinterpret_cast<LPARAM>(&data));

    return data.result;
}

} // namespace vision

#endif // _WIN32
