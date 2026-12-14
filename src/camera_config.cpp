// config/camera.yaml 的读取与写回。
//
// 读取用 yaml-cpp：node.as<T>() 让“参数名 -> C++ 字段”的映射一目了然。
// 写回（--dump-config）用普通文本输出，方便加上注释、排版成和人手写的一致的 YAML。
#include "camera_config.h"

#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>

#include <yaml-cpp/yaml.h>

namespace dhc {
namespace {

// 读一个标量。yaml 里没有这个键（或写成 null）时保持 optional 为空 = 不下发到相机。
template <typename T>
bool read_scalar(const YAML::Node& parent, const char* key, std::optional<T>& out,
                 const std::string& where, std::string& err) {
    if (!parent || !parent.IsMap()) {
        return true;
    }
    const YAML::Node node = parent[key];
    if (!node || node.IsNull()) {
        return true;
    }
    try {
        out = node.as<T>();
    } catch (const std::exception& e) {
        err = where + "." + key + " 解析失败: " + e.what();
        return false;
    }
    return true;
}

// 整数稍微宽容一点：写成 1280.0 也能接受
bool read_int(const YAML::Node& parent, const char* key, std::optional<int>& out,
              const std::string& where, std::string& err) {
    if (!parent || !parent.IsMap()) {
        return true;
    }
    const YAML::Node node = parent[key];
    if (!node || node.IsNull()) {
        return true;
    }
    try {
        out = node.as<int>();
        return true;
    } catch (const std::exception&) {
        // 退一步按浮点读
    }
    try {
        out = static_cast<int>(std::lround(node.as<double>()));
    } catch (const std::exception&) {
        err = where + "." + key + " 需要是一个整数";
        return false;
    }
    return true;
}

bool in_set(const std::string& value, std::initializer_list<const char*> allowed) {
    for (const char* item : allowed) {
        if (value == item) {
            return true;
        }
    }
    return false;
}

std::string join_set(std::initializer_list<const char*> items) {
    std::string out;
    for (const char* item : items) {
        if (!out.empty()) {
            out += " / ";
        }
        out += item;
    }
    return out;
}

// ---------------- 写回 yaml 用的小工具 ----------------
std::string fmt_double(double value, int precision = 3) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.*f", precision, value);
    std::string text(buf);
    if (text.find('.') != std::string::npos) {
        while (text.size() > 2 && text.back() == '0' && text[text.size() - 2] != '.') {
            text.pop_back();
        }
        if (text.back() == '.') {
            text += '0';
        }
    }
    return text;
}

std::string yaml_scalar(const std::string& text) {
    bool need_quote = text.empty();
    for (char c : text) {
        if (c == ' ' || c == '#' || c == ':' || c == '"' || c == '\\' || c == '\t') {
            need_quote = true;
            break;
        }
    }
    if (!need_quote) {
        return text;
    }
    std::string out = "\"";
    for (char c : text) {
        if (c == '"' || c == '\\') {
            out += '\\';
        }
        out += c;
    }
    out += '"';
    return out;
}

void emit_int(std::ostringstream& os, const char* key, const std::optional<int>& value) {
    if (value) {
        os << "  " << key << ": " << *value << "\n";
    } else {
        os << "  # " << key << ": <未配置，保持相机当前值>\n";
    }
}

void emit_double(std::ostringstream& os, const char* key, const std::optional<double>& value) {
    if (value) {
        os << "  " << key << ": " << fmt_double(*value) << "\n";
    } else {
        os << "  # " << key << ": <未配置，保持相机当前值>\n";
    }
}

void emit_bool(std::ostringstream& os, const char* key, const std::optional<bool>& value) {
    if (value) {
        os << "  " << key << ": " << (*value ? "true" : "false") << "\n";
    } else {
        os << "  # " << key << ": <未配置，保持相机当前值>\n";
    }
}

void emit_str(std::ostringstream& os, const char* key, const std::optional<std::string>& value) {
    if (value) {
        os << "  " << key << ": " << yaml_scalar(*value) << "\n";
    } else {
        os << "  # " << key << ": <未配置，保持相机当前值>\n";
    }
}

}  // namespace

bool parse_pixel_format(const std::string& text, PixelFormat& out) {
    if (text == "Mono8")    { out = PixelFormat::Mono8;    return true; }
    if (text == "Mono16")   { out = PixelFormat::Mono16;   return true; }
    if (text == "BayerRG8") { out = PixelFormat::BayerRG8; return true; }
    if (text == "BayerGR8") { out = PixelFormat::BayerGR8; return true; }
    if (text == "BayerGB8") { out = PixelFormat::BayerGB8; return true; }
    if (text == "BayerBG8") { out = PixelFormat::BayerBG8; return true; }
    if (text == "RGB8")     { out = PixelFormat::Rgb8;     return true; }
    if (text == "BGR8")     { out = PixelFormat::Bgr8;     return true; }
    return false;
}

