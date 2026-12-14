// 大恒 Galaxy 相机封装实现（唯一直接调用 GxIAPI 的文件）。
#include "daheng_camera.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <vector>

#include <GxIAPI.h>

#include "log.h"

namespace dhc {
namespace {

// GX_STATUS 常见错误码说明。
// 这里用数值而不是枚举名，是为了不依赖某个 SDK 版本里 GX_STATUS_LIST 的具体命名。
const char* status_hint(int32_t code) {
    switch (code) {
        case 0:   return "成功";
        case -1:  return "GX_STATUS_ERROR 一般性错误";
        case -2:  return "GX_STATUS_INVALID_PARAMETER 参数非法";
        case -3:  return "GX_STATUS_INVALID_HANDLE 句柄非法";
        case -4:  return "GX_STATUS_INVALID_CALL 调用顺序非法";
        case -5:  return "GX_STATUS_INVALID_ACCESS 无访问权限";
        case -6:  return "GX_STATUS_INVALID_ADDRESS 地址非法";
        case -7:  return "GX_STATUS_INSUFFICIENT_BUFFER 缓冲区不足";
        case -8:  return "GX_STATUS_NOT_IMPLEMENTED 相机不支持该功能";
        case -9:  return "GX_STATUS_NOT_INIT_API SDK 未初始化";
        case -10: return "GX_STATUS_TIMEOUT 超时";
        case -11: return "GX_STATUS_IO_ERROR IO 错误";
        default:  return "未知错误，请对照 GxIAPI.h 中的 GX_STATUS_LIST";
    }
}

std::string status_text(GX_STATUS status) {
    char buf[128];
    std::snprintf(buf, sizeof(buf), "0x%08X (%s)", static_cast<unsigned>(status),
                  status_hint(static_cast<int32_t>(status)));
    return std::string(buf);
}

// 下面的模板包了一层：GXSet/GXGet 的参数类型在不同 SDK 版本里可能是 int32_t / int64_t /
// 具体枚举，模板推导可以自动适配，不用在代码里硬写这些类型名。
template <typename F>
GX_STATUS gx_set_int(GX_DEV_HANDLE h, F id, int64_t value) {
    return GXSetInt(h, id, value);
}

template <typename F>
GX_STATUS gx_set_float(GX_DEV_HANDLE h, F id, double value) {
    return GXSetFloat(h, id, value);
}

template <typename F>
GX_STATUS gx_set_bool(GX_DEV_HANDLE h, F id, bool value) {
    return GXSetBool(h, id, value);
}

template <typename F, typename V>
GX_STATUS gx_set_enum(GX_DEV_HANDLE h, F id, V value) {
    return GXSetEnum(h, id, value);
}

template <typename F>
GX_STATUS gx_get_int(GX_DEV_HANDLE h, F id, int64_t* value) {
    return GXGetInt(h, id, value);
}

template <typename F>
GX_STATUS gx_get_float(GX_DEV_HANDLE h, F id, double* value) {
    return GXGetFloat(h, id, value);
}

template <typename F>
GX_STATUS gx_get_enum(GX_DEV_HANDLE h, F id, int64_t* value) {
    return GXGetEnum(h, id, value);
}

template <typename F>
GX_STATUS gx_get_bool(GX_DEV_HANDLE h, F id, bool* value) {
    return GXGetBool(h, id, value);
}

// 读字符串型特征值（型号、序列号等）：先问长度，再取内容
template <typename F>
bool get_string_feature(GX_DEV_HANDLE h, F id, std::string& out) {
    std::size_t size = 0;
    if (GXGetString(h, id, nullptr, &size) != GX_STATUS_SUCCESS || size == 0) {
        return false;
    }
    std::vector<char> buf(size);
    if (GXGetString(h, id, buf.data(), &size) != GX_STATUS_SUCCESS) {
        return false;
    }
    std::size_t len = 0;
    while (len < buf.size() && buf[len] != '\0') {
        ++len;
    }
    out.assign(buf.data(), len);
    return true;
}

GX_STATUS set_pixel_format(GX_DEV_HANDLE h, PixelFormat format) {
    switch (format) {
        case PixelFormat::Mono8:    return gx_set_enum(h, GX_ENUM_PIXEL_FORMAT, GX_PIXEL_FORMAT_MONO8);
        case PixelFormat::Mono16:   return gx_set_enum(h, GX_ENUM_PIXEL_FORMAT, GX_PIXEL_FORMAT_MONO16);
        case PixelFormat::BayerRG8: return gx_set_enum(h, GX_ENUM_PIXEL_FORMAT, GX_PIXEL_FORMAT_BAYER_RG8);
        case PixelFormat::BayerGR8: return gx_set_enum(h, GX_ENUM_PIXEL_FORMAT, GX_PIXEL_FORMAT_BAYER_GR8);
        case PixelFormat::BayerGB8: return gx_set_enum(h, GX_ENUM_PIXEL_FORMAT, GX_PIXEL_FORMAT_BAYER_GB8);
        case PixelFormat::BayerBG8: return gx_set_enum(h, GX_ENUM_PIXEL_FORMAT, GX_PIXEL_FORMAT_BAYER_BG8);
        case PixelFormat::Rgb8:     return gx_set_enum(h, GX_ENUM_PIXEL_FORMAT, GX_PIXEL_FORMAT_RGB8);
        case PixelFormat::Bgr8:     return gx_set_enum(h, GX_ENUM_PIXEL_FORMAT, GX_PIXEL_FORMAT_BGR8);
        default:                    return GX_STATUS_INVALID_PARAMETER;
    }
}

PixelFormat pixel_format_from_sdk(int64_t value) {
    if (value == static_cast<int64_t>(GX_PIXEL_FORMAT_MONO8))    return PixelFormat::Mono8;
    if (value == static_cast<int64_t>(GX_PIXEL_FORMAT_MONO16))   return PixelFormat::Mono16;
    if (value == static_cast<int64_t>(GX_PIXEL_FORMAT_BAYER_RG8)) return PixelFormat::BayerRG8;
    if (value == static_cast<int64_t>(GX_PIXEL_FORMAT_BAYER_GR8)) return PixelFormat::BayerGR8;
    if (value == static_cast<int64_t>(GX_PIXEL_FORMAT_BAYER_GB8)) return PixelFormat::BayerGB8;
    if (value == static_cast<int64_t>(GX_PIXEL_FORMAT_BAYER_BG8)) return PixelFormat::BayerBG8;
    if (value == static_cast<int64_t>(GX_PIXEL_FORMAT_RGB8))     return PixelFormat::Rgb8;
    if (value == static_cast<int64_t>(GX_PIXEL_FORMAT_BGR8))     return PixelFormat::Bgr8;
    return PixelFormat::Unknown;
}

// 自动曝光 / 自动增益 / 自动白平衡这三个枚举的取值都是 0=off 1=once 2=continuous
std::string auto_mode_text(int64_t value) {
    if (value == static_cast<int64_t>(GX_EXPOSURE_AUTO_OFF))        return "off";
    if (value == static_cast<int64_t>(GX_EXPOSURE_AUTO_ONCE))       return "once";
    if (value == static_cast<int64_t>(GX_EXPOSURE_AUTO_CONTINUOUS)) return "continuous";
    return "off";
}

uint64_t now_ns() {
    return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                     std::chrono::steady_clock::now().time_since_epoch())
                                     .count());
}

