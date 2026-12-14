// daheng_camera 主程序：
//   读取 yaml -> 打开相机并下发参数 -> 连续采集 -> 存盘 -> 打印统计
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>
#include <thread>

#ifdef _WIN32
#include <windows.h>
#endif

#include "camera_config.h"
#include "daheng_camera.h"
#include "frame_saver.h"
#include "log.h"

using namespace dhc;   // 主程序里直接使用工程内的类型，不再到处写 dhc::

namespace {

const char* kVersion = "1.0.0";

std::atomic<bool> g_stop {false};

void handle_signal(int /*signum*/) {
    g_stop.store(true);
}

#ifdef _WIN32
BOOL WINAPI console_handler(DWORD /*type*/) {
    g_stop.store(true);
    return TRUE;
}
#endif

struct Options {
    std::string config_path;
    bool list = false;
    int frames = -1;
    double duration = -1.0;
    std::string out_dir;
    bool no_save = false;
    std::string dump_path;
    bool help = false;
};

void print_usage() {
    std::printf(
        "\n"
        "daheng_camera %s  —  大恒 Galaxy 相机连续采集示例（yaml 配置参数）\n"
        "\n"
        "用法: daheng_camera [选项]\n"
        "\n"
        "  -c, --config <文件>      配置文件路径（默认 config/camera.yaml）\n"
        "  -l, --list               列出当前连接的相机后退出\n"
        "  -n, --frames <N>         采集 N 帧后停止（覆盖 yaml 里的 acquire.frame_count）\n"
        "  -d, --duration <秒>      采集指定时长后停止（覆盖 acquire.duration_s）\n"
        "  -o, --out <目录>         图像保存目录（覆盖 output.dir）\n"
        "      --no-save            只采集不存盘（等价于 output.format = none）\n"
        "      --dump-config <文件> 采集结束后把相机实际生效的参数写回 yaml\n"
        "  -h, --help               显示本帮助\n"
        "\n"
        "示例:\n"
        "  daheng_camera --list\n"
        "  daheng_camera -c config/camera.yaml -n 100\n"
        "  daheng_camera --dump-config config/camera_actual.yaml\n"
        "\n",
        kVersion);
}

std::string pick_config_path(const char* argv0, const std::string& from_cli) {
    if (!from_cli.empty()) {
        return from_cli;
    }
    std::error_code ec;
    const char* candidates[] = {"config/camera.yaml", "../config/camera.yaml"};
    for (const char* candidate : candidates) {
        if (std::filesystem::exists(candidate, ec)) {
            return candidate;
        }
    }
    // 兜底：可执行文件旁边的 config/camera.yaml
    const auto exe = std::filesystem::absolute(argv0, ec);
    if (!ec && exe.has_parent_path()) {
        const auto beside = exe.parent_path() / "config" / "camera.yaml";
        if (std::filesystem::exists(beside, ec)) {
            return beside.string();
        }
    }
    return "config/camera.yaml";
}

bool parse_args(int argc, char** argv, Options& opt, std::string& err) {
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        auto need_value = [&](const char* name) {
            if (i + 1 >= argc) {
                err = std::string(name) + " 后面需要跟一个参数";
                return false;
            }
            return true;
        };

        if (arg == "-h" || arg == "--help") {
            opt.help = true;
        } else if (arg == "-c" || arg == "--config") {
            if (!need_value("--config")) return false;
            opt.config_path = argv[++i];
        } else if (arg == "-l" || arg == "--list") {
            opt.list = true;
        } else if (arg == "-n" || arg == "--frames") {
            if (!need_value("--frames")) return false;
            try {
                opt.frames = std::stoi(argv[++i]);
            } catch (const std::exception&) {
                err = "--frames 需要是一个整数";
                return false;
            }
            if (opt.frames < 0) {
                err = "--frames 不能是负数";
                return false;
            }
        } else if (arg == "-d" || arg == "--duration") {
            if (!need_value("--duration")) return false;
            try {
                opt.duration = std::stod(argv[++i]);
            } catch (const std::exception&) {
                err = "--duration 需要是一个数字（秒）";
                return false;
            }
            if (opt.duration < 0.0) {
                err = "--duration 不能是负数";
                return false;
            }
        } else if (arg == "-o" || arg == "--out") {
            if (!need_value("--out")) return false;
            opt.out_dir = argv[++i];
        } else if (arg == "--no-save") {
            opt.no_save = true;
        } else if (arg == "--dump-config") {
            if (!need_value("--dump-config")) return false;
            opt.dump_path = argv[++i];
        } else {
            err = "未知参数: " + arg;
            return false;
        }
    }
    return true;
}

