// SPDX-License-Identifier: MIT
// delta-hawk / src/main.cpp
// 程序入口：附加 -> 每帧抓世界 -> 功能层计算 -> 独立 Overlay 呈现。
// 设计原则：只读游戏内存，绝不写入；所有副作用只发生在自己的窗口与输入层。
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>

#include "dh/config.h"
#include "dh/draw.h"
#include "dh/engine.h"
#include "dh/features.h"
#include "dh/overlay.h"
#include "dh/process.h"

#ifdef _WIN32
#include <windows.h>
#endif

namespace {

#ifdef _WIN32
void MoveMouse(float dx, float dy) {
    INPUT in{};
    in.type = INPUT_MOUSE;
    in.mi.dx = static_cast<LONG>(dx);
    in.mi.dy = static_cast<LONG>(dy);
    in.mi.dwFlags = MOUSEEVENTF_MOVE;
    SendInput(1, &in, sizeof(INPUT));
}

bool KeyDown(int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; }

// DPI 感知：不做这一步，150% 缩放的笔记本上 GetSystemMetrics(SM_CXSCREEN) 返回
// 逻辑像素（如 1280x720），覆盖窗口建得比屏幕小，ESP 只画在左上角且整体偏移。
// 三种 API 按可用性递减尝试，覆盖 Win7 ~ Win11：
//   1) SetProcessDpiAwarenessContext(PER_MONITOR_AWARE_V2)  Win10 1703+（最正确）
//   2) SetProcessDpiAwareness(2)                            Win8.1+  (shcore.dll)
//   3) SetProcessDPIAware()                                 Vista+   (user32)
// 全部用 GetProcAddress 动态取，避免老系统导入失败。manifest 里也声明了，双保险。
void EnableDpiAwareness() {
    using SetCtxFn = BOOL(WINAPI*)(HANDLE);
    using SetAwareFn = HRESULT(WINAPI*)(int);

    // FARPROC -> 具体函数指针：直接 reinterpret_cast 会触发 -Wcast-function-type，
    // 用 memcpy 中转既无警告也不违反严格别名
    auto fetch = [](HMODULE mod, const char* name, auto& out) {
        FARPROC raw = GetProcAddress(mod, name);
        out = nullptr;
        static_assert(sizeof(out) == sizeof(raw), "function pointer size mismatch");
        std::memcpy(&out, &raw, sizeof(out));
        return out != nullptr;
    };

    if (HMODULE user32 = GetModuleHandleW(L"user32.dll")) {
        SetCtxFn fn = nullptr;
        if (fetch(user32, "SetProcessDpiAwarenessContext", fn)) {
            // DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 == (HANDLE)-4
            if (fn(reinterpret_cast<HANDLE>(static_cast<INT_PTR>(-4)))) return;
        }
    }
    if (HMODULE shcore = LoadLibraryW(L"shcore.dll")) {
        SetAwareFn fn = nullptr;
        if (fetch(shcore, "SetProcessDpiAwareness", fn)) {
            // PROCESS_PER_MONITOR_DPI_AWARE == 2
            if (SUCCEEDED(fn(2))) return;
        }
    }
    SetProcessDPIAware();   // 兜底：系统级 DPI 感知
}

void GetDesktopSize(int& w, int& h) {
    // 进程已 DPI aware，这里拿到的是物理像素，与覆盖窗口/投影坐标一致
    w = GetSystemMetrics(SM_CXSCREEN);
    h = GetSystemMetrics(SM_CYSCREEN);
}

// 简易热键边沿检测
class EdgeKey {
public:
    explicit EdgeKey(int vk) : vk_(vk) {}
    bool Pressed() {
        const bool down = (GetAsyncKeyState(vk_) & 0x8000) != 0;
        const bool edge = down && !last_;
        last_ = down;
        return edge;
    }

private:
    int vk_ = 0;
    bool last_ = false;
};
#else
void MoveMouse(float, float) {}
bool KeyDown(int) { return false; }
void GetDesktopSize(int& w, int& h) { w = 1920; h = 1080; }
struct EdgeKey {
    explicit EdgeKey(int) {}
    bool Pressed() { return false; }
};
#ifndef VK_F1
#define VK_F1 0x70
#endif
#endif

constexpr const char* kVersion = "0.9.1";
constexpr const char* kDefaultOffsets = "config/offsets.ini";
constexpr const char* kDefaultConfig = "config/config.ini";

// 候选进程名：不同渠道共用同一客户端二进制名
const std::vector<std::string> kProcessNames = {
    "DeltaForceClient-Win64-Shipping.exe",
    "DeltaForceClient.exe",
    "DeltaForce-Win64-Shipping.exe",
};

std::string FormatStatus(const dh::WorldSnapshot& snap, bool attached, dh::ReaderKind kind) {
    char buf[256];
    const char* kindName = kind == dh::ReaderKind::kUserRpm ? "RPM"
                         : kind == dh::ReaderKind::kDriverIo ? "DRIVER"
                                                           : "DMA";
    if (!attached) return "未附加进程";
    std::snprintf(buf, sizeof(buf), "%s 通道 | 实体 %d / 扫描 %d | 读取 %.2f ms",
                  kindName, snap.actorAccepted, snap.actorScanned, snap.readMs);
    return buf;
}

}  // namespace

