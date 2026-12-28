#pragma once

#include "dsr_sdk/log.hpp"

#include <filesystem>
#include <string>
#include <string_view>
#include <unordered_map>

namespace dsr {

struct SdkConfig {
    bool enableConsole = false;
    bool enableDiagnostics = true;
    log::Level logLevel = log::Level::Info;
    std::string logFileName = "dsr_sdk.log";
    std::unordered_map<std::string, std::string> rawValues;

    static SdkConfig LoadFromIni(const std::filesystem::path& iniPath);
    static SdkConfig ParseIniText(std::string_view content);

    std::string GetString(std::string_view section, std::string_view key, std::string_view defaultVal = "") const;
    bool GetBool(std::string_view section, std::string_view key, bool defaultVal = false) const;
    int GetInt(std::string_view section, std::string_view key, int defaultVal = 0) const;
};

} // namespace dsr
