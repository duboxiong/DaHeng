// 大恒 Galaxy 相机的 C API 封装。
//
// 所有和大恒 SDK 打交道的地方都集中在本类的 .cpp 里：
//   - 设备枚举 / 打开 / 关闭
//   - 把 yaml 里的参数下发给相机（失败只告警，不中断采集）
//   - 注册图像回调，把帧拷贝进 FrameQueue
//   - 启动 / 停止采集
// 这样上层 main 完全看不到 GxIAPI 的细节。
#pragma once

#include <atomic>
#include <cstdint>
#include <string>
#include <thread>

#include "galaxy_api.h"   // 封装了 GxIAPI.h（含 MinGW 需要的兼容处理）

#include "camera_config.h"
#include "frame.h"
#include "frame_queue.h"

namespace dhc {

class DahengCamera {
  public:
    DahengCamera();
    ~DahengCamera();

    DahengCamera(const DahengCamera&) = delete;
    DahengCamera& operator=(const DahengCamera&) = delete;

    // 枚举当前连着的所有设备并打印（对应 --list）
    static bool list_devices(std::string& err);

    // 初始化 SDK、打开设备、下发参数
    bool open(const CameraConfig& config, std::string& err);

    // 注册回调 + 发送开采命令
    bool start(std::string& err);

    // 停止采集（幂等）
    void stop();

    // 关闭设备 + 反初始化 SDK（幂等）
    void close();

    FrameQueue& queue() { return queue_; }

    uint64_t received() const { return received_.load(); }
    uint64_t dropped() const { return dropped_.load(); }

    const std::string& device_desc() const { return device_desc_; }
    uint32_t width() const { return width_; }
    uint32_t height() const { return height_; }
    PixelFormat pixel_format() const { return format_; }

    // 读取相机实际生效的参数（必须在 close() 之前调用）。
    // 供 --dump-config 把“相机真实状态”写回 yaml。
    CameraConfig actual() const;

  private:
    bool apply_params(const CameraConfig& config, std::string& err);
    bool read_back(std::string& err);
    void trigger_loop();

    // SDK 的 C 回调，通过 pUserParam 把 this 传进来
    static void GX_STDC frame_callback(GX_FRAME_CALLBACK_PARAM* param);
    void on_frame(GX_FRAME_CALLBACK_PARAM* param);

    GX_DEV_HANDLE handle_ = nullptr;
    bool inited_ = false;

    CameraConfig config_;               // 打开时的配置副本
    std::atomic<bool> capturing_ {false};
    std::atomic<uint64_t> received_ {0};
    std::atomic<uint64_t> dropped_ {0};
    std::atomic<int> in_callback_ {0};  // 正在执行的回调数量，stop() 时等它归零
    std::atomic<uint64_t> size_mismatch_ {0};

    FrameQueue queue_;

    uint32_t width_ = 0;
    uint32_t height_ = 0;
    PixelFormat format_ = PixelFormat::Unknown;
    std::size_t frame_bytes_ = 0;

    bool trigger_software_ = false;
    double trigger_fps_ = 10.0;
    uint64_t max_frames_ = 0;   // 0 = 不限制；达到上限后回调不再接收新帧
    std::atomic<bool> stop_trigger_ {false};
    std::thread trigger_thread_;

    std::string device_desc_;
    std::string serial_;
    std::string model_;
};

}  // namespace dhc