int main(int argc, char** argv) {
#ifdef _WIN32
    EnableDpiAwareness();   // 必须在任何窗口/尺寸查询之前
#endif
    std::string offsetPath = kDefaultOffsets;
    std::string configPath = kDefaultConfig;
    std::string readerOverride;   // --reader rpm|driver|dma，优先于 config 的 [core] reader
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--offsets") == 0 && i + 1 < argc) offsetPath = argv[++i];
        else if (std::strcmp(argv[i], "--config") == 0 && i + 1 < argc) configPath = argv[++i];
        else if (std::strcmp(argv[i], "--reader") == 0 && i + 1 < argc) readerOverride = argv[++i];
        else if (std::strcmp(argv[i], "--help") == 0) {
            std::printf("delta-hawk %s\n"
                        "  --offsets <path>   偏移文件 (默认 config/offsets.ini)\n"
                        "  --config <path>    配置文件 (默认 config/config.ini)\n"
                        "  --reader <kind>    读取通道: rpm | driver | dma (默认 rpm)\n",
                        kVersion);
            return 0;
        }
    }

#ifdef _WIN32
    // 单实例
    HANDLE mutex = CreateMutexW(nullptr, TRUE, L"Global\\DeltaHawk_Instance");
    if (mutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        std::printf("[main] 已有实例在运行\n");
        return 1;
    }
