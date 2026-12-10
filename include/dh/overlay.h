// SPDX-License-Identifier: MIT
// delta-hawk / include/dh/overlay.h
// 独立 D3D11 透明覆盖窗口（不注入游戏进程）。
#pragma once

#include <string>

#include "dh/draw.h"

namespace dh {

class Overlay {
public:
    Overlay() = default;
    ~Overlay();

    bool Create(const std::string& title, int width, int height, bool streamproof);
    void Destroy();

    bool BeginFrame();
    void Render(const DrawList& draw);
    void EndFrame();

    // 消息泵；返回 false 表示收到退出
    bool PumpMessages();

    void SetStreamproof(bool on);
    void SetClickThrough(bool on);      // 菜单隐藏时鼠标穿透
    void Resize(int width, int height);

    int Width() const { return width_; }
    int Height() const { return height_; }
    void* NativeWindow() const { return hwnd_; }
    float Fps() const { return fps_; }

    // ImGui 是否已就绪（菜单绘制依赖）
    bool Ready() const { return ready_; }

private:
    void CreateRenderTarget();
    void ReleaseRenderTarget();

    void* hwnd_ = nullptr;
    void* device_ = nullptr;
    void* context_ = nullptr;
    void* swapchain_ = nullptr;
    void* rtv_ = nullptr;
    int width_ = 0;
    int height_ = 0;
    bool ready_ = false;
    bool streamproof_ = false;
    bool clickThrough_ = false;
    float fps_ = 0.0f;
    double lastFrameTime_ = 0.0;
};

// ImGui 菜单：由 overlay 每帧调用；返回是否请求保存配置
bool DrawMenu(void* settingsVoid, const char* statusLine);

}  // namespace dh