void print_config_summary(const CameraConfig& config) {
    const std::string keep = "(保持相机当前值)";
    auto text_int = [&](const std::optional<int>& value) { return value ? std::to_string(*value) : keep; };
    auto text_double = [&](const std::optional<double>& value) {
        if (!value) {
            return keep;
        }
        char buf[64];
        std::snprintf(buf, sizeof(buf), "%.2f", *value);
        return std::string(buf);
    };
    auto text_str = [&](const std::optional<std::string>& value) { return value ? *value : keep; };

    std::string device = "index=" + std::to_string(config.index);
    if (!config.serial.empty()) {
        device += "  serial=" + config.serial;
    }

    DHC_INFO("=============== 本次下发的相机参数 ===============");
    DHC_INFO("配置文件    : %s", config.source_path.c_str());
    DHC_INFO("设备选择    : %s", device.c_str());
    DHC_INFO("像素格式    : %s", config.pixel_format ? pixel_format_name(*config.pixel_format) : keep.c_str());
    DHC_INFO("分辨率      : %s x %s", text_int(config.width).c_str(), text_int(config.height).c_str());
    DHC_INFO("ROI 偏移    : (%s, %s)", text_int(config.offset_x).c_str(), text_int(config.offset_y).c_str());
    DHC_INFO("采集/触发   : %s / %s", text_str(config.acquisition_mode).c_str(),
             text_str(config.trigger_mode).c_str());
    DHC_INFO("帧率        : enable=%s  %s fps",
             config.frame_rate_enable ? (*config.frame_rate_enable ? "true" : "false") : "未配置",
             text_double(config.frame_rate).c_str());
    DHC_INFO("曝光        : auto=%s  %s us", text_str(config.exposure_auto).c_str(),
             text_double(config.exposure_time_us).c_str());
    DHC_INFO("增益        : auto=%s  %s dB", text_str(config.gain_auto).c_str(),
             text_double(config.gain_db).c_str());
    DHC_INFO("白平衡      : auto=%s  R/G/B=%s/%s/%s", text_str(config.white_balance_auto).c_str(),
             text_double(config.balance_ratio_red).c_str(),
             text_double(config.balance_ratio_green).c_str(),
             text_double(config.balance_ratio_blue).c_str());
    DHC_INFO("翻转        : x=%s y=%s",
             config.reverse_x ? (*config.reverse_x ? "true" : "false") : "未配置",
             config.reverse_y ? (*config.reverse_y ? "true" : "false") : "未配置");
    DHC_INFO("采集控制    : frame_count=%d  duration=%.1fs  queue=%zu", config.acquire.frame_count,
             config.acquire.duration_s, config.acquire.queue_size);
    DHC_INFO("存盘        : dir=%s  format=%s  interval=%d  max=%d", config.output.dir.c_str(),
             config.output.format.c_str(), config.output.save_interval, config.output.max_saved);
    DHC_INFO("==================================================");
}

}  // namespace