#endif

    std::printf("delta-hawk %s\n", kVersion);

    dh::IniFile ini;
    if (!ini.Load(offsetPath)) {
        std::printf("[main] 无法加载偏移文件 %s\n", offsetPath.c_str());
        return 1;
    }
    const dh::Offsets offsets = dh::Offsets::FromIni(ini);
    offsets.Dump();

    dh::Settings settings;
    settings.Load(configPath);

    dh::Process proc;
    // 通道选择：CLI --reader > config [core] reader > 默认 rpm
    // 默认 rpm 的理由：不依赖自备驱动，能真正走到 Probe 验证"附加 + 读取"是否可用。
    // 有 ACE 的客户端上 rpm 会被拒（Probe 失败），此时换 driver / dma。
    {
        const std::string kindStr = !readerOverride.empty() ? readerOverride : settings.readerKind;
        dh::ReaderKind kind = dh::ReaderKind::kUserRpm;
        if (kindStr == "driver" || kindStr == "io") kind = dh::ReaderKind::kDriverIo;
        else if (kindStr == "dma") kind = dh::ReaderKind::kDma;
        else if (kindStr != "rpm" && !kindStr.empty()) {
            std::printf("[main] 未知读取通道 '%s'，回退 rpm（可选: rpm|driver|dma）\n", kindStr.c_str());
        }
        proc.SetReaderKind(kind);
        const char* label = kind == dh::ReaderKind::kUserRpm ? "rpm"
                          : kind == dh::ReaderKind::kDriverIo ? "driver" : "dma";
        std::printf("[main] 读取通道: %s\n", label);
    }
    if (!proc.AttachByName(kProcessNames)) {
        std::printf("[main] 未找到游戏进程，已列出当前进程供核对：\n");
        for (const auto& [pid, name] : dh::ListProcesses()) {
            if (name.find("Delta") != std::string::npos || name.find("delta") != std::string::npos)
                std::printf("  pid=%u  %s\n", pid, name.c_str());
        }
        return 1;
    }
    std::printf("[main] 已附加 pid=%u  base=0x%llX\n", proc.Pid(),
                (unsigned long long)proc.BaseAddress());

    if (!proc.Probe()) {
        std::printf("[main] 读取通道不可用。请检查：\n"
                    "  1) 驱动是否加载并创建了设备（见 docs/04-反检测与OPSEC.md）\n"
                    "  2) offsets.ini 中 gworld/gobjects 是否已更新\n");
        return 1;
    }

    int screenW = 0, screenH = 0;
    GetDesktopSize(screenW, screenH);

    dh::Overlay overlay;
    if (!overlay.Create("delta-hawk", screenW, screenH, settings.streamproof)) {
        std::printf("[main] Overlay 创建失败\n");
        return 1;
    }

    dh::Engine engine(proc, offsets);
    dh::EspRenderer esp;
    dh::Aimbot aimbot;

    EdgeKey menuKey(settings.menuKey);
    EdgeKey toggleKey(VK_F1);

    using Clock = std::chrono::steady_clock;
    auto last = Clock::now();
    double fps = 0.0;

    bool running = true;
    while (running) {
#ifdef _WIN32
        if (!overlay.PumpMessages()) break;
#endif
        const auto now = Clock::now();
        const float deltaMs = std::chrono::duration<float, std::milli>(now - last).count();
        last = now;
        if (deltaMs > 0.01f) fps = fps * 0.9 + (1000.0 / deltaMs) * 0.1;

        if (menuKey.Pressed()) {
            settings.menuVisible = !settings.menuVisible;
            overlay.SetClickThrough(!settings.menuVisible);
        }
        if (toggleKey.Pressed()) overlay.SetClickThrough(true);

        overlay.SetStreamproof(settings.streamproof);

        dh::WorldSnapshot snap = engine.Tick();

        dh::FrameContext ctx{snap, settings, screenW, screenH, static_cast<float>(fps)};

        dh::DrawList draw;
        esp.Render(ctx, draw);

        // 瞄准辅助（只在触发键按下时动作）
        const bool aimDown = KeyDown(settings.aimKey);
        if (aimDown && settings.aimEnabled) {
            const dh::AimDebug dbg = aimbot.Update(ctx, aimDown, MoveMouse, deltaMs);
            if (dbg.hasTarget && settings.menuVisible) {
                draw.AddText(dh::Vec2{12.0f, 34.0f}, "AIM", dh::Color{1.0f, 0.4f, 0.4f, 1.0f}, 1.0f);
            }
        }

        if (!overlay.BeginFrame()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(4));
            continue;
        }

        const std::string status = FormatStatus(snap, proc.IsAttached(), proc.GetReaderKind());
        if (dh::DrawMenu(&settings, status.c_str())) {
            settings.Save(configPath);
            std::printf("[main] 配置已保存到 %s\n", configPath.c_str());
        }

        overlay.Render(draw);
        overlay.EndFrame();

        // 菜单隐藏时让出 CPU，避免无意义占用
        if (!settings.menuVisible) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }

    overlay.Destroy();
    proc.Detach();
    std::printf("[main] 已退出\n");
    return 0;
}