bool CameraConfig::load(const std::string& path, std::string& err) {
    YAML::Node root;
    try {
        root = YAML::LoadFile(path);
    } catch (const std::exception& e) {
        err = "读取配置文件失败: " + path + "\n        " + e.what();
        return false;
    }

    if (!root || root.IsNull()) {
        err = "配置文件内容为空: " + path;
        return false;
    }
    if (!root.IsMap()) {
        err = "配置文件顶层必须是键值对（camera / acquire / output）: " + path;
        return false;
    }

    source_path = path;

    // ---- camera: 相机参数 ----
    const YAML::Node cam = root["camera"];
    if (cam) {
        const std::string where = "camera";

        std::optional<int> index;
        if (!read_int(cam, "index", index, where, err)) return false;
        if (index) {
            this->index = *index;
        }

        std::optional<std::string> serial;
        if (!read_scalar<std::string>(cam, "serial", serial, where, err)) return false;
        if (serial) {
            this->serial = *serial;
        }

        std::optional<std::string> pf_text;
        if (!read_scalar<std::string>(cam, "pixel_format", pf_text, where, err)) return false;
        if (pf_text) {
            PixelFormat parsed;
            if (!parse_pixel_format(*pf_text, parsed)) {
                err = "camera.pixel_format 取值不支持: \"" + *pf_text +
                      "\"\n        可选: Mono8 Mono16 BayerRG8 BayerGR8 BayerGB8 BayerBG8 RGB8 BGR8";
                return false;
            }
            pixel_format = parsed;
        }

        if (!read_int(cam, "width", width, where, err)) return false;
        if (!read_int(cam, "height", height, where, err)) return false;
        if (!read_int(cam, "offset_x", offset_x, where, err)) return false;
        if (!read_int(cam, "offset_y", offset_y, where, err)) return false;

        if (!read_scalar<std::string>(cam, "acquisition_mode", acquisition_mode, where, err)) return false;
        if (!read_scalar<std::string>(cam, "trigger_mode", trigger_mode, where, err)) return false;
        if (!read_scalar<bool>(cam, "frame_rate_enable", frame_rate_enable, where, err)) return false;
        if (!read_scalar<double>(cam, "frame_rate", frame_rate, where, err)) return false;

        if (!read_scalar<std::string>(cam, "exposure_auto", exposure_auto, where, err)) return false;
        if (!read_scalar<double>(cam, "exposure_time_us", exposure_time_us, where, err)) return false;
        if (!read_scalar<std::string>(cam, "gain_auto", gain_auto, where, err)) return false;
        if (!read_scalar<double>(cam, "gain_db", gain_db, where, err)) return false;

        if (!read_scalar<std::string>(cam, "white_balance_auto", white_balance_auto, where, err)) return false;
        if (!read_scalar<double>(cam, "balance_ratio_red", balance_ratio_red, where, err)) return false;
        if (!read_scalar<double>(cam, "balance_ratio_green", balance_ratio_green, where, err)) return false;
        if (!read_scalar<double>(cam, "balance_ratio_blue", balance_ratio_blue, where, err)) return false;

        if (!read_scalar<bool>(cam, "reverse_x", reverse_x, where, err)) return false;
        if (!read_scalar<bool>(cam, "reverse_y", reverse_y, where, err)) return false;

        // 顶层 index / serial 已经处理，这里把 camera 段的值同步过去
        this->serial = serial ? *serial : this->serial;
    }

    // ---- acquire: 采集控制 ----
    const YAML::Node acq = root["acquire"];
    if (acq) {
        const std::string where = "acquire";
        std::optional<int> frame_count;
        std::optional<double> duration_s;
        std::optional<int> timeout_ms;
        std::optional<int> queue_size;

        if (!read_int(acq, "frame_count", frame_count, where, err)) return false;
        if (!read_scalar<double>(acq, "duration_s", duration_s, where, err)) return false;
        if (!read_int(acq, "timeout_ms", timeout_ms, where, err)) return false;
        if (!read_int(acq, "queue_size", queue_size, where, err)) return false;

        if (frame_count) acquire.frame_count = *frame_count;
        if (duration_s) acquire.duration_s = *duration_s;
        if (timeout_ms) acquire.timeout_ms = *timeout_ms;
        if (queue_size) acquire.queue_size = static_cast<std::size_t>(*queue_size < 1 ? 1 : *queue_size);
    }

    // ---- output: 存盘 ----
    const YAML::Node out = root["output"];
    if (out) {
        const std::string where = "output";
        std::optional<std::string> dir;
        std::optional<std::string> format;
        std::optional<int> save_interval;
        std::optional<int> max_saved;
        std::optional<bool> print_fps;

        if (!read_scalar<std::string>(out, "dir", dir, where, err)) return false;
        if (!read_scalar<std::string>(out, "format", format, where, err)) return false;
        if (!read_int(out, "save_interval", save_interval, where, err)) return false;
        if (!read_int(out, "max_saved", max_saved, where, err)) return false;
        if (!read_scalar<bool>(out, "print_fps", print_fps, where, err)) return false;

        if (dir) output.dir = *dir;
        if (format) output.format = *format;
        if (save_interval) output.save_interval = *save_interval;
        if (max_saved) output.max_saved = *max_saved;
        if (print_fps) output.print_fps = *print_fps;
    }

    return validate(err);
}

