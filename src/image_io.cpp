// 图像存盘实现：Bayer 去马赛克 + 手写 24 位 BMP。
#include "image_io.h"

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <vector>

#include "log.h"

namespace dhc {
namespace image_io {
namespace {

// Bayer 2x2 排列：下标 = (y%2)*2 + (x%2)，值 0=R 1=G 2=B
using BayerLayout = std::array<uint8_t, 4>;

bool bayer_layout(PixelFormat format, BayerLayout& layout) {
    switch (format) {
        case PixelFormat::BayerRG8:   // RGGB
            layout = {0, 1, 1, 2};
            return true;
        case PixelFormat::BayerGR8:   // GRBG
            layout = {1, 0, 2, 1};
            return true;
        case PixelFormat::BayerGB8:   // GBRG
            layout = {1, 2, 0, 1};
            return true;
        case PixelFormat::BayerBG8:   // BGGR
            layout = {2, 1, 1, 0};
            return true;
        default:
            return false;
    }
}

// 双线性去马赛克。
// 对每个像素：它自己的颜色通道直接取原值，另外两个通道用 8 邻域里同色像素的平均值
// （红/蓝缺失绿色时是 4 个邻居求平均，缺失另一个色度时是 2 个对角邻居求平均，
//  正是标准双线性插值的结果，只是写起来比 4 种模式分别展开更短）。
void demosaic_bilinear(const uint8_t* src, int width, int height, const BayerLayout& layout,
                       std::vector<uint8_t>& bgr) {
    bgr.resize(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 3u);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const std::size_t index = static_cast<std::size_t>(y) * width + x;
            const int own = layout[(y & 1) * 2 + (x & 1)];

            int sum[3] = {0, 0, 0};
            int count[3] = {0, 0, 0};
            for (int dy = -1; dy <= 1; ++dy) {
                const int ny = y + dy;
                if (ny < 0 || ny >= height) {
                    continue;
                }
                for (int dx = -1; dx <= 1; ++dx) {
                    if (dx == 0 && dy == 0) {
                        continue;
                    }
                    const int nx = x + dx;
                    if (nx < 0 || nx >= width) {
                        continue;
                    }
                    const int channel = layout[(ny & 1) * 2 + (nx & 1)];
                    sum[channel] += src[static_cast<std::size_t>(ny) * width + nx];
                    ++count[channel];
                }
            }

            uint8_t rgb[3];
            for (int channel = 0; channel < 3; ++channel) {
                if (channel == own) {
                    rgb[channel] = src[index];
                } else if (count[channel] > 0) {
                    rgb[channel] = static_cast<uint8_t>(sum[channel] / count[channel]);
                } else {
                    rgb[channel] = src[index];
                }
            }
            bgr[index * 3 + 0] = rgb[2];
            bgr[index * 3 + 1] = rgb[1];
            bgr[index * 3 + 2] = rgb[0];
        }
    }
}

// 统一转换成 24bit BGR（BMP 内部就是 BGR 顺序）
bool to_bgr24(const Frame& frame, std::vector<uint8_t>& bgr, std::string& err) {
    const std::size_t pixels = static_cast<std::size_t>(frame.width) * frame.height;
    const std::size_t need = pixels * 3u;
    if (pixels == 0 || frame.data.empty()) {
        err = "空帧";
        return false;
    }

    const int bpp = bytes_per_pixel(frame.format);
    if (bpp <= 0) {
        err = std::string("不支持的像素格式: ") + pixel_format_name(frame.format);
        return false;
    }
    if (frame.data.size() < pixels * static_cast<std::size_t>(bpp)) {
        err = "帧数据长度不足";
        return false;
    }

    const uint8_t* src = frame.data.data();
    switch (frame.format) {
        case PixelFormat::Mono8: {
            bgr.resize(need);
            for (std::size_t i = 0; i < pixels; ++i) {
                bgr[i * 3 + 0] = src[i];
                bgr[i * 3 + 1] = src[i];
                bgr[i * 3 + 2] = src[i];
            }
            return true;
        }
        case PixelFormat::Mono16: {
            // 16bit 取高字节显示；大端存储（GigE 常见），若图像明显异常可改用 src[i*2+1]
            bgr.resize(need);
            for (std::size_t i = 0; i < pixels; ++i) {
                const uint8_t v = src[i * 2];
                bgr[i * 3 + 0] = v;
                bgr[i * 3 + 1] = v;
                bgr[i * 3 + 2] = v;
            }
            return true;
        }
        case PixelFormat::Bgr8: {
            bgr.assign(src, src + need);
            return true;
        }
        case PixelFormat::Rgb8: {
            bgr.resize(need);
            for (std::size_t i = 0; i < pixels; ++i) {
                bgr[i * 3 + 0] = src[i * 3 + 2];
                bgr[i * 3 + 1] = src[i * 3 + 1];
                bgr[i * 3 + 2] = src[i * 3 + 0];
            }
            return true;
        }
        default: {
            BayerLayout layout {};
            if (!bayer_layout(frame.format, layout)) {
                err = std::string("不支持的像素格式: ") + pixel_format_name(frame.format);
                return false;
            }
            demosaic_bilinear(src, static_cast<int>(frame.width), static_cast<int>(frame.height), layout, bgr);
            return true;
        }
    }
}

void put_u16(std::vector<uint8_t>& out, uint16_t value) {
    out.push_back(static_cast<uint8_t>(value & 0xFF));
    out.push_back(static_cast<uint8_t>((value >> 8) & 0xFF));
}

void put_u32(std::vector<uint8_t>& out, uint32_t value) {
    out.push_back(static_cast<uint8_t>(value & 0xFF));
    out.push_back(static_cast<uint8_t>((value >> 8) & 0xFF));
    out.push_back(static_cast<uint8_t>((value >> 16) & 0xFF));
    out.push_back(static_cast<uint8_t>((value >> 24) & 0xFF));
}

}  // namespace

