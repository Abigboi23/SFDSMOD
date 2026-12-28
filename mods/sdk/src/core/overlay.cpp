#include "dsr_sdk/overlay.hpp"

#include "dsr_sdk/hook.hpp"
#include "dsr_sdk/log.hpp"

#include <d3d11.h>
#include <dxgi.h>
#include <windows.h>

#include <imgui.h>
#include <imgui_impl_dx11.h>
#include <imgui_impl_win32.h>

#include <atomic>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(
    HWND hWnd,
    UINT msg,
    WPARAM wParam,
    LPARAM lParam);

namespace dsr::overlay {

namespace {

using FnPresent = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT);
using FnResizeBuffers = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT, UINT, DXGI_FORMAT, UINT);

struct CallbackEntry {
    std::string name;
    RenderCallback fn;
};

std::mutex g_cbMutex;
std::vector<CallbackEntry> g_callbacks;

FnPresent g_origPresent = nullptr;
FnResizeBuffers g_origResizeBuffers = nullptr;
WNDPROC g_origWndProc = nullptr;

ID3D11Device* g_device = nullptr;
ID3D11DeviceContext* g_context = nullptr;
ID3D11RenderTargetView* g_rtv = nullptr;
IDXGISwapChain* g_swapChain = nullptr;
HWND g_hwnd = nullptr;

std::atomic<bool> g_hooksInstalled{false};
std::atomic<bool> g_imguiReady{false};
std::atomic<bool> g_visible{true};
std::atomic<bool> g_shuttingDown{false};
std::atomic<int> g_toggleVk{VK_F2};

void ReleaseRenderTarget() {
    if (g_rtv != nullptr) {
        g_rtv->Release();
        g_rtv = nullptr;
    }
}

void CreateRenderTarget(IDXGISwapChain* swapChain) {
    ReleaseRenderTarget();
    if (swapChain == nullptr || g_device == nullptr) {
        return;
    }
    ID3D11Texture2D* backBuffer = nullptr;
    if (SUCCEEDED(swapChain->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&backBuffer))) &&
        backBuffer != nullptr) {
        g_device->CreateRenderTargetView(backBuffer, nullptr, &g_rtv);
        backBuffer->Release();
    }
}

bool IsMouseMessage(UINT msg) {
    return (msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST) || msg == WM_SETCURSOR;
}

bool IsKeyboardMessage(UINT msg) {
    return msg == WM_KEYDOWN || msg == WM_KEYUP || msg == WM_SYSKEYDOWN ||
           msg == WM_SYSKEYUP || msg == WM_CHAR || msg == WM_SYSCHAR;
}

LRESULT CALLBACK Hook_WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_KEYDOWN && static_cast<int>(wParam) == g_toggleVk.load()) {
        const bool next = !g_visible.load();
        g_visible.store(next);
        DSR_LOG_INFO("overlay", "Toggled overlay visibility -> %s", next ? "visible" : "hidden");
        return 0;
    }

    if (g_imguiReady.load() && g_visible.load()) {
        if (ImGui_ImplWin32_WndProcHandler(hWnd, msg, wParam, lParam)) {
            return TRUE;
        }
        const ImGuiIO& io = ImGui::GetIO();
        if ((io.WantCaptureMouse && IsMouseMessage(msg)) ||
            (io.WantCaptureKeyboard && IsKeyboardMessage(msg))) {
            return TRUE;
        }
    }

    return g_origWndProc != nullptr
        ? CallWindowProcW(g_origWndProc, hWnd, msg, wParam, lParam)
        : DefWindowProcW(hWnd, msg, wParam, lParam);
}

