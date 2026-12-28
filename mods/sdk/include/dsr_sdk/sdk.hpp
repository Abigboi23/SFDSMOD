#pragma once

#include "dsr_sdk/config.hpp"
#include "dsr_sdk/hook.hpp"
#include "dsr_sdk/log.hpp"
#include "dsr_sdk/memory.hpp"
#include "dsr_sdk/mod.hpp"

#include <condition_variable>
#include <filesystem>
#include <memory>
#include <mutex>
#include <vector>

namespace dsr {

struct SdkContext {
    std::filesystem::path gameDir;
    std::filesystem::path configPath;
    SdkConfig config;
    hook::HookManager hooks;
    bool dinput8Created = false;
};

class SdkRuntime {
public:
    static SdkRuntime& Instance();

    bool Initialize(void* hModule);
    void NotifyDirectInput8Create();
    void Shutdown();

    bool IsInitialized() const { return initialized_; }
    SdkContext& Context() { return ctx_; }
    const SdkContext& Context() const { return ctx_; }

private:
    SdkRuntime() = default;

    std::mutex mutex_;
    std::condition_variable initCv_;
    bool initialized_ = false;
    bool dinput8Notified_ = false;
    SdkContext ctx_{};
    std::vector<std::unique_ptr<IMod>> loadedMods_;
};

} // namespace dsr
