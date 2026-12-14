// 图像存盘：BMP（自动做 Bayer 去马赛克）与 RAW（原始数据）。
//
// 自己写 BMP 而不是依赖 OpenCV，是为了让这个工程只依赖大恒 SDK，编译门槛最低：
//   - Mono8 / Mono16     -> 直接展开成 24 位灰度图
//   - BayerRG8 等 4 种   -> 双线性去马赛克，输出彩色图
//   - RGB8 / BGR8        -> 转换 / 直出
#pragma once

#include <string>

#include "frame.h"

namespace dhc {
namespace image_io {

// 保存为 24 位 BMP
bool save_bmp(const std::string& path, const Frame& frame, std::string& err);

// 保存原始像素数据（.raw，可以用 Python/OpenCV 的 numpy 再读）
bool save_raw(const std::string& path, const Frame& frame, std::string& err);

}  // namespace image_io
}  // namespace dhc
