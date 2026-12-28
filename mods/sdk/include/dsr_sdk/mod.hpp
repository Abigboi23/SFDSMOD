#pragma once

#include <memory>
#include <string_view>

namespace dsr {

struct SdkContext;

/// Base interface for modular gameplay/engine/session mods built on the SDK.
class IMod {
public:
    virtual ~IMod() = default;

    virtual std::string_view Name() const = 0;
    virtual std::string_view Version() const = 0;

    /// Called once during SDK startup after MinHook is initialized.
    virtual bool OnLoad(SdkContext& ctx) = 0;

    /// Called on the game's first DirectInput8Create call (after CRT/WinMain startup).
    virtual void OnDirectInput8Create(SdkContext& /*ctx*/) {}

    /// Called during DLL_PROCESS_DETACH before hooks are torn down.
    virtual void OnUnload(SdkContext& ctx) = 0;
};

/// Optional helper for registering built-in modules compiled into dinput8.dll.
using ModFactoryFn = std::unique_ptr<IMod>(*)();

void RegisterBuiltInModFactory(ModFactoryFn factory);

template <typename TMod>
struct AutoRegisterMod {
    AutoRegisterMod() {
        RegisterBuiltInModFactory([]() -> std::unique_ptr<IMod> {
            return std::make_unique<TMod>();
        });
    }
};

} // namespace dsr

#define DSR_REGISTER_MOD(ModClass) \
    static ::dsr::AutoRegisterMod<ModClass> g_dsrAutoReg_##ModClass
