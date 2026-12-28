#pragma once

#include <functional>
#include <string>

namespace dsr::hook {
class HookManager;
}

namespace dsr::overlay {

using RenderCallback = std::function<void()>;

/// Manages the D3D11 IDXGISwapChain + WndProc Dear ImGui overlay host.
/// Hooks only dxgi.dll (not DarkSoulsRemastered.exe .text[0]).
class OverlayHost {
public:
    static OverlayHost& Instance();

    bool Initialize(hook::HookManager& hooks);
    void Shutdown();

    void RegisterRenderCallback(std::string name, RenderCallback cb);
    void SetVisible(bool visible);
    bool IsVisible() const;
    void ToggleVisible();
    void SetToggleKey(int vkCode);

    bool IsReady() const;

private:
    OverlayHost() = default;
};

} // namespace dsr::overlay
