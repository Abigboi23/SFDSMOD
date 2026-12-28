#include "dsr_sdk/sdk.hpp"

#include <windows.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <vector>

namespace dsr {

namespace {
PVOID g_vehHandle = nullptr;
std::atomic<std::uint32_t> g_fatalLogCount{0};

std::vector<ModFactoryFn>& BuiltInModRegistry() {
    static std::vector<ModFactoryFn> registry;
    return registry;
}

bool IsTrackedCrashCode(DWORD code) {
    switch (code) {
        case EXCEPTION_ACCESS_VIOLATION:
        case EXCEPTION_ILLEGAL_INSTRUCTION:
        case EXCEPTION_PRIV_INSTRUCTION:
        case EXCEPTION_INT_DIVIDE_BY_ZERO:
        case EXCEPTION_STACK_OVERFLOW:
        case EXCEPTION_ARRAY_BOUNDS_EXCEEDED:
            return true;
        default:
            return false;
    }
}

void FormatAddressModule(std::uintptr_t addr, char* outBuf, std::size_t outSize) {
    HMODULE mod = nullptr;
    if (GetModuleHandleExA(
            GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCSTR>(addr),
            &mod) &&
        mod != nullptr) {
        char modPath[MAX_PATH]{};
        if (GetModuleFileNameA(mod, modPath, MAX_PATH) != 0) {
            const char* baseName = modPath;
            for (const char* p = modPath; *p != '\0'; ++p) {
                if (*p == '\\' || *p == '/') {
                    baseName = p + 1;
                }
            }
            const auto offset = addr - reinterpret_cast<std::uintptr_t>(mod);
            std::snprintf(outBuf, outSize, "%s+0x%llx",
                baseName,
                static_cast<unsigned long long>(offset));
            return;
        }
    }
    std::snprintf(outBuf, outSize, "unknown@0x%llx", static_cast<unsigned long long>(addr));
}

void LogExceptionDetails(const char* source, const EXCEPTION_POINTERS* info) {
    if (info == nullptr || info->ExceptionRecord == nullptr || info->ContextRecord == nullptr) {
        return;
    }
    thread_local bool inHandler = false;
    if (inHandler) {
        return;
    }
    inHandler = true;

    const auto* rec = info->ExceptionRecord;
    const auto* ctx = info->ContextRecord;
    const auto rip = reinterpret_cast<std::uintptr_t>(rec->ExceptionAddress);
    char ripMod[160]{};
    FormatAddressModule(rip, ripMod, sizeof(ripMod));

    if (rec->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && rec->NumberParameters >= 2) {
        DSR_LOG_ERROR("crash",
            "[%s] code=0x%08lx tid=%lu addr=0x%llx (%s) access=%s target=0x%llx",
            source,
            static_cast<unsigned long>(rec->ExceptionCode),
            static_cast<unsigned long>(GetCurrentThreadId()),
            static_cast<unsigned long long>(rip),
            ripMod,
            rec->ExceptionInformation[0] == 1 ? "WRITE" : (rec->ExceptionInformation[0] == 8 ? "DEP" : "READ"),
            static_cast<unsigned long long>(rec->ExceptionInformation[1]));
    } else {
        DSR_LOG_ERROR("crash",
            "[%s] code=0x%08lx tid=%lu addr=0x%llx (%s)",
            source,
            static_cast<unsigned long>(rec->ExceptionCode),
            static_cast<unsigned long>(GetCurrentThreadId()),
            static_cast<unsigned long long>(rip),
            ripMod);
    }

    DSR_LOG_ERROR("crash",
        "  RSP=0x%llx RBP=0x%llx RBX=0x%llx RCX=0x%llx RDX=0x%llx R8=0x%llx R9=0x%llx",
        static_cast<unsigned long long>(ctx->Rsp),
        static_cast<unsigned long long>(ctx->Rbp),
        static_cast<unsigned long long>(ctx->Rbx),
        static_cast<unsigned long long>(ctx->Rcx),
        static_cast<unsigned long long>(ctx->Rdx),
        static_cast<unsigned long long>(ctx->R8),
        static_cast<unsigned long long>(ctx->R9));

    MEMORY_BASIC_INFORMATION mbi{};
    if (VirtualQuery(reinterpret_cast<LPCVOID>(ctx->Rsp), &mbi, sizeof(mbi)) != 0 &&
        mbi.State == MEM_COMMIT &&
        (mbi.Protect & (PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE))) {
        const auto* stack = reinterpret_cast<const std::uintptr_t*>(ctx->Rsp);
        const std::uintptr_t regionEnd =
            reinterpret_cast<std::uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
        for (int i = 0; i < 16; ++i) {
            const auto slotAddr = reinterpret_cast<std::uintptr_t>(stack + i);
            if (slotAddr + sizeof(std::uintptr_t) > regionEnd) {
                break;
            }
            const std::uintptr_t val = stack[i];
            HMODULE retMod = nullptr;
            if (val > 0x10000 &&
                GetModuleHandleExA(
                    GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                    reinterpret_cast<LPCSTR>(val),
                    &retMod)) {
                char slotMod[160]{};
                FormatAddressModule(val, slotMod, sizeof(slotMod));
                DSR_LOG_ERROR("crash", "  stack[+%02x] = 0x%llx (%s)",
                    i * 8,
                    static_cast<unsigned long long>(val),
                    slotMod);
            }
        }
    }

    inHandler = false;
}

LONG CALLBACK VectoredCrashLogger(PEXCEPTION_POINTERS info) {
    if (info != nullptr && info->ExceptionRecord != nullptr &&
        IsTrackedCrashCode(info->ExceptionRecord->ExceptionCode)) {
        if (g_fatalLogCount.fetch_add(1) < 8) {
            LogExceptionDetails("VEH", info);
        }
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

LONG WINAPI TopLevelCrashLogger(PEXCEPTION_POINTERS info) {
    LogExceptionDetails("Unhandled", info);
    return EXCEPTION_CONTINUE_SEARCH;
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
    std::unique_lock lock(mutex_);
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

    if (g_vehHandle == nullptr) {
        g_vehHandle = AddVectoredExceptionHandler(1, VectoredCrashLogger);
        SetUnhandledExceptionFilter(TopLevelCrashLogger);
    }

    DSR_LOG_INFO("sdk", "Initializing DSR Open-Source Modding SDK v0.1.0");
    DSR_LOG_INFO("sdk", "Main module base=0x%llx size=0x%llx",
        static_cast<unsigned long long>(mem::MainModuleBase()),
        static_cast<unsigned long long>(mem::MainModuleSize()));

    if (!ctx_.hooks.Initialize()) {
        DSR_LOG_ERROR("sdk", "Failed to initialize HookManager");
        return false;
    }

    ctx_.dinput8Created = dinput8Notified_;

    for (auto factory : BuiltInModRegistry()) {
        auto mod = factory();
        if (!mod) {
            continue;
        }
        const std::string name(mod->Name());
        const std::string ver(mod->Version());
        DSR_LOG_INFO("sdk", "Loading module '%s' (%s)", name.c_str(), ver.c_str());
        if (mod->OnLoad(ctx_)) {
            if (dinput8Notified_) {
                mod->OnDirectInput8Create(ctx_);
            }
            loadedMods_.push_back(std::move(mod));
        } else {
            DSR_LOG_WARN("sdk", "Module '%s' declined or failed OnLoad", name.c_str());
        }
    }

    initialized_ = true;
    initCv_.notify_all();
    DSR_LOG_INFO("sdk", "SDK initialization complete (%zu active module(s))", loadedMods_.size());
    return true;
}

void SdkRuntime::NotifyDirectInput8Create() {
    std::unique_lock lock(mutex_);
    initCv_.wait_for(lock, std::chrono::milliseconds(500), [this]() { return initialized_; });
    if (dinput8Notified_) {
        return;
    }
    dinput8Notified_ = true;
    ctx_.dinput8Created = true;

    DSR_LOG_INFO("sdk", "DirectInput8Create invoked on thread %lu (initialized=%d)",
        static_cast<unsigned long>(GetCurrentThreadId()),
        initialized_ ? 1 : 0);

    if (initialized_) {
        for (auto& mod : loadedMods_) {
            if (mod) {
                mod->OnDirectInput8Create(ctx_);
            }
        }
    }
}

void SdkRuntime::Shutdown() {
    std::unique_lock lock(mutex_);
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
    if (g_vehHandle != nullptr) {
        RemoveVectoredExceptionHandler(g_vehHandle);
        g_vehHandle = nullptr;
    }
    log::Shutdown();
    initialized_ = false;
}

} // namespace dsr