// 保证在退出回调时 in_callback_ 一定被减一
struct CallbackGuard {
    std::atomic<int>& counter;
    explicit CallbackGuard(std::atomic<int>& c) : counter(c) { counter.fetch_add(1); }
    ~CallbackGuard() { counter.fetch_sub(1); }
};

}  // namespace

DahengCamera::DahengCamera() = default;

DahengCamera::~DahengCamera() {
    close();
}

bool DahengCamera::list_devices(std::string& err) {
    GX_STATUS status = GXInitLib();
    if (status != GX_STATUS_SUCCESS) {
        err = "GXInit 失败: " + status_text(status) + "\n        请确认已安装大恒 Galaxy 驱动，且 GxIAPI 动态库在 PATH 中";
        return false;
    }

    uint32_t count = 0;
    status = GXUpdateDeviceList(&count, 1000);
    if (status != GX_STATUS_SUCCESS) {
        GXCloseLib();
        err = "GXUpdateDeviceList 失败: " + status_text(status);
        return false;
    }

    DHC_INFO("发现 %u 台大恒设备", static_cast<unsigned>(count));
    for (uint32_t i = 1; i <= count; ++i) {
        GX_DEV_HANDLE handle = nullptr;
        if (GXOpenDeviceByIndex(i, &handle) != GX_STATUS_SUCCESS || handle == nullptr) {
            DHC_WARN("第 %u 台设备打开失败，跳过", static_cast<unsigned>(i));
            continue;
        }
        std::string model, serial, vendor;
        get_string_feature(handle, GX_STRING_DEVICE_MODEL_NAME, model);
        get_string_feature(handle, GX_STRING_DEVICE_SERIAL_NUMBER, serial);
        get_string_feature(handle, GX_STRING_DEVICE_VENDOR_NAME, vendor);
        DHC_INFO("  [%u] %s %s  SN=%s", static_cast<unsigned>(i), vendor.c_str(), model.c_str(), serial.c_str());
        GXCloseDevice(handle);
    }
    GXCloseLib();

    if (count == 0) {
        err = "没有检测到设备：请检查网线/USB3 连接、相机是否上电、驱动是否安装（可用 GalaxyView 先确认）";
        return false;
    }
    return true;
}

