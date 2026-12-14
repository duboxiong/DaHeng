// 一帧图像的描述。
//
// 这里刻意不依赖 GxIAPI.h：SDK 的像素格式枚举值在回调线程里被转换成 dhc::PixelFormat，
// 后续的存盘 / 处理代码完全不用关心大恒 SDK，方便以后换相机或做算法。
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace dhc {

enum class PixelFormat {
    Unknown = 0,
    Mono8,      // 8bit 灰度
    Mono16,     // 16bit 灰度（存图时取高 8 位）
    BayerRG8,   // RGGB
    BayerGR8,   // GRBG
    BayerGB8,   // GBRG
    BayerBG8,   // BGGR
    Rgb8,
    Bgr8,
};

inline const char* pixel_format_name(PixelFormat pf) {
    switch (pf) {
        case PixelFormat::Mono8:    return "Mono8";
        case PixelFormat::Mono16:   return "Mono16";
        case PixelFormat::BayerRG8: return "BayerRG8";
        case PixelFormat::BayerGR8: return "BayerGR8";
        case PixelFormat::BayerGB8: return "BayerGB8";
        case PixelFormat::BayerBG8: return "BayerBG8";
        case PixelFormat::Rgb8:     return "RGB8";
        case PixelFormat::Bgr8:     return "BGR8";
        default:                    return "Unknown";
    }
}

// 每个像素占多少字节（用来校验 SDK 回调给出的 nImgSize 是否符合预期）
inline int bytes_per_pixel(PixelFormat pf) {
    switch (pf) {
        case PixelFormat::Mono8:
        case PixelFormat::BayerRG8:
        case PixelFormat::BayerGR8:
        case PixelFormat::BayerGB8:
        case PixelFormat::BayerBG8:
            return 1;
        case PixelFormat::Mono16:
            return 2;
        case PixelFormat::Rgb8:
        case PixelFormat::Bgr8:
            return 3;
        default:
            return 0;
    }
}

struct Frame {
    std::vector<uint8_t> data;      // 从 SDK 缓冲区拷贝出来的独立内存，可跨线程传递
    uint32_t width = 0;
    uint32_t height = 0;
    PixelFormat format = PixelFormat::Unknown;
    uint64_t index = 0;             // 本次运行中收到的第几帧（从 1 开始）
    uint64_t timestamp_ns = 0;      // 主机收到该帧的时刻（steady_clock，单位 ns）

    bool valid() const {
        return !data.empty() && width > 0 && height > 0 && format != PixelFormat::Unknown;
    }
};

}  // namespace dhc
