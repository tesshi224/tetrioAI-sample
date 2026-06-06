// ============================================================================
// ScreenConfig.cpp — YAML 永続化 (cv::FileStorage) と補助ユーティリティ
// ============================================================================
// ■ 設計方針:
//   - ScreenConfig.h は OpenCV 依存を持たない POD 志向の設定構造体として維持。
//   - 永続化のみこの .cpp で行い、OpenCV (core) をリンクする。
//   - フォーマットは YAML (cv::FileStorage::YAML)。INI より表現力が高く、
//     Windows/Linux 共に OpenCV があれば追加依存なしで読み書きできる。
//   - ファイルが存在しない/壊れている場合は false を返し、呼び出し側は
//     デフォルト値のまま続行できる（クラッシュしない）。
// ============================================================================
#include "ScreenConfig.h"

#include <opencv2/core.hpp>
#include <opencv2/core/persistence.hpp>
#include <iostream>
#include <string>

namespace vision {

namespace {

// cv::FileStorage は std::wstring を直接扱えないので UTF-8 ↔ wide 変換を噛ます。
// Windows 以外では wstring は UTF-32 だが、このプロジェクトの TETR.IO タイトル
// (ASCII) が対象なので単純な 1 バイト変換で十分。
std::string WideToUtf8(const std::wstring& w) {
    std::string out;
    out.reserve(w.size());
    for (wchar_t c : w) {
        if (c < 0x80) {
            out.push_back(static_cast<char>(c));
        } else {
            // 非 ASCII: UTF-8 エンコード（BMP 内に限定）
            if (c < 0x800) {
                out.push_back(static_cast<char>(0xC0 | (c >> 6)));
                out.push_back(static_cast<char>(0x80 | (c & 0x3F)));
            } else {
                out.push_back(static_cast<char>(0xE0 | (c >> 12)));
                out.push_back(static_cast<char>(0x80 | ((c >> 6) & 0x3F)));
                out.push_back(static_cast<char>(0x80 | (c & 0x3F)));
            }
        }
    }
    return out;
}

std::wstring Utf8ToWide(const std::string& s) {
    std::wstring out;
    out.reserve(s.size());
    size_t i = 0;
    while (i < s.size()) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        if (c < 0x80) {
            out.push_back(static_cast<wchar_t>(c));
            ++i;
        } else if ((c & 0xE0) == 0xC0 && i + 1 < s.size()) {
            wchar_t cp = ((c & 0x1F) << 6) |
                         (static_cast<unsigned char>(s[i + 1]) & 0x3F);
            out.push_back(cp);
            i += 2;
        } else if ((c & 0xF0) == 0xE0 && i + 2 < s.size()) {
            wchar_t cp = ((c & 0x0F) << 12) |
                         ((static_cast<unsigned char>(s[i + 1]) & 0x3F) << 6) |
                         (static_cast<unsigned char>(s[i + 2]) & 0x3F);
            out.push_back(cp);
            i += 3;
        } else {
            // 不正なシーケンスはスキップ
            ++i;
        }
    }
    return out;
}

void WriteRect(cv::FileStorage& fs, const std::string& name, const Rect& r) {
    fs << name << "[" << r.x << r.y << r.width << r.height << "]";
}

bool ReadRect(const cv::FileNode& node, Rect& out) {
    if (node.empty() || !node.isSeq() || node.size() < 4) return false;
    out.x      = static_cast<int>(node[0]);
    out.y      = static_cast<int>(node[1]);
    out.width  = static_cast<int>(node[2]);
    out.height = static_cast<int>(node[3]);
    return true;
}

} // namespace

// ============================================================================
// 保存
// ============================================================================
bool ScreenConfig::SaveToFile(const std::string& path) const {
    try {
        cv::FileStorage fs(path, cv::FileStorage::WRITE | cv::FileStorage::FORMAT_YAML);
        if (!fs.isOpened()) {
            std::cerr << "[ScreenConfig] Failed to open for write: " << path << std::endl;
            return false;
        }

        // ---- ウィンドウ ----
        fs << "windowTitle" << WideToUtf8(windowTitle);
        fs << "windowClass" << WideToUtf8(windowClass);

        // ---- キャプチャ ----
        fs << "captureIntervalMs" << captureIntervalMs;
        fs << "useClientArea"     << useClientArea;
        fs << "captureBackend"    << captureBackend;
        fs << "stabilityThreshold" << stabilityThreshold;

        // ---- 解像度 ----
        fs << "baseWidth"  << baseWidth;
        fs << "baseHeight" << baseHeight;

        // ---- ROI ----
        WriteRect(fs, "boardROI",    boardROI);
        WriteRect(fs, "nextAreaROI", nextAreaROI);
        WriteRect(fs, "holdROI",     holdROI);

        fs << "boardCols" << boardCols;
        fs << "boardRows" << boardRows;
        fs << "cellSampleRatioX" << cellSampleRatioX;
        fs << "cellSampleRatioY" << cellSampleRatioY;

        // ---- NEXT スロット ----
        fs << "nextSlots" << "[";
        for (const auto& slot : nextSlots) {
            fs << "{"
               << "roi" << "[" << slot.roi.x << slot.roi.y << slot.roi.width << slot.roi.height << "]"
               << "minoSize" << slot.minoSize
               << "}";
        }
        fs << "]";

        // ---- 閾値 ----
        fs << "emptyThresholdGray" << emptyThresholdGray;
        fs << "blockSaturationMin" << blockSaturationMin;
        fs << "blockValueMin"      << blockValueMin;
        fs << "matchThreshold"     << matchThreshold;
        fs << "templateDir"        << templateDir;

        // ---- 色相 ----
        fs << "minoHueRanges" << "[";
        for (const auto& h : minoHueRanges) {
            fs << "{" << "low" << h.low << "high" << h.high << "}";
        }
        fs << "]";

        fs.release();
        return true;
    } catch (const std::exception& e) {
        std::cerr << "[ScreenConfig] SaveToFile exception: " << e.what() << std::endl;
        return false;
    }
}