bool DahengCamera::open(const CameraConfig& config, std::string& err) {
    if (handle_ != nullptr) {
        err = "相机已经打开，不能重复 open";
        return false;
    }
    config_ = config;
    // 采集帧数上限交给回调判断，保证"采集 N 帧"是精确的 N 帧
    max_frames_ = config.acquire.frame_count > 0 ? static_cast<uint64_t>(config.acquire.frame_count) : 0;

    GX_STATUS status = GXInitLib();
    if (status != GX_STATUS_SUCCESS) {
        err = "GXInit 失败: " + status_text(status) +
              "\n        请确认已安装大恒 Galaxy 驱动，且 GxIAPI 动态库能被找到";
        return false;
    }
    inited_ = true;

    uint32_t count = 0;
    status = GXUpdateDeviceList(&count, static_cast<uint32_t>(config.acquire.timeout_ms));
    if (status != GX_STATUS_SUCCESS) {
        err = "GXUpdateDeviceList 失败: " + status_text(status);
        close();
        return false;
    }
    if (count == 0) {
        err = "没有发现大恒相机设备\n"
              "        排查: 1) USB3/GigE 是否接好、相机是否上电\n"
              "              2) 驱动是否安装（GalaxyView 能打开相机说明驱动正常）\n"
              "              3) GigE 相机是否已用大恒网卡配置工具设置好 IP";
        close();
        return false;
    }
    DHC_INFO("发现 %u 台设备，开始选择目标相机", static_cast<unsigned>(count));

    GX_DEV_HANDLE handle = nullptr;
    if (!config.serial.empty()) {
        // 按序列号找：多相机同时接入时最可靠的方式
        for (uint32_t i = 1; i <= count && handle == nullptr; ++i) {
            GX_DEV_HANDLE candidate = nullptr;
            if (GXOpenDeviceByIndex(i, &candidate) != GX_STATUS_SUCCESS || candidate == nullptr) {
                continue;
            }
            std::string serial;
            if (get_string_feature(candidate, GX_STRING_DEVICE_SERIAL_NUMBER, serial) && serial == config.serial) {
                handle = candidate;
            } else {
                GXCloseDevice(candidate);
            }
        }
        if (handle == nullptr) {
            err = "没有找到序列号为 \"" + config.serial + "\" 的设备（可用 --list 查看所有设备序列号）";
            close();
            return false;
        }
    } else {
        if (config.index < 1 || static_cast<uint32_t>(config.index) > count) {
            err = "camera.index = " + std::to_string(config.index) + " 超出范围，当前只有 " +
                  std::to_string(count) + " 台设备（序号从 1 开始）";
            close();
            return false;
        }
        status = GXOpenDeviceByIndex(static_cast<uint32_t>(config.index), &handle);
        if (status != GX_STATUS_SUCCESS || handle == nullptr) {
            err = "打开第 " + std::to_string(config.index) + " 台设备失败: " + status_text(status);
            close();
            return false;
        }
    }
    handle_ = handle;

    get_string_feature(handle_, GX_STRING_DEVICE_MODEL_NAME, model_);
    get_string_feature(handle_, GX_STRING_DEVICE_SERIAL_NUMBER, serial_);
    device_desc_ = model_ + " SN:" + serial_;

    if (!apply_params(config, err)) {
        close();
        return false;
    }
    if (!read_back(err)) {
        close();
        return false;
    }

    DHC_INFO("相机已打开: %s", device_desc_.c_str());
    DHC_INFO("  分辨率    : %u x %u", static_cast<unsigned>(width_), static_cast<unsigned>(height_));
    DHC_INFO("  像素格式  : %s", pixel_format_name(format_));
    DHC_INFO("  触发器    : %s", config_.trigger_mode.value_or("off").c_str());
    return true;
}

