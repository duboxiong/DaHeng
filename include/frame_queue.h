// SDK 回调线程（生产者） -> 存盘线程（消费者）之间的有界帧队列。
//
// 为什么需要它：大恒 SDK 的图像回调运行在 SDK 自己的线程里，回调函数必须尽快返回，
// 否则会拖慢采集。把拷贝好的帧丢进队列，由另一个线程去做耗时的解码 / 存盘，
// 采集线程就能一直保持满帧率。队列满时丢弃最旧的一帧，保证延迟不会无限增长。
#pragma once

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <deque>
#include <mutex>
#include <utility>

#include "frame.h"

namespace dhc {

class FrameQueue {
  public:
    explicit FrameQueue(std::size_t capacity = 8)
        : capacity_(capacity == 0 ? 1 : capacity) {}

    // 生产者调用：队列已满时丢弃最旧一帧。返回 true 表示本次发生了丢弃。
    // 队列已关闭时返回 false（说明消费者已经不在了，帧被直接丢掉）。
    bool push(Frame&& frame) {
        bool dropped = false;
        {
            std::lock_guard<std::mutex> lock(mtx_);
            if (closed_) {
                return false;
            }
            while (q_.size() >= capacity_) {
                q_.pop_front();
                dropped = true;
            }
            q_.push_back(std::move(frame));
        }
        cv_.notify_one();
        return dropped;
    }

    // 消费者调用：取一帧。队列被关闭且已经排空时返回 false。
    bool pop(Frame& out, int timeout_ms) {
        std::unique_lock<std::mutex> lock(mtx_);
        cv_.wait_for(lock, std::chrono::milliseconds(timeout_ms),
                     [this] { return closed_ || !q_.empty(); });
        if (q_.empty()) {
            return false;
        }
        out = std::move(q_.front());
        q_.pop_front();
        return true;
    }

    // 关闭队列：唤醒所有等待者，之后 push 直接失败
    void close() {
        {
            std::lock_guard<std::mutex> lock(mtx_);
            closed_ = true;
        }
        cv_.notify_all();
    }

    std::size_t size() const {
        std::lock_guard<std::mutex> lock(mtx_);
        return q_.size();
    }

  private:
    mutable std::mutex mtx_;
    std::condition_variable cv_;
    std::deque<Frame> q_;
    std::size_t capacity_;
    bool closed_ = false;
};

}  // namespace dhc
