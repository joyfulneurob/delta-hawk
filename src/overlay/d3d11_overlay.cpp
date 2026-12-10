// SPDX-License-Identifier: MIT
// delta-hawk / src/overlay/d3d11_overlay.cpp
// D3D11 + ImGui 透明覆盖层。技术要点：
//   1) DwmExtendFrameIntoClientArea(-1) 让窗口背景全透明，D3D 画面直接叠在游戏上
//   2) WS_EX_TOOLWINDOW 不进 Alt-Tab；WS_EX_TRANSPARENT 实现鼠标穿透
//   3) SetWindowDisplayAffinity(WDA_EXCLUDEFROMCAPTURE) 实现 streamproof
//   4) 不 Hook 游戏 Present，独立 swapchain，游戏崩溃不影响本程序
#include "dh/overlay.h"

#ifdef _WIN32
#include <windows.h>
#include <d3d11.h>
#include <dwmapi.h>
#include <dxgi.h>

#include <chrono>
#include <cstdio>
#include <cwchar>
#include <cstring>

#ifdef _MSC_VER
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "dwmapi.lib")
#endif

#include "imgui.h"
#include "backends/imgui_impl_dx11.h"
#include "backends/imgui_impl_win32.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam,
                                                             LPARAM lParam);

namespace dh {
namespace {

constexpr wchar_t kWindowClass[] = L"DH_OVL_9F3C";

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (ImGui::GetCurrentContext() &&
        ImGui_ImplWin32_WndProcHandler(hwnd, msg, wParam, lParam))
        return true;

    switch (msg) {
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
        case WM_SIZE:
            return 0;
        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

double NowSeconds() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

}  // namespace

Overlay::~Overlay() { Destroy(); }

bool Overlay::Create(const std::string& title, int width, int height, bool streamproof) {
    width_ = width;
    height_ = height;
    streamproof_ = streamproof;

    // 窗口类随机化：每次运行生成不同类名，降低特征匹配
    wchar_t cls[64];
    std::swprintf(cls, 64, L"DH_%04X%04X", GetTickCount() & 0xFFFF, GetCurrentProcessId() & 0xFFFF);

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = cls;
    if (!RegisterClassExW(&wc)) return false;

    // UTF-8 -> UTF-16：窗口标题来自 config.ini / 命令行，仅用于本地识别，不进 Alt-Tab
    wchar_t wtitle[128] = L"";
    if (!title.empty()) {
        MultiByteToWideChar(CP_UTF8, 0, title.c_str(), -1, wtitle,
                            static_cast<int>(sizeof(wtitle) / sizeof(wtitle[0])));
    }

    const int x = 0, y = 0;
    hwnd_ = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_LAYERED,
        cls, wtitle, WS_POPUP, x, y, width, height, nullptr, nullptr, wc.hInstance, nullptr);
    if (!hwnd_) return false;

    // 全屏覆盖
    SetWindowPos(static_cast<HWND>(hwnd_), HWND_TOPMOST, 0, 0, width_, height_,
                 SWP_NOACTIVATE | SWP_SHOWWINDOW);

    // 背景透明：DWM 帧扩展到整个客户区，D3D 的 alpha 输送给合成器
    MARGINS margins = {-1, -1, -1, -1};
    DwmExtendFrameIntoClientArea(static_cast<HWND>(hwnd_), &margins);

    if (streamproof_) SetStreamproof(true);

    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferCount = 2;
    sd.BufferDesc.Width = width_;
    sd.BufferDesc.Height = height_;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferDesc.RefreshRate.Numerator = 144;
    sd.BufferDesc.RefreshRate.Denominator = 1;
    sd.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = static_cast<HWND>(hwnd_);
    sd.SampleDesc.Count = 1;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

    UINT flags = 0;
#ifndef NDEBUG
    flags |= D3D11_CREATE_DEVICE_DEBUG;
#endif

    D3D_FEATURE_LEVEL level{};
    const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1,
                                        D3D_FEATURE_LEVEL_10_0};
    HRESULT hr = D3D11CreateDeviceAndSwapChain(
        nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, levels, 3, D3D11_SDK_VERSION, &sd,
        reinterpret_cast<IDXGISwapChain**>(&swapchain_), reinterpret_cast<ID3D11Device**>(&device_),
        &level, reinterpret_cast<ID3D11DeviceContext**>(&context_));
    if (FAILED(hr)) {
        std::printf("[overlay] D3D11CreateDeviceAndSwapChain 失败: 0x%08lX\n", hr);
        return false;
    }

