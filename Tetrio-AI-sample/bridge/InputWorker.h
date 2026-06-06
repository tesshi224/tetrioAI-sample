// ============================================================================
// InputWorker.h — 非同期入力ワーカー (Phase 4.1)
// ============================================================================
// ■ 役割:
//   メインスレッド (AI 思考 + Vision 解析) とは独立した入力スレッドでキー
//   シーケンスを送信する。AI が次の思考を開始する間もキー入力が継続できる。
//
// ■ 設計:
//   - SPSC キュー (std::deque + std::mutex + std::condition_variable)
//   - Submit() は即座に戻り、入力スレッドが順次消化する
//   - ゲームキーは enum GameKey で抽象化し、Windows API への変換は内部で行う
//   - Windows 依存 (SendInput) は #ifdef _WIN32 ガード内に閉じ込める
//   - Sleep には std::this_thread::sleep_for を使用 (ポータブル + 十分な精度)
// ============================================================================
#pragma once

#include <vector>
#include <deque>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <atomic>
#include <chrono>
#include <functional>

namespace bridge {

// ============================================================================
// ゲームキー定義
// ============================================================================
enum class GameKey : int {
    Left = 0,
    Right,
    SoftDrop,
    HardDrop,
    RotateCW,    // 右回転
    RotateCCW,   // 左回転
    Rotate180,
    Hold,
};

// ============================================================================
// 入力タスク: 順序付きキーシーケンス + タイミング
// ============================================================================
struct InputTask {
    std::vector<GameKey> keys;
    int tapDurationMs = 16;   // 各キーの押下時間 (ms)
    int gapMs         = 16;   // キー間のインターバル (ms)
};

// ============================================================================
// InputWorker
// ============================================================================
class InputWorker {
public:
    InputWorker();
    ~InputWorker();

    InputWorker(const InputWorker&) = delete;
    InputWorker& operator=(const InputWorker&) = delete;

    // ---- ライフサイクル ----
    void Start();
    void Stop();
    bool IsRunning() const { return m_running.load(); }

    // ---- タスク投入 ----
    // Submit() は即座に戻る。ワーカースレッドが順次消化する。
    void Submit(const InputTask& task);
    void Submit(const std::vector<GameKey>& keys, int tapMs = 16, int gapMs = 16);

    // ---- キュー状態 ----
    int  PendingTasks() const;  // キュー内の未消化タスク数
    void ClearQueue();          // 全未消化タスクを破棄

    // ---- キーマッピングカスタマイズ ----
    // GameKey → 実際のキーコード (VK_xxx) の変換テーブル。
    // デフォルトは TETR.IO 標準キー配置。
    using KeySender = std::function<void(GameKey, bool /*down*/)>;
    void SetKeySender(KeySender sender) { m_keySender = std::move(sender); }

private:
    void ThreadLoop();

    std::thread              m_thread;
    std::atomic<bool>        m_running{false};
    mutable std::mutex       m_mutex;
    std::condition_variable  m_cv;
    std::deque<InputTask>    m_queue;

    KeySender m_keySender;

    // デフォルトのキー送信 (Windows SendInput ベース)
    static void DefaultKeySender(GameKey key, bool down);
};

} // namespace bridge
