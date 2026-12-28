#include "dsr_sdk/sdk.hpp"

#include <windows.h>

#include <mutex>
#include <string>

namespace {

using FnDirectInput8Create = HRESULT(WINAPI*)(
    HINSTANCE hinst,
    DWORD dwVersion,
    const void* riidltf,
    void** ppvOut,
    void* punkOuter);
using FnDllCanUnloadNow = HRESULT(WINAPI*)();
using FnDllGetClassObject = HRESULT(WINAPI*)(const void* rclsid, const void* riid, void** ppv);
using FnDllRegisterServer = HRESULT(WINAPI*)();
using FnDllUnregisterServer = HRESULT(WINAPI*)();
using FnGetdfDIJoystick = const void*(WINAPI*)();

HMODULE g_realDinput8 = nullptr;
FnDirectInput8Create g_directInput8Create = nullptr;
FnDllCanUnloadNow g_dllCanUnloadNow = nullptr;
FnDllGetClassObject g_dllGetClassObject = nullptr;
FnDllRegisterServer g_dllRegisterServer = nullptr;
FnDllUnregisterServer g_dllUnregisterServer = nullptr;
FnGetdfDIJoystick g_getdfDIJoystick = nullptr;
std::once_flag g_loadOnce;

void LoadRealDinput8() {
    std::call_once(g_loadOnce, []() {
        wchar_t sysDir[MAX_PATH]{};
        const UINT len = GetSystemDirectoryW(sysDir, MAX_PATH);
        if (len == 0 || len >= MAX_PATH) {
            return;
        }
        std::wstring path(sysDir);
        path += L"\\dinput8.dll";
        g_realDinput8 = LoadLibraryW(path.c_str());
        if (g_realDinput8 == nullptr) {
            return;
        }

        g_directInput8Create = reinterpret_cast<FnDirectInput8Create>(
            GetProcAddress(g_realDinput8, "DirectInput8Create"));
        g_dllCanUnloadNow = reinterpret_cast<FnDllCanUnloadNow>(
            GetProcAddress(g_realDinput8, "DllCanUnloadNow"));
        g_dllGetClassObject = reinterpret_cast<FnDllGetClassObject>(
            GetProcAddress(g_realDinput8, "DllGetClassObject"));
        g_dllRegisterServer = reinterpret_cast<FnDllRegisterServer>(
            GetProcAddress(g_realDinput8, "DllRegisterServer"));
        g_dllUnregisterServer = reinterpret_cast<FnDllUnregisterServer>(
            GetProcAddress(g_realDinput8, "DllUnregisterServer"));
        g_getdfDIJoystick = reinterpret_cast<FnGetdfDIJoystick>(
            GetProcAddress(g_realDinput8, "GetdfDIJoystick"));
    });
}

} // namespace

namespace dsr::proxy {
void UnloadSystemDinput8() {
    if (g_realDinput8 != nullptr) {
        FreeLibrary(g_realDinput8);
        g_realDinput8 = nullptr;
    }
}
} // namespace dsr::proxy

extern "C" {

HRESULT WINAPI DirectInput8Create(
    HINSTANCE hinst,
    DWORD dwVersion,
    const void* riidltf,
    void** ppvOut,
    void* punkOuter) {
    LoadRealDinput8();
    static std::once_flag notifyOnce;
    std::call_once(notifyOnce, []() {
        dsr::SdkRuntime::Instance().NotifyDirectInput8Create();
    });
    if (g_directInput8Create == nullptr) {
        return E_FAIL;
    }
    return g_directInput8Create(hinst, dwVersion, riidltf, ppvOut, punkOuter);
}

HRESULT WINAPI DllCanUnloadNow() {
    LoadRealDinput8();
    if (g_dllCanUnloadNow == nullptr) {
        return S_FALSE;
    }
    return g_dllCanUnloadNow();
}

HRESULT WINAPI DllGetClassObject(const void* rclsid, const void* riid, void** ppv) {
    LoadRealDinput8();
    if (g_dllGetClassObject == nullptr) {
        return E_FAIL;
    }
    return g_dllGetClassObject(rclsid, riid, ppv);
}

HRESULT WINAPI DllRegisterServer() {
    LoadRealDinput8();
    if (g_dllRegisterServer == nullptr) {
        return E_FAIL;
    }
    return g_dllRegisterServer();
}

HRESULT WINAPI DllUnregisterServer() {
    LoadRealDinput8();
    if (g_dllUnregisterServer == nullptr) {
        return E_FAIL;
    }
    return g_dllUnregisterServer();
}

const void* WINAPI GetdfDIJoystick() {
    LoadRealDinput8();
    if (g_getdfDIJoystick == nullptr) {
        return nullptr;
    }
    return g_getdfDIJoystick();
}

} // extern "C"
