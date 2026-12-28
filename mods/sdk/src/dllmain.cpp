#include "dsr_sdk/sdk.hpp"

#include <windows.h>

namespace dsr::proxy {
void UnloadSystemDinput8();
}

namespace {

DWORD WINAPI SdkBootstrapThread(LPVOID param) {
    auto hMod = static_cast<HMODULE>(param);
    dsr::SdkRuntime::Instance().Initialize(hMod);
    return 0;
}

} // namespace

BOOL APIENTRY DllMain(HMODULE hModule, DWORD ulReasonForCall, LPVOID /*lpReserved*/) {
    if (ulReasonForCall == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hModule);
        HANDLE thread = CreateThread(nullptr, 0, SdkBootstrapThread, hModule, 0, nullptr);
        if (thread != nullptr) {
            CloseHandle(thread);
        }
    } else if (ulReasonForCall == DLL_PROCESS_DETACH) {
        dsr::SdkRuntime::Instance().Shutdown();
        dsr::proxy::UnloadSystemDinput8();
    }
    return TRUE;
}