    CreateRenderTarget();

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.IniFilename = nullptr;   // 不落 imgui.ini，减少磁盘痕迹

    ImGui::StyleColorsDark();
    ImGui_ImplWin32_Init(hwnd_);
    ImGui_ImplDX11_Init(static_cast<ID3D11Device*>(device_),
                        static_cast<ID3D11DeviceContext*>(context_));

    ready_ = true;
    lastFrameTime_ = NowSeconds();
    return true;
}

void Overlay::CreateRenderTarget() {
    if (!swapchain_ || !device_) return;

    ID3D11Texture2D* back = nullptr;
    auto* sc = static_cast<IDXGISwapChain*>(swapchain_);
    // 用 IID_ 常量而不是 __uuidof：后者是 MSVC 扩展，MinGW 下无法编译
    if (FAILED(sc->GetBuffer(0, IID_ID3D11Texture2D, reinterpret_cast<void**>(&back))) || !back)
        return;
    static_cast<ID3D11Device*>(device_)
        ->CreateRenderTargetView(back, nullptr, reinterpret_cast<ID3D11RenderTargetView**>(&rtv_));
    back->Release();
}

void Overlay::ReleaseRenderTarget() {
    if (rtv_) {
        static_cast<ID3D11RenderTargetView*>(rtv_)->Release();
        rtv_ = nullptr;
    }
}

void Overlay::Destroy() {
    if (!hwnd_ && !device_) return;

    if (ready_) {
        ImGui_ImplDX11_Shutdown();
        ImGui_ImplWin32_Shutdown();
        ImGui::DestroyContext();
        ready_ = false;
    }

    ReleaseRenderTarget();
    if (swapchain_) {
        static_cast<IDXGISwapChain*>(swapchain_)->Release();
        swapchain_ = nullptr;
    }
    if (context_) {
        static_cast<ID3D11DeviceContext*>(context_)->Release();
        context_ = nullptr;
    }
    if (device_) {
        static_cast<ID3D11Device*>(device_)->Release();
        device_ = nullptr;
    }
    if (hwnd_) {
        DestroyWindow(static_cast<HWND>(hwnd_));
        hwnd_ = nullptr;
    }
}

void Overlay::SetStreamproof(bool on) {
    streamproof_ = on;
    if (!hwnd_) return;
    // WDA_EXCLUDEFROMCAPTURE = 0x11 (Win10 2004+)，旧系统回退为 WDA_MONITOR
    const DWORD affinity = on ? 0x11 : 0x00;
    if (!SetWindowDisplayAffinity(static_cast<HWND>(hwnd_), affinity)) {
        SetWindowDisplayAffinity(static_cast<HWND>(hwnd_), on ? 0x01 : 0x00);
    }
}

void Overlay::SetClickThrough(bool on) {
    if (!hwnd_ || clickThrough_ == on) return;
    clickThrough_ = on;

    LONG_PTR ex = GetWindowLongPtrW(static_cast<HWND>(hwnd_), GWL_EXSTYLE);
    if (on)
        ex |= WS_EX_TRANSPARENT;
    else
        ex &= ~WS_EX_TRANSPARENT;
    SetWindowLongPtrW(static_cast<HWND>(hwnd_), GWL_EXSTYLE, ex);
}

