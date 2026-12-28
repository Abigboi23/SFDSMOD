#include "dsr_sdk/config.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>

namespace dsr {

namespace {
std::string Trim(std::string_view sv) {
    std::size_t start = 0;
    while (start < sv.size() && std::isspace(static_cast<unsigned char>(sv[start]))) {
        ++start;
    }
    std::size_t end = sv.size();
    while (end > start && std::isspace(static_cast<unsigned char>(sv[end - 1]))) {
        --end;
    }
    return std::string(sv.substr(start, end - start));
}

std::string ToLower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return s;
}

std::string MakeKey(std::string_view section, std::string_view key) {
    return ToLower(std::string(section)) + "." + ToLower(std::string(key));
}
} // namespace

SdkConfig SdkConfig::LoadFromIni(const std::filesystem::path& iniPath) {
    std::ifstream in(iniPath);
    if (!in) {
        return SdkConfig{};
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    return ParseIniText(ss.str());
}

SdkConfig SdkConfig::ParseIniText(std::string_view content) {
    SdkConfig cfg;
    std::string currentSection = "sdk";

    std::size_t pos = 0;
    while (pos < content.size()) {
        std::size_t next = content.find('\n', pos);
        if (next == std::string_view::npos) {
            next = content.size();
        }
        std::string line = Trim(content.substr(pos, next - pos));
        pos = next + 1;

        if (line.empty() || line[0] == ';' || line[0] == '#') {
            continue;
        }
        if (line.front() == '[' && line.back() == ']' && line.size() >= 2) {
            currentSection = Trim(std::string_view(line).substr(1, line.size() - 2));
            continue;
        }

        const std::size_t eq = line.find('=');
        if (eq == std::string::npos) {
            continue;
        }

        const std::string key = Trim(std::string_view(line).substr(0, eq));
        const std::string val = Trim(std::string_view(line).substr(eq + 1));
        cfg.rawValues[MakeKey(currentSection, key)] = val;
    }

    cfg.enableConsole = cfg.GetBool("sdk", "enable_console", false);
    cfg.enableDiagnostics = cfg.GetBool("sdk", "enable_diagnostics", true);
    cfg.logLevel = log::ParseLevel(cfg.GetString("sdk", "log_level", "info"));
    cfg.logFileName = cfg.GetString("sdk", "log_file", "dsr_sdk.log");
    return cfg;
}

std::string SdkConfig::GetString(std::string_view section, std::string_view key, std::string_view defaultVal) const {
    const auto it = rawValues.find(MakeKey(section, key));
    if (it == rawValues.end()) {
        return std::string(defaultVal);
    }
    return it->second;
}

bool SdkConfig::GetBool(std::string_view section, std::string_view key, bool defaultVal) const {
    const auto it = rawValues.find(MakeKey(section, key));
    if (it == rawValues.end()) {
        return defaultVal;
    }
    const std::string lower = ToLower(it->second);
    if (lower == "1" || lower == "true" || lower == "yes" || lower == "on") return true;
    if (lower == "0" || lower == "false" || lower == "no" || lower == "off") return false;
    return defaultVal;
}

int SdkConfig::GetInt(std::string_view section, std::string_view key, int defaultVal) const {
    const auto it = rawValues.find(MakeKey(section, key));
    if (it == rawValues.end()) {
        return defaultVal;
    }
    try {
        return std::stoi(it->second, nullptr, 0);
    } catch (...) {
        return defaultVal;
    }
}

} // namespace dsr