// ============================================================================
// 読み込み
// ============================================================================
bool ScreenConfig::LoadFromFile(const std::string& path) {
    try {
        cv::FileStorage fs(path, cv::FileStorage::READ | cv::FileStorage::FORMAT_YAML);
        if (!fs.isOpened()) {
            // ファイル無し = 正常系 (デフォルト値を使う)
            return false;
        }

        // 各フィールドは「存在すれば上書き、なければ現行値を維持」
        auto readString = [&](const char* key, std::string& dst) {
            if (!fs[key].empty()) fs[key] >> dst;
        };
        auto readInt = [&](const char* key, int& dst) {
            if (!fs[key].empty()) dst = static_cast<int>(fs[key]);
        };
        auto readDouble = [&](const char* key, double& dst) {
            if (!fs[key].empty()) dst = static_cast<double>(fs[key]);
        };
        auto readBool = [&](const char* key, bool& dst) {
            if (!fs[key].empty()) {
                int v = static_cast<int>(fs[key]);
                dst = (v != 0);
            }
        };

        // ウィンドウ
        {
            std::string s;
            readString("windowTitle", s);
            if (!s.empty()) windowTitle = Utf8ToWide(s);
            s.clear();
            readString("windowClass", s);
            if (!s.empty()) windowClass = Utf8ToWide(s);
        }

        // キャプチャ
        readInt("captureIntervalMs",   captureIntervalMs);
        readBool("useClientArea",      useClientArea);
        readString("captureBackend",   captureBackend);
        readInt("stabilityThreshold",  stabilityThreshold);

        // 解像度
        readInt("baseWidth",  baseWidth);
        readInt("baseHeight", baseHeight);

        // ROI
        ReadRect(fs["boardROI"],    boardROI);
        ReadRect(fs["nextAreaROI"], nextAreaROI);
        ReadRect(fs["holdROI"],     holdROI);

        readInt("boardCols", boardCols);
        readInt("boardRows", boardRows);
        readDouble("cellSampleRatioX", cellSampleRatioX);
        readDouble("cellSampleRatioY", cellSampleRatioY);

        // NEXT スロット
        {
            cv::FileNode node = fs["nextSlots"];
            if (!node.empty() && node.isSeq()) {
                int i = 0;
                for (auto it = node.begin(); it != node.end() && i < MAX_NEXT; ++it, ++i) {
                    cv::FileNode n = *it;
                    Rect r = nextSlots[i].roi;
                    ReadRect(n["roi"], r);
                    nextSlots[i].roi = r;
                    int ms = nextSlots[i].minoSize;
                    if (!n["minoSize"].empty()) ms = static_cast<int>(n["minoSize"]);
                    nextSlots[i].minoSize = ms;
                }
            }
        }

        // 閾値
        readInt("emptyThresholdGray", emptyThresholdGray);
        readInt("blockSaturationMin", blockSaturationMin);
        readInt("blockValueMin",      blockValueMin);
        readDouble("matchThreshold",  matchThreshold);
        readString("templateDir",     templateDir);

        // 色相
        {
            cv::FileNode node = fs["minoHueRanges"];
            if (!node.empty() && node.isSeq()) {
                int i = 0;
                for (auto it = node.begin(); it != node.end() && i < 7; ++it, ++i) {
                    cv::FileNode n = *it;
                    if (!n["low"].empty())  minoHueRanges[i].low  = static_cast<int>(n["low"]);
                    if (!n["high"].empty()) minoHueRanges[i].high = static_cast<int>(n["high"]);
                }
            }
        }

        fs.release();
        std::cout << "[ScreenConfig] Loaded from: " << path << std::endl;
        return true;
    } catch (const std::exception& e) {
        std::cerr << "[ScreenConfig] LoadFromFile exception: " << e.what() << std::endl;
        return false;
    }
}

// ============================================================================
// NEXT スロット自動レイアウト
// ============================================================================
// nextAreaROI 内に 5 個の等サイズスロットを縦に並べる。
// topMargin: 上端からの余白
// gap:       スロット間の隙間
void ScreenConfig::AutoLayoutNextSlots(int slotWidth, int slotHeight, int topMargin, int gap) {
    const int xMargin = std::max(0, (nextAreaROI.width - slotWidth) / 2);
    for (int i = 0; i < MAX_NEXT; ++i) {
        Rect r;
        r.x      = xMargin;
        r.y      = topMargin + i * (slotHeight + gap);
        r.width  = slotWidth;
        r.height = slotHeight;
        nextSlots[i].roi = r;
        nextSlots[i].minoSize = std::min(slotWidth, slotHeight) * 3 / 5;
    }
}

} // namespace vision