bool DahengCamera::apply_params(const CameraConfig& config, std::string& err) {
    (void)err;
    const GX_DEV_HANDLE h = handle_;
    int applied = 0;
    int warned = 0;

    // 单个参数设置失败不致命：打印告警，继续设置剩下的参数，
    // 最后 read_back() 会把相机真实生效的值读回来，保证后续解码用的是真实值。
    auto try_set = [&](GX_STATUS status, const char* what) {
        if (status == GX_STATUS_SUCCESS) {
            ++applied;
            return true;
        }
        ++warned;
        DHC_WARN("设置 %s 失败 %s，沿用相机当前值", what, status_text(status).c_str());
        return false;
    };

    // 1) ROI：先把偏移清零，再改宽高，最后写偏移。
    //    直接改宽高而不清偏移，很多相机因为 "偏移 + 宽 > 最大宽" 会返回参数非法。
    if (config.width || config.height) {
        try_set(gx_set_int(h, GX_INT_OFFSET_X, 0), "offset_x=0");
        try_set(gx_set_int(h, GX_INT_OFFSET_Y, 0), "offset_y=0");
    }
    if (config.width) {
        try_set(gx_set_int(h, GX_INT_WIDTH, *config.width), "width");
    }
    if (config.height) {
        try_set(gx_set_int(h, GX_INT_HEIGHT, *config.height), "height");
    }
    if (config.offset_x || config.offset_y) {
        if (config.offset_x) {
            try_set(gx_set_int(h, GX_INT_OFFSET_X, *config.offset_x), "offset_x");
        }
        if (config.offset_y) {
            try_set(gx_set_int(h, GX_INT_OFFSET_Y, *config.offset_y), "offset_y");
        }
    }

    // 2) 像素格式（注意：改格式会重置宽高，所以放在 ROI 之后）
    if (config.pixel_format) {
        try_set(set_pixel_format(h, *config.pixel_format), "pixel_format");
        // 部分型号切换像素格式后 ROI 会被复位，这里再写一次
        if (config.width) {
            try_set(gx_set_int(h, GX_INT_WIDTH, *config.width), "width(格式切换后重设)");
        }
        if (config.height) {
            try_set(gx_set_int(h, GX_INT_HEIGHT, *config.height), "height(格式切换后重设)");
        }
    }

    // 3) 帧率
    if (config.frame_rate_enable) {
        try_set(gx_set_enum(h, GX_ENUM_ACQUISITION_FRAME_RATE_MODE,
                            *config.frame_rate_enable ? GX_ACQUISITION_FRAME_RATE_MODE_ON
                                                      : GX_ACQUISITION_FRAME_RATE_MODE_OFF),
                "frame_rate_enable");
    }
    if (config.frame_rate) {
        try_set(gx_set_float(h, GX_FLOAT_ACQUISITION_FRAME_RATE, *config.frame_rate), "frame_rate");
    }

    // 4) 曝光
    if (config.exposure_auto) {
        GX_STATUS status = GX_STATUS_INVALID_PARAMETER;
        if (*config.exposure_auto == "off") {
            status = gx_set_enum(h, GX_ENUM_EXPOSURE_AUTO, GX_EXPOSURE_AUTO_OFF);
        } else if (*config.exposure_auto == "once") {
            status = gx_set_enum(h, GX_ENUM_EXPOSURE_AUTO, GX_EXPOSURE_AUTO_ONCE);
        } else {
            status = gx_set_enum(h, GX_ENUM_EXPOSURE_AUTO, GX_EXPOSURE_AUTO_CONTINUOUS);
        }
        try_set(status, "exposure_auto");
    }
    if (config.exposure_time_us) {
        try_set(gx_set_float(h, GX_FLOAT_EXPOSURE_TIME, *config.exposure_time_us), "exposure_time_us");
    }

    // 5) 增益
    if (config.gain_auto) {
        GX_STATUS status = GX_STATUS_INVALID_PARAMETER;
        if (*config.gain_auto == "off") {
            status = gx_set_enum(h, GX_ENUM_GAIN_AUTO, GX_GAIN_AUTO_OFF);
        } else if (*config.gain_auto == "once") {
            status = gx_set_enum(h, GX_ENUM_GAIN_AUTO, GX_GAIN_AUTO_ONCE);
        } else {
            status = gx_set_enum(h, GX_ENUM_GAIN_AUTO, GX_GAIN_AUTO_CONTINUOUS);
        }
        try_set(status, "gain_auto");
    }
    if (config.gain_db) {
        try_set(gx_set_float(h, GX_FLOAT_GAIN, *config.gain_db), "gain_db");
    }

    // 6) 白平衡（只有彩色相机支持，黑白相机会在这里打印告警，属正常现象）
    if (config.white_balance_auto) {
        GX_STATUS status = GX_STATUS_INVALID_PARAMETER;
        if (*config.white_balance_auto == "off") {
            status = gx_set_enum(h, GX_ENUM_BALANCE_WHITE_AUTO, GX_BALANCE_WHITE_AUTO_OFF);
        } else if (*config.white_balance_auto == "once") {
            status = gx_set_enum(h, GX_ENUM_BALANCE_WHITE_AUTO, GX_BALANCE_WHITE_AUTO_ONCE);
        } else {
            status = gx_set_enum(h, GX_ENUM_BALANCE_WHITE_AUTO, GX_BALANCE_WHITE_AUTO_CONTINUOUS);
        }
        try_set(status, "white_balance_auto");
    }
    // 通道增益：先选中 R/G/B 通道，再写 GX_FLOAT_BALANCE_RATIO
    const std::optional<double> ratios[3] = {config.balance_ratio_red, config.balance_ratio_green,
                                             config.balance_ratio_blue};
    const char* ratio_names[3] = {"balance_ratio_red", "balance_ratio_green", "balance_ratio_blue"};
    for (int i = 0; i < 3; ++i) {
        if (!ratios[i]) {
            continue;
        }
        // 用 auto 而不是写死枚举类型名（不同 SDK 版本里这个类型的名字略有差异）
        auto selector = GX_BALANCE_RATIO_SELECTOR_RED;
        if (i == 1) {
            selector = GX_BALANCE_RATIO_SELECTOR_GREEN;
        } else if (i == 2) {
            selector = GX_BALANCE_RATIO_SELECTOR_BLUE;
        }
        try_set(gx_set_enum(h, GX_ENUM_BALANCE_RATIO_SELECTOR, selector), ratio_names[i]);
        try_set(gx_set_float(h, GX_FLOAT_BALANCE_RATIO, *ratios[i]), ratio_names[i]);
    }

    // 7) 图像翻转
    if (config.reverse_x) {
        try_set(gx_set_bool(h, GX_BOOL_REVERSE_X, *config.reverse_x), "reverse_x");
    }
    if (config.reverse_y) {
        try_set(gx_set_bool(h, GX_BOOL_REVERSE_Y, *config.reverse_y), "reverse_y");
    }

    // 8) 触发方式
    if (config.trigger_mode) {
        if (*config.trigger_mode == "software") {
            try_set(gx_set_enum(h, GX_ENUM_TRIGGER_MODE, GX_TRIGGER_MODE_ON), "trigger_mode=on");
            try_set(gx_set_enum(h, GX_ENUM_TRIGGER_SOURCE, GX_TRIGGER_SOURCE_SOFTWARE),
                    "trigger_source=software");
            trigger_software_ = true;
        } else {
            try_set(gx_set_enum(h, GX_ENUM_TRIGGER_MODE, GX_TRIGGER_MODE_OFF), "trigger_mode=off");
            trigger_software_ = false;
        }
    }
    if (config.frame_rate) {
        trigger_fps_ = *config.frame_rate > 0.0 ? *config.frame_rate : 10.0;
    }

    // 9) 采集模式
    if (config.acquisition_mode) {
        try_set(gx_set_enum(h, GX_ENUM_ACQUISITION_MODE,
                            *config.acquisition_mode == "single" ? GX_ACQ_MODE_SINGLE_FRAME
                                                                  : GX_ACQ_MODE_CONTINUOUS),
                "acquisition_mode");
    }

    DHC_INFO("参数下发完成：成功 %d 项，告警 %d 项", applied, warned);
    return true;
}