bool CameraConfig::validate(std::string& err) const {
    if (index < 1) {
        err = "camera.index 从 1 开始（当前 " + std::to_string(index) + "）";
        return false;
    }
    if (acquire.frame_count < 0) {
        err = "acquire.frame_count 不能为负数";
        return false;
    }
    if (acquire.duration_s < 0.0) {
        err = "acquire.duration_s 不能为负数";
        return false;
    }
    if (acquire.timeout_ms <= 0) {
        err = "acquire.timeout_ms 必须大于 0";
        return false;
    }
    if (output.save_interval < 1) {
        err = "output.save_interval 至少为 1";
        return false;
    }
    if (!in_set(output.format, {"bmp", "raw", "none"})) {
        err = "output.format 只能是 " + join_set({"bmp", "raw", "none"}) + "（当前 \"" + output.format + "\"）";
        return false;
    }
    if (output.dir.empty()) {
        err = "output.dir 不能为空";
        return false;
    }
    if (acquisition_mode && !in_set(*acquisition_mode, {"continuous", "single"})) {
        err = "camera.acquisition_mode 只能是 " + join_set({"continuous", "single"}) +
              "（当前 \"" + *acquisition_mode + "\"）";
        return false;
    }
    if (trigger_mode && !in_set(*trigger_mode, {"off", "software"})) {
        err = "camera.trigger_mode 只能是 " + join_set({"off", "software"}) +
              "（当前 \"" + *trigger_mode + "\"）";
        return false;
    }
    const std::initializer_list<const char*> auto_values = {"off", "once", "continuous"};
    if (exposure_auto && !in_set(*exposure_auto, auto_values)) {
        err = "camera.exposure_auto 只能是 " + join_set(auto_values) + "（当前 \"" + *exposure_auto + "\"）";
        return false;
    }
    if (gain_auto && !in_set(*gain_auto, auto_values)) {
        err = "camera.gain_auto 只能是 " + join_set(auto_values) + "（当前 \"" + *gain_auto + "\"）";
        return false;
    }
    if (white_balance_auto && !in_set(*white_balance_auto, auto_values)) {
        err = "camera.white_balance_auto 只能是 " + join_set(auto_values) + "（当前 \"" + *white_balance_auto + "\"）";
        return false;
    }
    return true;
}

bool CameraConfig::dump(const std::string& path, const std::string& header, std::string& err) const {
    std::ostringstream os;
    os << "# " << header << "\n";
    os << "# 由 daheng_camera --dump-config 生成，可以直接作为下次运行的配置文件\n";
    if (!source_path.empty()) {
        os << "# 原始配置: " << source_path << "\n";
    }
    os << "\n";

    os << "camera:\n";
    os << "  index: " << index << "\n";
    os << "  serial: " << yaml_scalar(serial) << "\n";
    if (pixel_format) {
        os << "  pixel_format: " << pixel_format_name(*pixel_format) << "\n";
    } else {
        os << "  # pixel_format: <未配置>\n";
    }
    emit_int(os, "width", width);
    emit_int(os, "height", height);
    emit_int(os, "offset_x", offset_x);
    emit_int(os, "offset_y", offset_y);
    emit_str(os, "acquisition_mode", acquisition_mode);
    emit_str(os, "trigger_mode", trigger_mode);
    emit_bool(os, "frame_rate_enable", frame_rate_enable);
    emit_double(os, "frame_rate", frame_rate);
    emit_str(os, "exposure_auto", exposure_auto);
    emit_double(os, "exposure_time_us", exposure_time_us);
    emit_str(os, "gain_auto", gain_auto);
    emit_double(os, "gain_db", gain_db);
    emit_str(os, "white_balance_auto", white_balance_auto);
    emit_double(os, "balance_ratio_red", balance_ratio_red);
    emit_double(os, "balance_ratio_green", balance_ratio_green);
    emit_double(os, "balance_ratio_blue", balance_ratio_blue);
    emit_bool(os, "reverse_x", reverse_x);
    emit_bool(os, "reverse_y", reverse_y);

    os << "\nacquire:\n";
    os << "  frame_count: " << acquire.frame_count << "\n";
    os << "  duration_s: " << fmt_double(acquire.duration_s) << "\n";
    os << "  timeout_ms: " << acquire.timeout_ms << "\n";
    os << "  queue_size: " << acquire.queue_size << "\n";

    os << "\noutput:\n";
    os << "  dir: " << yaml_scalar(output.dir) << "\n";
    os << "  format: " << output.format << "\n";
    os << "  save_interval: " << output.save_interval << "\n";
    os << "  max_saved: " << output.max_saved << "\n";
    os << "  print_fps: " << (output.print_fps ? "true" : "false") << "\n";

    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if (!file) {
        err = "无法写入文件: " + path;
        return false;
    }
    const std::string text = os.str();
    file.write(text.data(), static_cast<std::streamsize>(text.size()));
    if (!file) {
        err = "写入文件失败: " + path;
        return false;
    }
    return true;
}

}  // namespace dhc
