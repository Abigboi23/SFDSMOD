#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

namespace dsr::log {

enum class Level : int {
    Debug = 0,
    Info  = 1,
    Warn  = 2,
    Error = 3,
    Off   = 4,
};

Level ParseLevel(std::string_view text);

bool Initialize(const std::filesystem::path& logFilePath, Level minLevel, bool openConsole);
void Shutdown();

void SetLevel(Level minLevel);
Level GetLevel();

void Write(Level level, const char* tag, const char* fmt, ...);

} // namespace dsr::log

#define DSR_LOG_DEBUG(tag, ...) ::dsr::log::Write(::dsr::log::Level::Debug, tag, __VA_ARGS__)
#define DSR_LOG_INFO(tag, ...)  ::dsr::log::Write(::dsr::log::Level::Info,  tag, __VA_ARGS__)
#define DSR_LOG_WARN(tag, ...)  ::dsr::log::Write(::dsr::log::Level::Warn,  tag, __VA_ARGS__)
#define DSR_LOG_ERROR(tag, ...) ::dsr::log::Write(::dsr::log::Level::Error, tag, __VA_ARGS__)