int main(int argc, char** argv) {
#ifdef _WIN32
    // 让控制台按 UTF-8 显示中文日志
    SetConsoleOutputCP(CP_UTF8);
#endif
    std::signal(SIGINT, handle_signal);
    std::signal(SIGTERM, handle_signal);
#ifdef _WIN32
    SetConsoleCtrlHandler(console_handler, TRUE);
#endif

    Options options;
    std::string err;
    if (!parse_args(argc, argv, options, err)) {
        DHC_ERROR("%s", err.c_str());
        print_usage();
        return 2;
    }
    if (options.help) {
        print_usage();
        return 0;
    }

    DHC_INFO("daheng_camera %s 启动", kVersion);

    // ---- 只列出设备 ----
    if (options.list) {
        if (!DahengCamera::list_devices(err)) {
            DHC_ERROR("%s", err.c_str());
            return 1;
        }
        return 0;
    }

    // ---- 读配置 ----
    options.config_path = pick_config_path(argv[0], options.config_path);
    CameraConfig config;
    if (!config.load(options.config_path, err)) {
        DHC_ERROR("%s", err.c_str());
        return 1;
    }
    if (options.frames >= 0) {
        config.acquire.frame_count = options.frames;
    }
    if (options.duration > 0.0) {
        config.acquire.duration_s = options.duration;
    }
    if (!options.out_dir.empty()) {
        config.output.dir = options.out_dir;
    }
    if (options.no_save) {
        config.output.format = "none";
    }
    if (!config.validate(err)) {
        DHC_ERROR("%s", err.c_str());
        return 1;
    }
    print_config_summary(config);

    // ---- 打开相机并下发参数 ----
    DahengCamera camera;
    if (!camera.open(config, err)) {
        DHC_ERROR("%s", err.c_str());
        return 1;
    }

    FrameSaver saver(camera.queue(), config.output);
    if (!saver.start(err)) {
        DHC_ERROR("%s", err.c_str());
        camera.close();
        return 1;
    }

    if (!camera.start(err)) {
        DHC_ERROR("%s", err.c_str());
        saver.stop();
        camera.close();
        return 1;
    }

    // ---- 采集循环：只统计，真正的收帧在 SDK 回调里，存盘在 FrameSaver 线程里 ----
    const auto start_time = std::chrono::steady_clock::now();
    auto last_report = start_time;
    uint64_t last_count = 0;
    while (!g_stop.load()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));

        const auto now = std::chrono::steady_clock::now();
        const uint64_t count = camera.received();

        if (config.acquire.frame_count > 0 && count >= static_cast<uint64_t>(config.acquire.frame_count)) {
            DHC_INFO("已采集到设定的 %d 帧，停止采集", config.acquire.frame_count);
            break;
        }
        if (config.acquire.duration_s > 0.0) {
            const double elapsed = std::chrono::duration<double>(now - start_time).count();
            if (elapsed >= config.acquire.duration_s) {
                DHC_INFO("已达到设定时长 %.1f s，停止采集", config.acquire.duration_s);
                break;
            }
        }
        if (config.output.print_fps && now - last_report >= std::chrono::seconds(1)) {
            const double dt = std::chrono::duration<double>(now - last_report).count();
            const double total = std::chrono::duration<double>(now - start_time).count();
            DHC_INFO("已采集 %llu 帧 | 实时 %.1f fps | 平均 %.1f fps | 丢帧 %llu | 存盘 %llu",
                     static_cast<unsigned long long>(count), dt > 0.0 ? static_cast<double>(count - last_count) / dt : 0.0,
                     total > 0.0 ? static_cast<double>(count) / total : 0.0,
                     static_cast<unsigned long long>(camera.dropped()),
                     static_cast<unsigned long long>(saver.saved()));
            last_report = now;
            last_count = count;
        }
    }
    if (g_stop.load()) {
        DHC_WARN("收到退出信号，正在停止采集...");
    }

    // ---- 收尾：先停采集，再在关闭设备前读一次相机实际参数 ----
    camera.stop();
    const CameraConfig actual = camera.actual();
    saver.stop();
    camera.close();

    const double elapsed_total =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - start_time).count();
    const uint64_t total_frames = camera.received();

    DHC_INFO("================= 采集结束 =================");
    DHC_INFO("设备        : %s", camera.device_desc().c_str());
    DHC_INFO("总帧数      : %llu 帧，用时 %.2f s，平均 %.1f fps",
             static_cast<unsigned long long>(total_frames), elapsed_total,
             elapsed_total > 0.0 ? static_cast<double>(total_frames) / elapsed_total : 0.0);
    DHC_INFO("丢帧        : %llu 帧（队列满时丢最旧的帧）",
             static_cast<unsigned long long>(camera.dropped()));
    DHC_INFO("存盘        : 成功 %llu 张，失败 %llu 张 -> %s",
             static_cast<unsigned long long>(saver.saved()),
             static_cast<unsigned long long>(saver.failed()), saver.directory().c_str());
    DHC_INFO("============================================");

    if (total_frames == 0) {
        DHC_WARN("一帧都没有收到，常见原因：");
        DHC_WARN("  1) 曝光时间过长或帧率设置过低，等待时间不够");
        DHC_WARN("  2) trigger_mode 配成 software 但相机没有响应软触发");
        DHC_WARN("  3) 相机被 GalaxyView 等其它程序占用");
        DHC_WARN("  4) 网口相机丢包 / 带宽不足，可降低帧率或分辨率再试");
    }

    if (!options.dump_path.empty()) {
        if (actual.dump(options.dump_path, "相机实际生效的参数（daheng_camera 自动导出）", err)) {
            DHC_INFO("相机实际参数已写入: %s", options.dump_path.c_str());
        } else {
            DHC_ERROR("%s", err.c_str());
            return 1;
        }
    }
    return 0;
}
