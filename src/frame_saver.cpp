// 存盘线程实现。
#include "frame_saver.h"

#include <cstdio>
#include <filesystem>
#include <system_error>

#include "image_io.h"
#include "log.h"

namespace dhc {

FrameSaver::FrameSaver(FrameQueue& queue, const CameraConfig::Output& config)
    : queue_(queue), config_(config), dir_(config.dir) {}

FrameSaver::~FrameSaver() {
    stop();
}

bool FrameSaver::start(std::string& err) {
    if (config_.format != "none") {
        std::error_code ec;
        std::filesystem::create_directories(dir_, ec);
        if (!std::filesystem::exists(dir_)) {
            err = "无法创建输出目录 " + dir_ + ": " + ec.message();
            return false;
        }
    } else {
        DHC_INFO("output.format = none，本次只采集不存盘");
    }

    // 即使不存盘也要启动消费者线程：它负责把队列取空，
    // 否则帧会堆在队列里被丢掉（统计里的"丢帧"会莫名其妙变大）。
    running_.store(true);
    thread_ = std::thread(&FrameSaver::run, this);

    if (config_.format != "none") {
        const std::string limit_text = config_.max_saved > 0 ? std::to_string(config_.max_saved) : "不限";
        DHC_INFO("存盘线程已启动: 目录 %s，格式 %s，每 %d 帧存 1 张，最多 %s 张",
                 std::filesystem::absolute(dir_).string().c_str(), config_.format.c_str(),
                 config_.save_interval < 1 ? 1 : config_.save_interval, limit_text.c_str());
    }
    return true;
}

void FrameSaver::stop() {
    running_.store(false);
    queue_.close();   // 唤醒并让 run() 把队列里剩下的帧处理完后退出
    if (thread_.joinable()) {
        thread_.join();
    }
}

void FrameSaver::run() {
    Frame frame;
    while (true) {
        if (!queue_.pop(frame, 200)) {
            break;   // 队列已关闭且排空
        }
        if (!frame.valid()) {
            continue;
        }
        if (config_.format == "none") {
            continue;   // 只消费不入盘
        }
        const int interval = config_.save_interval < 1 ? 1 : config_.save_interval;
        if ((tick_++ % interval) != 0) {
            continue;
        }
        if (config_.max_saved > 0 && static_cast<int>(saved_.load()) >= config_.max_saved) {
            if (!limit_warned_) {
                limit_warned_ = true;
                DHC_INFO("已存满 max_saved = %d 张，后续帧只统计不存盘（把 max_saved 改成 0 可取消限制）",
                         config_.max_saved);
            }
            continue;
        }

        char name[64];
        std::snprintf(name, sizeof(name), "frame_%06llu.%s",
                      static_cast<unsigned long long>(frame.index), config_.format.c_str());
        const std::string path = (std::filesystem::path(dir_) / name).string();

        std::string err;
        const bool ok = (config_.format == "raw") ? image_io::save_raw(path, frame, err)
                                                  : image_io::save_bmp(path, frame, err);
        if (ok) {
            saved_.fetch_add(1);
            DHC_INFO("已保存 #%llu -> %s", static_cast<unsigned long long>(frame.index), path.c_str());
        } else {
            failed_.fetch_add(1);
            DHC_WARN("保存第 %llu 帧失败: %s", static_cast<unsigned long long>(frame.index), err.c_str());
        }
    }
}

}  // namespace dhc
