#include "dsr_sdk/hook.hpp"
#include "dsr_sdk/log.hpp"
#include "dsr_sdk/memory.hpp"

#include <MinHook.h>
#include <windows.h>

namespace dsr::hook {

bool HookManager::Initialize() {
    if (initialized_) {
        return true;
    }
    const MH_STATUS st = MH_Initialize();
    if (st != MH_OK && st != MH_ERROR_ALREADY_INITIALIZED) {
        DSR_LOG_ERROR("hook", "MH_Initialize failed: %s", MH_StatusToString(st));
        return false;
    }
    initialized_ = true;
    return true;
}

void HookManager::Shutdown() {
    if (!initialized_) {
        return;
    }
    DisableAll();
    for (const auto target : inlineTargets_) {
        MH_RemoveHook(reinterpret_cast<LPVOID>(target));
    }
    inlineTargets_.clear();
    vtablePatches_.clear();

    MH_Uninitialize();
    initialized_ = false;
}

bool HookManager::Create(
    const std::string& name,
    std::uintptr_t targetAddress,
    void* detour,
    void** originalOut) {
    if (!initialized_ || targetAddress == 0 || detour == nullptr) {
        DSR_LOG_ERROR("hook", "Invalid Create request for '%s'", name.c_str());
        return false;
    }

    LPVOID target = reinterpret_cast<LPVOID>(targetAddress);
    const MH_STATUS createSt = MH_CreateHook(target, detour, originalOut);
    if (createSt != MH_OK) {
        DSR_LOG_ERROR("hook", "MH_CreateHook('%s' @ 0x%llx) failed: %s",
            name.c_str(),
            static_cast<unsigned long long>(targetAddress),
            MH_StatusToString(createSt));
        return false;
    }

    inlineTargets_.push_back(targetAddress);
    DSR_LOG_INFO("hook", "Queued inline hook '%s' @ 0x%llx",
        name.c_str(),
        static_cast<unsigned long long>(targetAddress));
    return true;
}

bool HookManager::EnableAll() {
    if (!initialized_) {
        return false;
    }
    const MH_STATUS st = MH_EnableHook(MH_ALL_HOOKS);
    if (st != MH_OK && st != MH_ERROR_ENABLED) {
        DSR_LOG_ERROR("hook", "MH_EnableHook(ALL) failed: %s", MH_StatusToString(st));
        return false;
    }
    DSR_LOG_INFO("hook", "Enabled all queued inline hooks (%zu total)", inlineTargets_.size());
    return true;
}

bool HookManager::CreateAndEnable(
    const std::string& name,
    std::uintptr_t targetAddress,
    void* detour,
    void** originalOut) {
    if (!initialized_ || targetAddress == 0 || detour == nullptr) {
        DSR_LOG_ERROR("hook", "Invalid CreateAndEnable request for '%s'", name.c_str());
        return false;
    }

    LPVOID target = reinterpret_cast<LPVOID>(targetAddress);
    const MH_STATUS createSt = MH_CreateHook(target, detour, originalOut);
    if (createSt != MH_OK) {
        DSR_LOG_ERROR("hook", "MH_CreateHook('%s' @ 0x%llx) failed: %s",
            name.c_str(),
            static_cast<unsigned long long>(targetAddress),
            MH_StatusToString(createSt));
        return false;
    }

    const MH_STATUS enableSt = MH_EnableHook(target);
    if (enableSt != MH_OK) {
        DSR_LOG_ERROR("hook", "MH_EnableHook('%s' @ 0x%llx) failed: %s",
            name.c_str(),
            static_cast<unsigned long long>(targetAddress),
            MH_StatusToString(enableSt));
        MH_RemoveHook(target);
        return false;
    }

    inlineTargets_.push_back(targetAddress);
    DSR_LOG_INFO("hook", "Enabled inline hook '%s' @ 0x%llx",
        name.c_str(),
        static_cast<unsigned long long>(targetAddress));
    return true;
}

bool HookManager::HookVTableSlot(
    const std::string& name,
    std::uintptr_t vtableAddress,
    std::size_t slotIndex,
    void* detour,
    void** originalOut) {
    if (vtableAddress == 0 || detour == nullptr) {
        return false;
    }
    const std::uintptr_t slotAddr = vtableAddress + slotIndex * sizeof(void*);
    auto current = mem::TryRead<void*>(slotAddr);
    if (!current) {
        DSR_LOG_ERROR("hook", "VTable slot unreadable for '%s' @ 0x%llx[%zu]",
            name.c_str(),
            static_cast<unsigned long long>(vtableAddress),
            slotIndex);
        return false;
    }

    if (originalOut != nullptr) {
        *originalOut = *current;
    }
    if (!mem::WriteBytes(slotAddr, &detour, sizeof(void*))) {
        DSR_LOG_ERROR("hook", "Failed writing VTable slot for '%s' @ 0x%llx",
            name.c_str(),
            static_cast<unsigned long long>(slotAddr));
        return false;
    }

    vtablePatches_.push_back(VTablePatch{name, slotAddr, *current});
    DSR_LOG_INFO("hook", "Patched VTable '%s' slot[%zu] @ 0x%llx",
        name.c_str(),
        slotIndex,
        static_cast<unsigned long long>(slotAddr));
    return true;
}

bool HookManager::DisableAll() {
    bool ok = true;
    if (initialized_) {
        const MH_STATUS st = MH_DisableHook(MH_ALL_HOOKS);
        if (st != MH_OK && st != MH_ERROR_NOT_INITIALIZED) {
            DSR_LOG_WARN("hook", "MH_DisableHook(ALL) returned: %s", MH_StatusToString(st));
            ok = false;
        }
    }
    for (auto it = vtablePatches_.rbegin(); it != vtablePatches_.rend(); ++it) {
        if (!mem::WriteBytes(it->slotAddress, &it->originalFn, sizeof(void*))) {
            ok = false;
        }
    }
    return ok;
}

} // namespace dsr::hook