bool DahengCamera::read_back(std::string& err) {
    int64_t width = 0;
    int64_t height = 0;
    if (gx_get_int(handle_, GX_INT_WIDTH, &width) != GX_STATUS_SUCCESS ||
        gx_get_int(handle_, GX_INT_HEIGHT, &height) != GX_STATUS_SUCCESS) {
        err = "读取相机实际分辨率失败（GXGetInt GX_INT_WIDTH/HEIGHT）";
        return false;
    }
    width_ = static_cast<uint32_t>(width);
    height_ = static_cast<uint32_t>(height);

    int64_t pixel_format = 0;
    if (gx_get_enum(handle_, GX_ENUM_PIXEL_FORMAT, &pixel_format) == GX_STATUS_SUCCESS) {
        format_ = pixel_format_from_sdk(pixel_format);
    }
    if (format_ == PixelFormat::Unknown && config_.pixel_format) {
        format_ = *config_.pixel_format;   // 读不到就用配置里的值兜底
    }
    if (format_ == PixelFormat::Unknown) {
        DHC_WARN("无法识别相机像素格式(0x%llX)，图像将只计数不存盘；请在 yaml 中明确指定 pixel_format",
                 static_cast<unsigned long long>(pixel_format));
    }

    const int bpp = bytes_per_pixel(format_);
    frame_bytes_ = bpp > 0 ? static_cast<std::size_t>(width_) * height_ * static_cast<std::size_t>(bpp) : 0;
    return true;
}

