#include "dsr_sdk/log.hpp"

#include <windows.h>

#include <cstdarg>
#include <cstdio>
#include <mutex>

namespace dsr::log {

namespace {
std::mutex g_logMutex;
FILE* g_logFile = nullptr;
Level g_minLevel = Level::Info;
bool g_consoleAllocated = false;

const char* LevelToString(Level level) {
    switch (level) {
        case Level::Debug: return "DEBUG";
        case Level::Info:  return "INFO ";
        case Level::Warn:  return "WARN ";
        case Level::Error: return "ERROR";
        case Level::Off:   return "OFF  ";
    }
    return "INFO ";
}
} // namespace

Level ParseLevel(std::string_view text) {
    if (text == "debug" || text == "DEBUG") return Level::Debug;
    if (text == "info"  || text == "INFO")  return Level::Info;
    if (text == "warn"  || text == "WARN")  return Level::Warn;
    if (text == "error" || text == "ERROR") return Level::Error;
    if (text == "off"   || text == "OFF")   return Level::Off;
    return Level::Info;
}

bool Initialize(const std::filesystem::path& logFilePath, Level minLevel, bool openConsole) {
    std::scoped_lock lock(g_logMutex);
    g_minLevel = minLevel;

    if (g_logFile != nullptr) {
        std::fclose(g_logFile);
        g_logFile = nullptr;
    }

    if (!logFilePath.empty()) {
        std::error_code ec;
        if (logFilePath.has_parent_path()) {
            std::filesystem::create_directories(logFilePath.parent_path(), ec);
        }
        g_logFile = _wfopen(logFilePath.c_str(), L"w");
    }

    if (openConsole && !g_consoleAllocated) {
        if (AllocConsole()) {
            g_consoleAllocated = true;
            FILE* dummy = nullptr;
            freopen_s(&dummy, "CONOUT$", "w", stdout);
            freopen_s(&dummy, "CONOUT$", "w", stderr);
            SetConsoleTitleW(L"DSR Open-Source Modding SDK");
        }
    }

    return g_logFile != nullptr || logFilePath.empty();
}

void Shutdown() {
    std::scoped_lock lock(g_logMutex);
    if (g_logFile != nullptr) {
        std::fflush(g_logFile);
        std::fclose(g_logFile);
        g_logFile = nullptr;
    }
    if (g_consoleAllocated) {
        FreeConsole();
        g_consoleAllocated = false;
    }
}

void SetLevel(Level minLevel) {
    std::scoped_lock lock(g_logMutex);
    g_minLevel = minLevel;
}

Level GetLevel() {
    std::scoped_lock lock(g_logMutex);
    return g_minLevel;
}

void Write(Level level, const char* tag, const char* fmt, ...) {
    std::scoped_lock lock(g_logMutex);
    if (static_cast<int>(level) < static_cast<int>(g_minLevel) || g_minLevel == Level::Off) {
        return;
    }

    SYSTEMTIME st{};
    GetLocalTime(&st);

    char msgBuf[2048];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(msgBuf, sizeof(msgBuf), fmt, args);
    va_end(args);

    char lineBuf[2300];
    std::snprintf(
        lineBuf,
        sizeof(lineBuf),
        "[%02u:%02u:%02u.%03u] [%s] [%s] %s\n",
        st.wHour,
        st.wMinute,
        st.wSecond,
        st.wMilliseconds,
        LevelToString(level),
        tag ? tag : "sdk",
        msgBuf);

    if (g_logFile != nullptr) {
        std::fputs(lineBuf, g_logFile);
        std::fflush(g_logFile);
    }
    if (g_consoleAllocated) {
        std::fputs(lineBuf, stdout);
    }
    OutputDebugStringA(lineBuf);
}

} // namespace dsr::log