void Overlay::Resize(int width, int height) {
    if (width == width_ && height == height_) return;
    width_ = width;
    height_ = height;
    if (!swapchain_) return;

    ReleaseRenderTarget();
    auto* sc = static_cast<IDXGISwapChain*>(swapchain_);
    sc->ResizeBuffers(0, static_cast<UINT>(width_), static_cast<UINT>(height_), DXGI_FORMAT_UNKNOWN,
                      0);
    CreateRenderTarget();
    if (hwnd_) SetWindowPos(static_cast<HWND>(hwnd_), HWND_TOPMOST, 0, 0, width_, height_,
                            SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

bool Overlay::BeginFrame() {
    if (!ready_) return false;

    MSG msg;
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
        if (msg.message == WM_QUIT) return false;
    }

    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();

    // WS_EX_TRANSPARENT 的窗口收不到鼠标消息，手动喂给 ImGui（仅菜单可见时用）
    ImGuiIO& io = ImGui::GetIO();
    POINT cursor{};
    if (GetCursorPos(&cursor) && hwnd_) {
        ScreenToClient(static_cast<HWND>(hwnd_), &cursor);
        io.AddMousePosEvent(static_cast<float>(cursor.x), static_cast<float>(cursor.y));
    }
    io.AddMouseButtonEvent(0, (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0);
    io.AddMouseButtonEvent(1, (GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0);

    ImGui::NewFrame();

    const double now = NowSeconds();
    const double dt = now - lastFrameTime_;
    lastFrameTime_ = now;
    if (dt > 0.0001) fps_ = static_cast<float>(0.5 / dt + 0.5 * fps_);

    return true;
}

void Overlay::Render(const DrawList& draw) {
    if (!ready_ || !context_) return;

    // 用 ImGui 的 foreground draw list 直接画指令（不进任何窗口，天然全屏覆盖）
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    for (const DrawCmd& c : draw.Commands()) {
        const ImU32 col = ImGui::GetColorU32(ImVec4(c.color.r, c.color.g, c.color.b, c.color.a));
        switch (c.type) {
            case DrawCmd::Type::kLine:
                dl->AddLine(ImVec2(c.a.x, c.a.y), ImVec2(c.b.x, c.b.y), col, c.thickness);
                break;
            case DrawCmd::Type::kRect:
                dl->AddRect(ImVec2(c.a.x, c.a.y), ImVec2(c.b.x, c.b.y), col, 0.0f, 0, c.thickness);
                break;
            case DrawCmd::Type::kFillRect:
                dl->AddRectFilled(ImVec2(c.a.x, c.a.y), ImVec2(c.b.x, c.b.y), col);
                break;
            case DrawCmd::Type::kCircle:
                dl->AddCircle(ImVec2(c.a.x, c.a.y), c.radius, col, 0, c.thickness);
                break;
            case DrawCmd::Type::kFillCircle:
                dl->AddCircleFilled(ImVec2(c.a.x, c.a.y), c.radius, col, 0);
                break;
            case DrawCmd::Type::kTriangle:
                dl->AddTriangle(ImVec2(c.a.x, c.a.y), ImVec2(c.b.x, c.b.y), ImVec2(c.c.x, c.c.y), col);
                break;
            case DrawCmd::Type::kText: {
                const ImVec2 pos(c.a.x, c.a.y);
                if (c.centered) {
                    const ImVec2 sz = ImGui::CalcTextSize(c.text.c_str());
                    dl->AddText(nullptr, 13.0f * c.fontScale,
                                ImVec2(pos.x - sz.x * 0.5f, pos.y - sz.y * 0.5f), col,
                                c.text.c_str());
                } else {
                    dl->AddText(nullptr, 13.0f * c.fontScale, pos, col, c.text.c_str());
                }
                break;
            }
        }
    }
}

void Overlay::EndFrame() {
    if (!ready_ || !context_ || !swapchain_ || !rtv_) return;

    ImGui::Render();

    auto* ctx = static_cast<ID3D11DeviceContext*>(context_);
    const float clear[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    ctx->OMSetRenderTargets(1, reinterpret_cast<ID3D11RenderTargetView* const*>(&rtv_), nullptr);
    ctx->ClearRenderTargetView(static_cast<ID3D11RenderTargetView*>(rtv_), clear);
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());

    static_cast<IDXGISwapChain*>(swapchain_)->Present(1, 0);   // vsync，降低 GPU 占用
}

bool Overlay::PumpMessages() {
    MSG msg;
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
        if (msg.message == WM_QUIT) return false;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return true;
}

}  // namespace dh

#else  // !_WIN32 -------------------------------------------------------------

namespace dh {

Overlay::~Overlay() {}
bool Overlay::Create(const std::string&, int, int, bool) { return false; }
void Overlay::Destroy() {}
bool Overlay::BeginFrame() { return false; }
void Overlay::Render(const DrawList&) {}
void Overlay::EndFrame() {}
bool Overlay::PumpMessages() { return false; }
void Overlay::SetStreamproof(bool) {}
void Overlay::SetClickThrough(bool) {}
void Overlay::Resize(int w, int h) { width_ = w; height_ = h; }

}  // namespace dh

#endif
