# DSR Open-Source In-Process Modding SDK (`dinput8.dll`)

An open-source C++20 modding framework for **DARK SOULS: REMASTERED** (`DarkSoulsRemastered.exe`), built as a drop-in Windows x64 `dinput8.dll` proxy powered by **MinHook** (`v1.3.4`).

> **Safety reminder:** Always launch the game **offline** (and back up `%USERPROFILE%\Documents\NBGI\DARK SOULS REMASTERED`) whenever `dinput8.dll` or any hooks/mods are installed.

## Features

- **Clean `dinput8.dll` Proxy (`src/proxy/`):** Forwards all 6 system `dinput8.dll` exports (`DirectInput8Create`, `DllCanUnloadNow`, `DllGetClassObject`, `DllRegisterServer`, `DllUnregisterServer`, `GetdfDIJoystick`) to `C:\Windows\System32\dinput8.dll`.
- **Inline & VTable Hooking (`dsr::hook::HookManager`):** Safe RAII wrapper over MinHook (`MH_CreateHook` / `MH_EnableHook`) plus `VirtualProtect`-guarded vtable slot patching.
- **Memory & Signature Utilities (`dsr::mem`):** Rebasing from `0x140000000`, `VirtualQuery`-validated reads, safe patching, pointer-chain resolution, and IDA-style byte pattern scanning.
- **MSVC x64 RTTI Inspector (`dsr::rtti`):** Runtime type name lookup via `CompleteObjectLocator` (`vptr[-1]`).
- **Modular `dsr::IMod` System:** Register independent gameplay, physics, or multiplayer/session modules using `DSR_REGISTER_MOD(...)`.
- **Verified Static Addresses (`dsr_sdk/engine/addresses.hpp`):** Grounded in static/Ghidra analysis of `DarkSoulsRemastered.exe` (`WorldChrManImp`, `FrpgSessionManagerImp`, `FrpgNetManImp`, `MsbMan`).

## Build

```powershell
$env:PATH = ([Environment]::GetEnvironmentVariable("PATH", "User")) + ";" + $env:PATH
cmake -S mods/sdk -B mods/sdk/build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build mods/sdk/build
ctest --test-dir mods/sdk/build --output-on-failure
```

Outputs:
- `mods/sdk/build/dinput8.dll`
- `mods/sdk/build/dsr_sdk_tests.exe`

## Reversible Deployment

Use [scripts/deploy_sdk.ps1](../../scripts/deploy_sdk.ps1):

```powershell
# Install dinput8.dll + dsr_sdk.ini alongside DarkSoulsRemastered.exe
powershell -ExecutionPolicy Bypass -File scripts/deploy_sdk.ps1 -Action install

# Check deployed status
powershell -ExecutionPolicy Bypass -File scripts/deploy_sdk.ps1 -Action status

# Remove SDK files cleanly (leaves original game untouched)
powershell -ExecutionPolicy Bypass -File scripts/deploy_sdk.ps1 -Action uninstall
```
