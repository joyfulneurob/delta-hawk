// SPDX-License-Identifier: MIT
// delta-hawk / src/features/aimbot.cpp
// 瞄准辅助：目标筛选 -> 角度求解 -> 平滑 & 人类化 -> 输出相对鼠标位移。
// 不写游戏内存、不改视角，纯输入层注入，规避服务端权威校验与内存写检测。
#include <algorithm>
#include <cmath>
#include <cstdio>

#include "dh/features.h"

namespace dh {
namespace {

// 每度对应的屏幕像素（用于把角度误差换算成鼠标位移）
float PixelsPerDegreeX(const Camera& cam, int width) {
    return static_cast<float>(width) / std::max(30.0f, cam.fov);
}

float PixelsPerDegreeY(const Camera& cam, int width, int height) {
    const float aspect = static_cast<float>(width) / std::max(1.0f, static_cast<float>(height));
    const float halfV = std::atan(std::tan(cam.fov * 0.5f * kDeg2Rad) / aspect);
    const float vfov = 2.0f * halfV * kRad2Deg;
    return static_cast<float>(height) / std::max(20.0f, vfov);
}

Vec3 AimPoint(const Entity& e, int bone) {
    if (!e.hasBones) return e.position;
    switch (bone) {
        case 0:
            return e.bones.head;
        case 1:
            return e.bones.chest;
        case 2:
            return e.bones.pelvis;
        default:
            return e.bones.chest;
    }
}

}  // namespace

const Entity* Aimbot::SelectTarget(const FrameContext& ctx, float& outScreenDist) const {
    const float cx = ctx.width * 0.5f;
    const float cy = ctx.height * 0.5f;
    const float maxDist = ctx.settings.aimFov;

    const Entity* best = nullptr;
    float bestScore = 1e9f;

    for (const Entity& e : ctx.snap.entities) {
        if (e.kind != ActorKind::kEnemyPlayer && e.kind != ActorKind::kAi) continue;
        if (e.isLocal) continue;
        if (e.distance > ctx.settings.espMaxDistance) continue;
        if (ctx.settings.aimVisibleOnly && !e.visible) continue;

        const Vec3 aimAt = AimPoint(e, ctx.settings.aimBone);
        const ScreenPoint sp = WorldToScreen(aimAt, ctx.snap.camera, ctx.width, ctx.height);
        if (sp.depth <= 0.01f) continue;

        const float dx = sp.pos.x - cx;
        const float dy = sp.pos.y - cy;
        const float dist = std::sqrt(dx * dx + dy * dy);
        if (dist > maxDist) continue;

        // 评分：屏幕距离为主，3D 距离为辅（越近越优先），AI 稍微降权
        float score = dist + e.distance * 0.5f;
        if (e.kind == ActorKind::kAi) score += 15.0f;
        if (score < bestScore) {
            bestScore = score;
            best = &e;
            outScreenDist = dist;
        }
    }
    return best;
}

AimDebug Aimbot::Update(const FrameContext& ctx, bool aimKeyDown, MouseMoveFn move,
                        float deltaMs) {
    AimDebug dbg{};
    if (!ctx.settings.aimEnabled || !aimKeyDown || !move) return dbg;
    if (!ctx.snap.valid || ctx.snap.entities.empty()) return dbg;

    float screenDist = 0.0f;
    const Entity* target = SelectTarget(ctx, screenDist);
    if (!target) return dbg;

    const Vec3 aimPoint = AimPoint(*target, ctx.settings.aimBone);
    const Vec3 delta = aimPoint - ctx.snap.camera.location;
    if (delta.Length() < 10.0f) return dbg;

    const Rotator want = VectorToRotator(delta);
    const float dYaw = NormalizeAngle(want.yaw - ctx.snap.camera.rotation.yaw);
    const float dPitch = NormalizeAngle(want.pitch - ctx.snap.camera.rotation.pitch);

    // 死区：极小误差不动作，避免抖动被行为分析识别
    if (std::fabs(dYaw) < 0.05f && std::fabs(dPitch) < 0.05f) return dbg;

    // 平滑 + 单帧上限（time-scaled，掉帧时不会一帧甩到底）
    const float frameScale = std::clamp(deltaMs / 8.0f, 0.5f, 3.0f);
    float stepYaw = SmoothStepMax(dYaw, ctx.settings.aimSmoothing, ctx.settings.aimMaxStep * frameScale);
    float stepPitch =
        SmoothStepMax(dPitch, ctx.settings.aimSmoothing, ctx.settings.aimMaxStep * frameScale);

    // 人类化：低频正弦抖动（0.7~1.3 系数），不改变整体收敛方向
    if (ctx.settings.aimHumanize) {
        jitterPhase_ += 0.12f * frameScale;
        const float wobble = 1.0f + std::sin(jitterPhase_) * ctx.settings.aimJitter * 0.2f;
        stepYaw *= wobble;
        stepPitch *= wobble;
        // 极小的随机偏移（±0.01 度），模拟手部微颤
        stepYaw += std::sin(jitterPhase_ * 2.3f) * 0.01f;
        stepPitch += std::cos(jitterPhase_ * 1.7f) * 0.01f;
    }

    const float pxPerDegX = PixelsPerDegreeX(ctx.snap.camera, ctx.width);
    const float pxPerDegY = PixelsPerDegreeY(ctx.snap.camera, ctx.width, ctx.height);

    float dx = stepYaw * pxPerDegX * sensitivityScale_;
    float dy = -stepPitch * pxPerDegY * sensitivityScale_;   // 屏幕 Y 向下为正

    // 单帧位移上限，防止瞬移式甩枪
    const float maxPx = std::max(4.0f, ctx.settings.aimMaxStep * pxPerDegX * 0.35f);
    dx = std::clamp(dx, -maxPx, maxPx);
    dy = std::clamp(dy, -maxPx, maxPx);

    if (std::fabs(dx) >= 0.5f || std::fabs(dy) >= 0.5f) {
        move(dx, dy);
    }

    dbg.hasTarget = true;
    dbg.target = target->address;
    dbg.targetAngleX = dYaw;
    dbg.targetAngleY = dPitch;
    dbg.appliedDx = dx;
    dbg.appliedDy = dy;
    return dbg;
}

}  // namespace dh
