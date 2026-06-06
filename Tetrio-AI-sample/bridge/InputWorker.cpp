// ============================================================================
// InputWorker.cpp — 非同期入力ワーカー実装
// ============================================================================
#include "InputWorker.h"

#include <iostream>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

namespace bridge {

// ============================================================================
// コンストラクタ / デストラクタ
// ============================================================================
InputWorker::InputWorker()
    : m_keySender(DefaultKeySender) {}

InputWorker::~InputWorker() {
    Stop();
}

// ============================================================================
// スレッド管理
// ============================================================================
void InputWorker::Start() {
    if (m_running.load()) return;
    m_running.store(true);
    m_thread = std::thread(&InputWorker::ThreadLoop, this);
    std::cout << "[InputWorker] Started" << std::endl;
}

void InputWorker::Stop() {
    if (!m_running.load()) return;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_running.store(false);
    }
    m_cv.notify_one();
    if (m_thread.joinable()) {
        m_thread.join();
    }
    std::cout << "[InputWorker] Stopped" << std::endl;
}

// ============================================================================
// タスク投入
// ============================================================================
void InputWorker::Submit(const InputTask& task) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_queue.push_back(task);
    m_cv.notify_one();
}

void InputWorker::Submit(const std::vector<GameKey>& keys, int tapMs, int gapMs) {
    InputTask task;
    task.keys = keys;
    task.tapDurationMs = tapMs;
    task.gapMs = gapMs;
    Submit(task);
}

int InputWorker::PendingTasks() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return static_cast<int>(m_queue.size());
}

void InputWorker::ClearQueue() {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_queue.clear();
}

// ============================================================================
// ワーカースレッド本体
// ============================================================================
void InputWorker::ThreadLoop() {
    while (m_running.load()) {
        InputTask task;

        // キューからタスクを取得
        {
            std::unique_lock<std::mutex> lock(m_mutex);
            m_cv.wait(lock, [this] {
                return !m_queue.empty() || !m_running.load();
            });
            if (!m_running.load()) break;
            if (m_queue.empty()) continue;

            task = std::move(m_queue.front());
            m_queue.pop_front();
        }

        // キーシーケンス実行
        for (size_t i = 0; i < task.keys.size(); ++i) {
            if (!m_running.load()) break;

            GameKey key = task.keys[i];

            // Key down
            m_keySender(key, true);
            std::this_thread::sleep_for(std::chrono::milliseconds(task.tapDurationMs));

            // Key up
            m_keySender(key, false);

            // キー間ギャップ（最後のキーの後は不要）
            if (i + 1 < task.keys.size()) {
                std::this_thread::sleep_for(std::chrono::milliseconds(task.gapMs));
            }
        }
    }
}

// ============================================================================
// デフォルトキー送信 (Windows SendInput)
// ============================================================================
// TETR.IO のキー配置 (ユーザー環境のコンフィグ準拠):
//   Left      = VK_LEFT
//   Right     = VK_RIGHT
//   SoftDrop  = VK_DOWN
//   HardDrop  = VK_SPACE
//   RotateCW  = 'X'       ← ユーザーの設定では UP 矢印ではなく X のみ
//   RotateCCW = 'Z'
//   Rotate180 = 'A'
//   Hold      = 'C'
void InputWorker::DefaultKeySender(GameKey key, bool down) {
#ifdef _WIN32
    WORD vk = 0;
    switch (key) {
        case GameKey::Left:      vk = VK_LEFT;   break;
        case GameKey::Right:     vk = VK_RIGHT;  break;
        case GameKey::SoftDrop:  vk = VK_DOWN;   break;
        case GameKey::HardDrop:  vk = VK_SPACE;  break;
        case GameKey::RotateCW:  vk = 'X';       break;
        case GameKey::RotateCCW: vk = 'Z';       break;
        case GameKey::Rotate180: vk = 'A';       break;
        case GameKey::Hold:      vk = 'C';       break;
    }

    if (vk == 0) return;

    INPUT input = {};
    input.type = INPUT_KEYBOARD;
    input.ki.wVk = vk;
    input.ki.wScan = static_cast<WORD>(MapVirtualKeyW(vk, MAPVK_VK_TO_VSC));
    input.ki.dwFlags = down ? 0 : KEYEVENTF_KEYUP;
    // 拡張キー (矢印キー) のみ KEYEVENTF_EXTENDEDKEY が必要
    if (vk == VK_LEFT || vk == VK_RIGHT || vk == VK_UP || vk == VK_DOWN) {
        input.ki.dwFlags |= KEYEVENTF_EXTENDEDKEY;
    }
    input.ki.time = 0;
    input.ki.dwExtraInfo = 0;

    SendInput(1, &input, sizeof(INPUT));
#else
    // Linux: no-op (キー入力はデバッグログのみ)
    (void)key;
    (void)down;
#endif
}

} // namespace bridge