void ApplyDarkSoulsStyle() {
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = 4.0f;
    style.FrameRounding = 3.0f;
    style.ScrollbarRounding = 3.0f;
    style.WindowBorderSize = 1.0f;
    style.FrameBorderSize = 1.0f;
    style.WindowPadding = ImVec2(12.0f, 10.0f);
    style.ItemSpacing = ImVec2(8.0f, 6.0f);

    ImVec4* colors = style.Colors;
    colors[ImGuiCol_WindowBg]         = ImVec4(0.06f, 0.06f, 0.07f, 0.92f);
    colors[ImGuiCol_ChildBg]          = ImVec4(0.08f, 0.08f, 0.09f, 0.85f);
    colors[ImGuiCol_TitleBg]          = ImVec4(0.11f, 0.09f, 0.06f, 1.00f);
    colors[ImGuiCol_TitleBgActive]    = ImVec4(0.18f, 0.14f, 0.08f, 1.00f);
    colors[ImGuiCol_Border]           = ImVec4(0.55f, 0.44f, 0.22f, 0.65f);
    colors[ImGuiCol_FrameBg]          = ImVec4(0.13f, 0.12f, 0.11f, 0.95f);
    colors[ImGuiCol_FrameBgHovered]   = ImVec4(0.22f, 0.19f, 0.14f, 0.95f);
    colors[ImGuiCol_FrameBgActive]    = ImVec4(0.30f, 0.24f, 0.15f, 1.00f);
    colors[ImGuiCol_Button]           = ImVec4(0.26f, 0.20f, 0.11f, 0.90f);
    colors[ImGuiCol_ButtonHovered]    = ImVec4(0.42f, 0.32f, 0.16f, 1.00f);
    colors[ImGuiCol_ButtonActive]     = ImVec4(0.56f, 0.43f, 0.20f, 1.00f);
    colors[ImGuiCol_Header]           = ImVec4(0.30f, 0.23f, 0.12f, 0.85f);
    colors[ImGuiCol_HeaderHovered]    = ImVec4(0.45f, 0.34f, 0.16f, 0.95f);
    colors[ImGuiCol_HeaderActive]     = ImVec4(0.58f, 0.44f, 0.20f, 1.00f);
    colors[ImGuiCol_Tab]              = ImVec4(0.15f, 0.12f, 0.09f, 0.95f);
    colors[ImGuiCol_TabHovered]       = ImVec4(0.38f, 0.29f, 0.15f, 1.00f);
    colors[ImGuiCol_TabSelected]      = ImVec4(0.32f, 0.24f, 0.12f, 1.00f);
    colors[ImGuiCol_Text]             = ImVec4(0.93f, 0.90f, 0.84f, 1.00f);
}

bool EnsureImGuiInitialized(IDXGISwapChain* swapChain) {
    if (g_imguiReady.load()) {
        if (g_swapChain == swapChain && g_rtv == nullptr) {
            CreateRenderTarget(swapChain);
        }
        return g_rtv != nullptr;
    }

    ID3D11Device* dev = nullptr;
    if (FAILED(swapChain->GetDevice(__uuidof(ID3D11Device), reinterpret_cast<void**>(&dev))) || dev == nullptr) {
        return false;
    }

    DXGI_SWAP_CHAIN_DESC desc{};
    if (FAILED(swapChain->GetDesc(&desc)) || desc.OutputWindow == nullptr) {
        dev->Release();
        return false;
    }

    ID3D11DeviceContext* ctx = nullptr;
    dev->GetImmediateContext(&ctx);
    if (ctx == nullptr) {
        dev->Release();
        return false;
    }

    g_swapChain = swapChain;
    g_device = dev;
    g_context = ctx;
    g_hwnd = desc.OutputWindow;

    CreateRenderTarget(swapChain);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.IniFilename = nullptr;
    ApplyDarkSoulsStyle();

    ImGui_ImplWin32_Init(g_hwnd);
    ImGui_ImplDX11_Init(g_device, g_context);

    g_origWndProc = reinterpret_cast<WNDPROC>(
        SetWindowLongPtrW(g_hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(Hook_WndProc)));

    g_imguiReady.store(true);
    DSR_LOG_INFO("overlay", "Initialized D3D11 + ImGui overlay (hwnd=%p, size=%ux%u)",
        static_cast<void*>(g_hwnd),
        desc.BufferDesc.Width,
        desc.BufferDesc.Height);
    return true;
}

HRESULT STDMETHODCALLTYPE Hook_Present(IDXGISwapChain* swapChain, UINT syncInterval, UINT flags) {
    if (!g_shuttingDown.load() && swapChain != nullptr && EnsureImGuiInitialized(swapChain)) {
        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();

        ImGuiIO& io = ImGui::GetIO();
        io.MouseDrawCursor = g_visible.load();

        std::vector<CallbackEntry> snapshot;
        {
            std::scoped_lock lock(g_cbMutex);
            snapshot = g_callbacks;
        }
        for (const auto& entry : snapshot) {
            if (entry.fn) {
                entry.fn();
            }
        }

        ImGui::Render();
        g_context->OMSetRenderTargets(1, &g_rtv, nullptr);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    }

    return g_origPresent(swapChain, syncInterval, flags);
}

HRESULT STDMETHODCALLTYPE Hook_ResizeBuffers(
    IDXGISwapChain* swapChain,
    UINT bufferCount,
    UINT width,
    UINT height,
    DXGI_FORMAT newFormat,
    UINT swapChainFlags) {
    if (g_imguiReady.load()) {
        ImGui_ImplDX11_InvalidateDeviceObjects();
        ReleaseRenderTarget();
    }
    const HRESULT hr = g_origResizeBuffers(swapChain, bufferCount, width, height, newFormat, swapChainFlags);
    if (SUCCEEDED(hr) && g_imguiReady.load()) {
        CreateRenderTarget(swapChain);
        ImGui_ImplDX11_CreateDeviceObjects();
    }
    return hr;
}