bool save_bmp(const std::string& path, const Frame& frame, std::string& err) {
    if (!frame.valid()) {
        err = "无效帧";
        return false;
    }

    std::vector<uint8_t> bgr;
    if (!to_bgr24(frame, bgr, err)) {
        return false;
    }

    const uint32_t width = frame.width;
    const uint32_t height = frame.height;
    const uint32_t row_bytes = width * 3u;
    const uint32_t padding = (4u - (row_bytes % 4u)) % 4u;
    const uint32_t row_stride = row_bytes + padding;
    const uint32_t image_size = row_stride * height;
    const uint32_t file_size = 14u + 40u + image_size;

    std::vector<uint8_t> header;
    header.reserve(54);
    header.push_back('B');
    header.push_back('M');
    put_u32(header, file_size);
    put_u16(header, 0);   // 保留
    put_u16(header, 0);   // 保留
    put_u32(header, 54);  // 像素数据偏移

    put_u32(header, 40);              // BITMAPINFOHEADER 大小
    put_u32(header, width);
    put_u32(header, height);          // 正数 = 自下而上存
    put_u16(header, 1);               // planes
    put_u16(header, 24);              // 位深
    put_u32(header, 0);               // 不压缩
    put_u32(header, image_size);
    put_u32(header, 2835);            // 72 DPI
    put_u32(header, 2835);
    put_u32(header, 0);
    put_u32(header, 0);

    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if (!file) {
        err = "无法创建文件 " + path;
        return false;
    }
    file.write(reinterpret_cast<const char*>(header.data()), static_cast<std::streamsize>(header.size()));

    // BMP 的行是从下往上存的，所以倒着写
    const std::vector<uint8_t> pad(padding, 0);
    for (int row = static_cast<int>(height) - 1; row >= 0; --row) {
        const std::size_t offset = static_cast<std::size_t>(row) * row_bytes;
        file.write(reinterpret_cast<const char*>(bgr.data() + offset), static_cast<std::streamsize>(row_bytes));
        if (padding > 0) {
            file.write(reinterpret_cast<const char*>(pad.data()), static_cast<std::streamsize>(pad.size()));
        }
    }
    if (!file) {
        err = "写入文件失败 " + path;
        return false;
    }
    return true;
}

bool save_raw(const std::string& path, const Frame& frame, std::string& err) {
    if (!frame.valid()) {
        err = "无效帧";
        return false;
    }
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if (!file) {
        err = "无法创建文件 " + path;
        return false;
    }
    file.write(reinterpret_cast<const char*>(frame.data.data()),
               static_cast<std::streamsize>(frame.data.size()));
    if (!file) {
        err = "写入文件失败 " + path;
        return false;
    }
    return true;
}

}  // namespace image_io
}  // namespace dhc
