#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace dsr::hook {

class HookManager {
public:
    bool Initialize();
    void Shutdown();
    bool IsInitialized() const { return initialized_; }

    /// Queues an inline detour via MH_CreateHook without enabling it yet.
    /// Call EnableAll() after queueing a batch to patch all targets in one pass.
    bool Create(
        const std::string& name,
        std::uintptr_t targetAddress,
        void* detour,
        void** originalOut);

    template <typename FnPtr>
    bool Create(
        const std::string& name,
        std::uintptr_t targetAddress,
        FnPtr detour,
        FnPtr* originalOut) {
        return Create(
            name,
            targetAddress,
            reinterpret_cast<void*>(detour),
            reinterpret_cast<void**>(originalOut));
    }

    /// Enables all queued inline hooks in a single MinHook batch pass.
    bool EnableAll();

    /// Installs and enables an inline detour at targetAddress.
    bool CreateAndEnable(
        const std::string& name,
        std::uintptr_t targetAddress,
        void* detour,
        void** originalOut);

    template <typename FnPtr>
    bool CreateAndEnable(
        const std::string& name,
        std::uintptr_t targetAddress,
        FnPtr detour,
        FnPtr* originalOut) {
        return CreateAndEnable(
            name,
            targetAddress,
            reinterpret_cast<void*>(detour),
            reinterpret_cast<void**>(originalOut));
    }

    /// Hooks a virtual function table slot in-place (modifies vtable pointer via VirtualProtect).
    bool HookVTableSlot(
        const std::string& name,
        std::uintptr_t vtableAddress,
        std::size_t slotIndex,
        void* detour,
        void** originalOut);

    bool DisableAll();

private:
    struct VTablePatch {
        std::string name;
        std::uintptr_t slotAddress;
        void* originalFn;
    };

    bool initialized_ = false;
    std::vector<std::uintptr_t> inlineTargets_;
    std::vector<VTablePatch> vtablePatches_;
};

} // namespace dsr::hook