bool ResolveSwapChainVTable(void** outPresent, void** outResizeBuffers) {
    const wchar_t* kDummyClass = L"DsrSdkDummyDxgiWindow";
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = kDummyClass;
    RegisterClassExW(&wc);

    HWND dummyHwnd = CreateWindowExW(
        0,
        kDummyClass,
        L"",
        WS_OVERLAPPEDWINDOW,
        0, 0, 100, 100,
        nullptr, nullptr, wc.hInstance, nullptr);
    if (dummyHwnd == nullptr) {
        UnregisterClassW(kDummyClass, wc.hInstance);
        return false;
    }

    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferCount = 1;
    sd.BufferDesc.Width = 100;
    sd.BufferDesc.Height = 100;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = dummyHwnd;
    sd.SampleDesc.Count = 1;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

    D3D_FEATURE_LEVEL featureLevel = D3D_FEATURE_LEVEL_11_0;
    IDXGISwapChain* sc = nullptr;
    ID3D11Device* dev = nullptr;
    ID3D11DeviceContext* ctx = nullptr;

    const HRESULT hr = D3D11CreateDeviceAndSwapChain(
        nullptr,
        D3D_DRIVER_TYPE_HARDWARE,
        nullptr,
        0,
        &featureLevel,
        1,
        D3D11_SDK_VERSION,
        &sd,
        &sc,
        &dev,
        nullptr,
        &ctx);

    bool ok = false;
    if (SUCCEEDED(hr) && sc != nullptr) {
        void** vtable = *reinterpret_cast<void***>(sc);
        *outPresent = vtable[8];
        *outResizeBuffers = vtable[13];
        ok = (*outPresent != nullptr && *outResizeBuffers != nullptr);
    } else {
        DSR_LOG_ERROR("overlay", "Dummy D3D11CreateDeviceAndSwapChain failed: 0x%08lx",
            static_cast<unsigned long>(hr));
    }

    if (ctx != nullptr) ctx->Release();
    if (dev != nullptr) dev->Release();
    if (sc != nullptr) sc->Release();
    DestroyWindow(dummyHwnd);
    UnregisterClassW(kDummyClass, wc.hInstance);
    return ok;
}

} // namespace

OverlayHost& OverlayHost::Instance() {
    static OverlayHost instance;
    return instance;
}

bool OverlayHost::Initialize(hook::HookManager& hooks) {
    if (g_hooksInstalled.load()) {
        return true;
    }

    void* presentFn = nullptr;
    void* resizeFn = nullptr;
    if (!ResolveSwapChainVTable(&presentFn, &resizeFn)) {
        DSR_LOG_ERROR("overlay", "Failed to resolve IDXGISwapChain vtable");
        return false;
    }

    const bool ok1 = hooks.Create(
        "DXGISwapChain_Present",
        reinterpret_cast<std::uintptr_t>(presentFn),
        reinterpret_cast<void*>(&Hook_Present),
        reinterpret_cast<void**>(&g_origPresent));
    const bool ok2 = hooks.Create(
        "DXGISwapChain_ResizeBuffers",
        reinterpret_cast<std::uintptr_t>(resizeFn),
        reinterpret_cast<void*>(&Hook_ResizeBuffers),
        reinterpret_cast<void**>(&g_origResizeBuffers));

    if (!ok1 || !ok2 || !hooks.EnableAll()) {
        DSR_LOG_ERROR("overlay", "Failed hooking IDXGISwapChain::Present / ResizeBuffers");
        return false;
    }

    g_hooksInstalled.store(true);
    DSR_LOG_INFO("overlay", "Hooked IDXGISwapChain::Present=%p ResizeBuffers=%p", presentFn, resizeFn);
    return true;
}

void OverlayHost::Shutdown() {
    g_shuttingDown.store(true);
    if (g_hwnd != nullptr && g_origWndProc != nullptr) {
        SetWindowLongPtrW(g_hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(g_origWndProc));
        g_origWndProc = nullptr;
    }
    if (g_imguiReady.exchange(false)) {
        ImGui_ImplDX11_Shutdown();
        ImGui_ImplWin32_Shutdown();
        ImGui::DestroyContext();
    }
    ReleaseRenderTarget();
    if (g_context != nullptr) {
        g_context->Release();
        g_context = nullptr;
    }
    if (g_device != nullptr) {
        g_device->Release();
        g_device = nullptr;
    }
    g_swapChain = nullptr;
    g_hwnd = nullptr;
    {
        std::scoped_lock lock(g_cbMutex);
        g_callbacks.clear();
    }
}

void OverlayHost::RegisterRenderCallback(std::string name, RenderCallback cb) {
    std::scoped_lock lock(g_cbMutex);
    g_callbacks.push_back(CallbackEntry{std::move(name), std::move(cb)});
}

void OverlayHost::SetVisible(bool visible) { g_visible.store(visible); }
bool OverlayHost::IsVisible() const { return g_visible.load(); }
void OverlayHost::ToggleVisible() { g_visible.store(!g_visible.load()); }
void OverlayHost::SetToggleKey(int vkCode) { g_toggleVk.store(vkCode); }
bool OverlayHost::IsReady() const { return g_imguiReady.load(); }

} // namespace dsr::overlay
