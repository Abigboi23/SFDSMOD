#pragma once

#include "dsr_sdk/config.hpp"
#include "dsr_sdk/hook.hpp"
#include "dsr_sdk/log.hpp"
#include "dsr_sdk/memory.hpp"
#include "dsr_sdk/mod.hpp"

#include <filesystem>
#include <memory>
#include <vector>

namespace dsr {

struct SdkContext {
    std::filesystem::path gameDir;
    std::filesystem::path configPath;
    SdkConfig config;
    hook::HookManager hooks;
};

class SdkRuntime {
public:
    static SdkRuntime& Instance();

    bool Initialize(void* hModule);
    void Shutdown();

    bool IsInitialized() const { return initialized_; }
    SdkContext& Context() { return ctx_; }
    const SdkContext& Context() const { return ctx_; }

private:
    SdkRuntime() = default;

    bool initialized_ = false;
    SdkContext ctx_{};
    std::vector<std::unique_ptr<IMod>> loadedMods_;
};

} // namespace dsr
