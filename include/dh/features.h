// SPDX-License-Identifier: MIT
// delta-hawk / include/dh/features.h
// 功能层：纯计算，不碰 Win32/D3D，输入输出都是结构体，因此可在任意平台单测。
#pragma once

#include <functional>
#include <vector>

#include "dh/config.h"
#include "dh/draw.h"
#include "dh/engine.h"

namespace dh {

// 输入注入抽象：dx/dy 为相对鼠标位移（像素）
using MouseMoveFn = std::function<void(float dx, float dy)>;

struct FrameContext {
    const WorldSnapshot& snap;
    const Settings& settings;
    int width = 1920;
    int height = 1080;
    float fps = 0.0f;
};

struct AimDebug {
    bool hasTarget = false;
    uint64_t target = 0;
    float targetAngleX = 0.0f;
    float targetAngleY = 0.0f;
    float appliedDx = 0.0f;
    float appliedDy = 0.0f;
};

class EspRenderer {
public:
    void Render(const FrameContext& ctx, DrawList& draw);

    // 供菜单/调试使用
    int LastTargetCount() const { return lastTargetCount_; }

private:
    void DrawPlayer(const FrameContext& ctx, DrawList& draw, const Entity& e);
    void DrawSkeleton(const FrameContext& ctx, DrawList& draw, const Entity& e, const Color& color);
    void DrawRadar(const FrameContext& ctx, DrawList& draw);
    void DrawOffscreenIndicator(const FrameContext& ctx, DrawList& draw, const Entity& e);

    int lastTargetCount_ = 0;
};

class Aimbot {
public:
    // 返回本帧调试信息；deltaMs 用于速度上限换算
    AimDebug Update(const FrameContext& ctx, bool aimKeyDown, MouseMoveFn move, float deltaMs);

    void SetSensitivityScale(float s) { sensitivityScale_ = s; }
    float SensitivityScale() const { return sensitivityScale_; }

private:
    const Entity* SelectTarget(const FrameContext& ctx, float& outScreenDist) const;

    float sensitivityScale_ = 0.22f;   // 度 -> 像素 的换算系数（按游戏内灵敏度标定）
    float jitterPhase_ = 0.0f;
};

// 把屏幕坐标限制在安全区（防止自瞄把准星拖出窗口）
Vec2 ClampToScreen(const Vec2& p, int width, int height);

}  // namespace dh