bool DahengCamera::start(std::string& err) {
    if (handle_ == nullptr) {
        err = "相机尚未打开";
        return false;
    }
    if (capturing_.load()) {
        return true;
    }

    // 1) 注册图像回调：回调在 SDK 的线程里执行，只做“拷贝 + 入队”，不能做耗时操作
    GX_STATUS status = GXRegisterCaptureCallback(handle_, this, &DahengCamera::frame_callback);
    if (status != GX_STATUS_SUCCESS) {
        err = "GXRegisterCaptureCallback 失败: " + status_text(status);
        return false;
    }

    // 2) 发送开采命令
    status = GXSendCommand(handle_, GX_COMMAND_ACQUISITION_START);
    if (status != GX_STATUS_SUCCESS) {
        GXUnregisterCaptureCallback(handle_);
        err = "发送 GX_COMMAND_ACQUISITION_START 失败: " + status_text(status);
        return false;
    }

    received_.store(0);
    dropped_.store(0);
    size_mismatch_.store(0);
    capturing_.store(true);

    // 3) 软触发模式下需要一个线程按设定帧率不断发触发命令
    if (trigger_software_) {
        stop_trigger_.store(false);
        trigger_thread_ = std::thread(&DahengCamera::trigger_loop, this);
    }

    DHC_INFO("采集已启动");
    return true;
}

