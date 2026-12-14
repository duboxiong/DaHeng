// 存盘线程：从 FrameQueue 里取帧，按 output 配置决定存哪几帧、存什么格式。
#pragma once

#include <atomic>
#include <cstdint>
#include <string>
#include <thread>

#include "camera_config.h"
#include "frame_queue.h"

namespace dhc {

class FrameSaver {
  public:
    FrameSaver(FrameQueue& queue, const CameraConfig::Output& config);
    ~FrameSaver();

    FrameSaver(const FrameSaver&) = delete;
    FrameSaver& operator=(const FrameSaver&) = delete;

    bool start(std::string& err);
    void stop();

    uint64_t saved() const { return saved_.load(); }
    uint64_t failed() const { return failed_.load(); }
    const std::string& directory() const { return dir_; }

  private:
    void run();

    FrameQueue& queue_;
    CameraConfig::Output config_;
    std::string dir_;
    std::thread thread_;
    std::atomic<bool> running_ {false};
    std::atomic<uint64_t> saved_ {0};
    std::atomic<uint64_t> failed_ {0};
    int tick_ = 0;               // 用于 save_interval 计数
    bool limit_warned_ = false;  // max_saved 的提示只打一次
};

}  // namespace dhc
