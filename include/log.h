// 轻量日志：带时间戳 + 级别，线程安全（SDK 回调线程、存盘线程都会打日志）。
#pragma once

#include <cstdarg>
#include <cstdio>
#include <ctime>
#include <mutex>

namespace dhc {

inline void log_line(const char* level, const char* fmt, ...) {
    char body[1024];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(body, sizeof(body), fmt, ap);
    va_end(ap);

    std::time_t now = std::time(nullptr);
    std::tm tm_buf {};
#ifdef _WIN32
    localtime_s(&tm_buf, &now);
#else
    localtime_r(&now, &tm_buf);
#endif
    char ts[16] = {0};
    std::strftime(ts, sizeof(ts), "%H:%M:%S", &tm_buf);

    // 函数内 static：C++17 保证多编译单元共享同一把锁
    static std::mutex mtx;
    std::lock_guard<std::mutex> lock(mtx);
    std::fprintf(stdout, "[%s] %-5s %s\n", ts, level, body);
    std::fflush(stdout);
}

}  // namespace dhc

#define DHC_INFO(...) ::dhc::log_line("INFO", __VA_ARGS__)
#define DHC_WARN(...) ::dhc::log_line("WARN", __VA_ARGS__)
#define DHC_ERROR(...) ::dhc::log_line("ERROR", __VA_ARGS__)
