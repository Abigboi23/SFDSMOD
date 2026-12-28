#include "dsr_sdk/sdk.hpp"

#include <windows.h>

#include <vector>

namespace dsr {

namespace {
std::vector<ModFactoryFn>& BuiltInModRegistry() {
    static std::vector<ModFactoryFn> registry;
    return registry;
}
} // namespace

void RegisterBuiltInModFactory(ModFactoryFn factory) {
    if (factory != nullptr) {
        BuiltInModRegistry().push_back(factory);
    }
}

SdkRuntime& SdkRuntime::Instance() {
    static SdkRuntime instance;
    return instance;
}

bool SdkRuntime::Initialize(void* hModule) {
    if (initialized_) {
        return true;
    }

    wchar_t modulePath[MAX_PATH]{};
    if (GetModuleFileNameW(static_cast<HMODULE>(hModule), modulePath, MAX_PATH) != 0) {
        ctx_.gameDir = std::filesystem::path(modulePath).parent_path();
    } else {
        ctx_.gameDir = std::filesystem::current_path();
    }

    ctx_.configPath = ctx_.gameDir / "dsr_sdk.ini";
    ctx_.config = SdkConfig::LoadFromIni(ctx_.configPath);

    const std::filesystem::path logPath = ctx_.gameDir / ctx_.config.logFileName;
    log::Initialize(logPath, ctx_.config.logLevel, ctx_.config.enableConsole);

    DSR_LOG_INFO("sdk", "Initializing DSR Open-Source Modding SDK v0.1.0");
    DSR_LOG_INFO("sdk", "Main module base=0x%llx size=0x%llx",
        static_cast<unsigned long long>(mem::MainModuleBase()),
        static_cast<unsigned long long>(mem::MainModuleSize()));

    if (!ctx_.hooks.Initialize()) {
        DSR_LOG_ERROR("sdk", "Failed to initialize HookManager");
        return false;
    }

    for (auto factory : BuiltInModRegistry()) {
        auto mod = factory();
        if (!mod) {
            continue;
        }
        const std::string name(mod->Name());
        const std::string ver(mod->Version());
        DSR_LOG_INFO("sdk", "Loading module '%s' (%s)", name.c_str(), ver.c_str());
        if (mod->OnLoad(ctx_)) {
            loadedMods_.push_back(std::move(mod));
        } else {
            DSR_LOG_WARN("sdk", "Module '%s' declined or failed OnLoad", name.c_str());
        }
    }

    initialized_ = true;
    DSR_LOG_INFO("sdk", "SDK initialization complete (%zu active module(s))", loadedMods_.size());
    return true;
}

void SdkRuntime::Shutdown() {
    if (!initialized_) {
        return;
    }

    DSR_LOG_INFO("sdk", "Shutting down DSR Open-Source Modding SDK");
    for (auto it = loadedMods_.rbegin(); it != loadedMods_.rend(); ++it) {
        if (*it) {
            (*it)->OnUnload(ctx_);
        }
    }
    loadedMods_.clear();

    ctx_.hooks.Shutdown();
    log::Shutdown();
    initialized_ = false;
}

} // namespace dsr