void DahengCamera::trigger_loop() {
    const double fps = trigger_fps_ > 0.0 ? trigger_fps_ : 10.0;
    const auto period = std::chrono::duration_cast<std::chrono::steady_clock::duration>(
        std::chrono::duration<double>(1.0 / fps));
    auto next = std::chrono::steady_clock::now();
    while (!stop_trigger_.load()) {
        if (handle_ != nullptr) {
            GXSendCommand(handle_, GX_COMMAND_TRIGGER_SOFTWARE);
        }
        next += period;
        std::this_thread::sleep_until(next);
    }
}

void DahengCamera::stop() {
    if (!capturing_.exchange(false)) {
        return;
    }

    stop_trigger_.store(true);
    if (trigger_thread_.joinable()) {
        trigger_thread_.join();
    }

    if (handle_ != nullptr) {
        GXSendCommand(handle_, GX_COMMAND_ACQUISITION_STOP);
        GXUnregisterCaptureCallback(handle_);
    }

    // 等 SDK 回调线程退出，避免析构时还在往队列里写
    for (int i = 0; i < 400 && in_callback_.load() > 0; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    if (in_callback_.load() > 0) {
        DHC_WARN("等待 SDK 回调退出超时，仍可能有 %d 个回调在执行", in_callback_.load());
    }
    DHC_INFO("采集已停止");
}

void DahengCamera::close() {
    stop();
    if (handle_ != nullptr) {
        GXCloseDevice(handle_);
        handle_ = nullptr;
    }
    if (inited_) {
        GXCloseLib();
        inited_ = false;
    }
}

void GX_STDC DahengCamera::frame_callback(GX_FRAME_CALLBACK_PARAM* param) {
    if (param == nullptr || param->pUserParam == nullptr) {
        return;
    }
    static_cast<DahengCamera*>(param->pUserParam)->on_frame(param);
}

void DahengCamera::on_frame(GX_FRAME_CALLBACK_PARAM* param) {
    CallbackGuard guard(in_callback_);

    // 只用到三个字段：pImgBuf / nImgSize / pUserParam。
    // 不依赖 status、nWidth 等字段，是为了减少对 SDK 结构体版本的依赖。
    if (param->pImgBuf == nullptr || param->nImgSize <= 0) {
        return;
    }
    // 已经采够设定帧数：后面的帧直接丢，不再计数（这样"采集 N 帧"就是精确的 N 帧）
    if (max_frames_ > 0 && received_.load() >= max_frames_) {
        return;
    }
    const std::size_t size = static_cast<std::size_t>(param->nImgSize);
    if (frame_bytes_ != 0 && size != frame_bytes_) {
        if (size_mismatch_.fetch_add(1) == 0) {
            DHC_WARN("帧数据大小 %zu 与预期 %zu 不一致（%u x %u, %s），该帧被丢弃",
                     size, frame_bytes_, static_cast<unsigned>(width_), static_cast<unsigned>(height_),
                     pixel_format_name(format_));
        }
        return;
    }

    Frame frame;
    frame.data.resize(size);
    std::memcpy(frame.data.data(), param->pImgBuf, size);
    frame.width = width_;
    frame.height = height_;
    frame.format = format_;
    frame.timestamp_ns = now_ns();
    frame.index = received_.fetch_add(1) + 1;

    if (queue_.push(std::move(frame))) {
        dropped_.fetch_add(1);
    }
}

CameraConfig DahengCamera::actual() const {
    CameraConfig config = config_;
    if (handle_ == nullptr) {
        return config;
    }

    int64_t int_value = 0;
    double float_value = 0.0;
    bool bool_value = false;

    if (gx_get_int(handle_, GX_INT_WIDTH, &int_value) == GX_STATUS_SUCCESS) {
        config.width = static_cast<int>(int_value);
    }
    if (gx_get_int(handle_, GX_INT_HEIGHT, &int_value) == GX_STATUS_SUCCESS) {
        config.height = static_cast<int>(int_value);
    }
    if (gx_get_int(handle_, GX_INT_OFFSET_X, &int_value) == GX_STATUS_SUCCESS) {
        config.offset_x = static_cast<int>(int_value);
    }
    if (gx_get_int(handle_, GX_INT_OFFSET_Y, &int_value) == GX_STATUS_SUCCESS) {
        config.offset_y = static_cast<int>(int_value);
    }
    if (gx_get_enum(handle_, GX_ENUM_PIXEL_FORMAT, &int_value) == GX_STATUS_SUCCESS) {
        const PixelFormat format = pixel_format_from_sdk(int_value);
        if (format != PixelFormat::Unknown) {
            config.pixel_format = format;
        }
    }
    if (gx_get_enum(handle_, GX_ENUM_ACQUISITION_MODE, &int_value) == GX_STATUS_SUCCESS) {
        config.acquisition_mode =
            int_value == static_cast<int64_t>(GX_ACQ_MODE_SINGLE_FRAME) ? "single" : "continuous";
    }
    if (gx_get_enum(handle_, GX_ENUM_TRIGGER_MODE, &int_value) == GX_STATUS_SUCCESS) {
        config.trigger_mode = int_value == static_cast<int64_t>(GX_TRIGGER_MODE_OFF) ? "off" : "software";
    }
    if (gx_get_float(handle_, GX_FLOAT_ACQUISITION_FRAME_RATE, &float_value) == GX_STATUS_SUCCESS) {
        config.frame_rate = float_value;
    }
    if (gx_get_enum(handle_, GX_ENUM_ACQUISITION_FRAME_RATE_MODE, &int_value) == GX_STATUS_SUCCESS) {
        config.frame_rate_enable = int_value == static_cast<int64_t>(GX_ACQUISITION_FRAME_RATE_MODE_ON);
    }
    if (gx_get_enum(handle_, GX_ENUM_EXPOSURE_AUTO, &int_value) == GX_STATUS_SUCCESS) {
        config.exposure_auto = auto_mode_text(int_value);
    }
    if (gx_get_float(handle_, GX_FLOAT_EXPOSURE_TIME, &float_value) == GX_STATUS_SUCCESS) {
        config.exposure_time_us = float_value;
    }
    if (gx_get_enum(handle_, GX_ENUM_GAIN_AUTO, &int_value) == GX_STATUS_SUCCESS) {
        config.gain_auto = auto_mode_text(int_value);
    }
    if (gx_get_float(handle_, GX_FLOAT_GAIN, &float_value) == GX_STATUS_SUCCESS) {
        config.gain_db = float_value;
    }
    if (gx_get_enum(handle_, GX_ENUM_BALANCE_WHITE_AUTO, &int_value) == GX_STATUS_SUCCESS) {
        config.white_balance_auto = auto_mode_text(int_value);
    }
    if (gx_get_bool(handle_, GX_BOOL_REVERSE_X, &bool_value) == GX_STATUS_SUCCESS) {
        config.reverse_x = bool_value;
    }
    if (gx_get_bool(handle_, GX_BOOL_REVERSE_Y, &bool_value) == GX_STATUS_SUCCESS) {
        config.reverse_y = bool_value;
    }
    return config;
}

}  // namespace dhc
