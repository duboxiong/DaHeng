// 与 config/camera.yaml 一一对应的相机参数。
//
// 设计要点：所有“要下发给相机的参数”都是 std::optional。
//   - yaml 里写了    -> 有值，程序会把该值写入相机
//   - yaml 里没写    -> 空，程序不动这一项，相机保持自己的当前值
// 这样配置文件既可以写全，也可以只覆盖关心的几项。
#pragma once

#include <optional>
#include <string>

#include "frame.h"

namespace dhc {

struct CameraConfig {
    // ---------------- 设备选择 ----------------
    int index = 1;          // 设备序号，从 1 开始，对应 GXOpenDeviceByIndex
    std::string serial;     // 非空时按序列号匹配设备（多相机时更可靠，优先于 index）

    // ---------------- 采集参数 ----------------
    std::optional<PixelFormat> pixel_format;
    std::optional<int> width;
    std::optional<int> height;
    std::optional<int> offset_x;
    std::optional<int> offset_y;

    std::optional<std::string> acquisition_mode;    // continuous / single
    std::optional<std::string> trigger_mode;        // off / software
    std::optional<bool> frame_rate_enable;          // 是否启用固定帧率
    std::optional<double> frame_rate;               // fps

    std::optional<std::string> exposure_auto;       // off / once / continuous
    std::optional<double> exposure_time_us;         // 微秒
    std::optional<std::string> gain_auto;           // off / once / continuous
    std::optional<double> gain_db;                  // dB

    std::optional<std::string> white_balance_auto;  // off / once / continuous
    std::optional<double> balance_ratio_red;
    std::optional<double> balance_ratio_green;
    std::optional<double> balance_ratio_blue;

    std::optional<bool> reverse_x;
    std::optional<bool> reverse_y;

    // ---------------- 采集控制 ----------------
    struct Acquire {
        int frame_count = 0;        // 采集多少帧后停止，0 = 一直采集
        double duration_s = 0.0;    // 采集多少秒后停止，0 = 不限时
        int timeout_ms = 3000;      // 枚举设备的超时
        std::size_t queue_size = 8; // 帧队列长度
    } acquire;

    // ---------------- 输出 ----------------
    struct Output {
        std::string dir = "output";
        std::string format = "bmp";   // bmp / raw / none
        int save_interval = 1;        // 每 N 帧存一张
        int max_saved = 50;           // 最多存几张，<=0 表示不限制
        bool print_fps = true;
    } output;

    std::string source_path;    // 本次配置来自哪个文件（日志用）

    // 从 yaml 读取配置。失败时 err 里是直接可以打印给人看的中文说明。
    bool load(const std::string& path, std::string& err);

    // 把当前参数写回 yaml（用于 "程序读取相机实际参数 -> 落盘" 的往返验证）。
    bool dump(const std::string& path, const std::string& header, std::string& err) const;

    // 参数取值是否合法（yaml 读进来之后调用）
    bool validate(std::string& err) const;
};

// 字符串 <-> 枚举转换，配置里用可读的名字而不是数字
bool parse_pixel_format(const std::string& text, PixelFormat& out);

}  // namespace dhc
