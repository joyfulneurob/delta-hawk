// SPDX-License-Identifier: MIT
// delta-hawk / src/features/esp.cpp
// ESP 实现：方框 / 骨骼 / 血条 / 文本 / 雷达 / 屏幕外指示。只产出 DrawList 指令。
#include <algorithm>
#include <cmath>
#include <cstdio>

#include "dh/features.h"

namespace dh {
namespace {

const Color kEnemy{1.0f, 0.25f, 0.25f, 1.0f};
const Color kEnemyVisible{1.0f, 0.85f, 0.2f, 1.0f};
const Color kAi{1.0f, 0.55f, 0.1f, 1.0f};
const Color kVehicle{0.35f, 0.7f, 1.0f, 1.0f};
const Color kLoot{0.3f, 1.0f, 0.45f, 1.0f};
const Color kText{0.92f, 0.92f, 0.92f, 1.0f};
const Color kShadow{0.0f, 0.0f, 0.0f, 0.85f};

Color KindColor(const Entity& e) {
    switch (e.kind) {
        case ActorKind::kEnemyPlayer:
            return e.visible ? kEnemyVisible : kEnemy;
        case ActorKind::kAi:
            return kAi;
        case ActorKind::kVehicle:
            return kVehicle;
        case ActorKind::kLoot:
        case ActorKind::kAmmoBox:
            return kLoot;
        default:
            return kText;
    }
}

void TextShadowed(DrawList& draw, const Vec2& pos, const std::string& text, const Color& color,
                  float scale = 1.0f, bool centered = false) {
    draw.AddText(Vec2{pos.x + 1.0f, pos.y + 1.0f}, text, kShadow, scale, centered);
    draw.AddText(pos, text, color, scale, centered);
}

std::string FormatDistance(float meters) {
    char buf[24];
    std::snprintf(buf, sizeof(buf), "%.0fm", meters);
    return buf;
}

}  // namespace

void EspRenderer::Render(const FrameContext& ctx, DrawList& draw) {
    lastTargetCount_ = 0;
    if (!ctx.settings.espEnabled) return;

    // 自瞄 FOV 圈
    if (ctx.settings.aimEnabled) {
        const Vec2 center{ctx.width * 0.5f, ctx.height * 0.5f};
        draw.AddCircle(center, ctx.settings.aimFov, Color{1.0f, 1.0f, 1.0f, 0.25f}, 1.0f);
    }

    for (const Entity& e : ctx.snap.entities) {
        if (e.isLocal) continue;
        if (e.distance > ctx.settings.espMaxDistance) continue;

        switch (e.kind) {
            case ActorKind::kEnemyPlayer:
            case ActorKind::kAi:
                ++lastTargetCount_;
                DrawPlayer(ctx, draw, e);
                break;
            case ActorKind::kVehicle:
                if (ctx.settings.espVehicle) DrawPlayer(ctx, draw, e);
                break;
            case ActorKind::kLoot:
            case ActorKind::kAmmoBox:
                if (ctx.settings.espLoot) DrawPlayer(ctx, draw, e);
                break;
            default:
                break;
        }

        if (ctx.settings.espOffscreenIndicator &&
            (e.kind == ActorKind::kEnemyPlayer || e.kind == ActorKind::kAi)) {
            DrawOffscreenIndicator(ctx, draw, e);
        }
    }

    if (ctx.settings.espRadar) DrawRadar(ctx, draw);

    if (ctx.settings.drawFps) {
        char buf[64];
        std::snprintf(buf, sizeof(buf), "%.0f FPS | %.2f ms | %d actors",
                      ctx.fps, ctx.snap.readMs, ctx.snap.actorAccepted);
        TextShadowed(draw, Vec2{12.0f, 12.0f}, buf, Color{0.7f, 1.0f, 0.7f, 0.9f});
    }
}

void EspRenderer::DrawPlayer(const FrameContext& ctx, DrawList& draw, const Entity& e) {
    const Color color = KindColor(e);

    Box2D box{};
    if (!ProjectBox(e.position, e.extent, ctx.snap.camera, ctx.width, ctx.height, box)) return;
    if (box.Width() < 2.0f || box.Height() < 2.0f) return;

    // 方框
    if (ctx.settings.espBox) {
        draw.AddRect(Vec2{box.left - 1.0f, box.top - 1.0f}, Vec2{box.right + 1.0f, box.bottom + 1.0f},
                     kShadow, 3.0f);
        draw.AddRect(Vec2{box.left, box.top}, Vec2{box.right, box.bottom}, color, 1.2f);

        // 四角强调（视觉上更像"锁定框"）
        const float corner = std::min(box.Width(), box.Height()) * 0.22f;
        draw.AddLine(Vec2{box.left, box.top}, Vec2{box.left + corner, box.top}, color, 2.0f);
        draw.AddLine(Vec2{box.left, box.top}, Vec2{box.left, box.top + corner}, color, 2.0f);
        draw.AddLine(Vec2{box.right, box.top}, Vec2{box.right - corner, box.top}, color, 2.0f);
        draw.AddLine(Vec2{box.right, box.top}, Vec2{box.right, box.top + corner}, color, 2.0f);
    }

    // 血条（左侧竖条）
    if (ctx.settings.espHealth && e.maxHealth > 0.0f) {
        const float ratio = std::clamp(e.health / e.maxHealth, 0.0f, 1.0f);
        const float barW = std::max(2.0f, box.Width() * 0.045f);
        const float x = box.left - barW - 3.0f;
        draw.AddFillRect(Vec2{x, box.top}, Vec2{x + barW, box.bottom}, Color{0, 0, 0, 0.55f});
        const float h = box.Height() * ratio;
        const Color hp = ratio > 0.6f ? Color{0.3f, 1.0f, 0.35f, 1.0f}
                        : ratio > 0.3f ? Color{1.0f, 0.85f, 0.2f, 1.0f}
                                       : Color{1.0f, 0.25f, 0.2f, 1.0f};
        draw.AddFillRect(Vec2{x, box.bottom - h}, Vec2{x + barW, box.bottom}, hp);
    }

    // 骨骼
    if (ctx.settings.espSkeleton && e.hasBones) DrawSkeleton(ctx, draw, e, color);

    // 文本
    const float scale = std::clamp(box.Height() / 90.0f, 0.75f, 1.2f);
    float textY = box.top - 16.0f * scale;

    if (ctx.settings.espName && !e.name.empty()) {
        TextShadowed(draw, Vec2{box.CenterX(), textY}, e.name, color, scale, true);
        textY -= 14.0f * scale;
    }
    if (ctx.settings.espDistance) {
        TextShadowed(draw, Vec2{box.CenterX(), box.bottom + 2.0f}, FormatDistance(e.distance),
                     Color{0.85f, 0.85f, 0.85f, 1.0f}, scale, true);
    }
    if (ctx.settings.espWeapon && !e.weapon.empty()) {
        TextShadowed(draw, Vec2{box.CenterX(), textY}, e.weapon, Color{0.75f, 0.8f, 1.0f, 0.9f},
                     scale * 0.9f, true);
    }
}

void EspRenderer::DrawSkeleton(const FrameContext& ctx, DrawList& draw, const Entity& e,
                               const Color& color) {
    const Camera& cam = ctx.snap.camera;
    const int w = ctx.width, h = ctx.height;

    auto project = [&](const Vec3& p, Vec2& out) {
        const ScreenPoint sp = WorldToScreen(p, cam, w, h);
        if (sp.depth <= 0.01f) return false;
        out = sp.pos;
        return true;
    };

    auto link = [&](const Vec3& a, const Vec3& b, float thickness) {
        Vec2 pa{}, pb{};
        if (project(a, pa) && project(b, pb)) draw.AddLine(pa, pb, color, thickness);
    };

    const BoneSet& b = e.bones;
    const float t = 1.4f;

    link(b.head, b.neck, t);
    link(b.neck, b.chest, t);
    link(b.chest, b.pelvis, t);
    link(b.neck, b.leftShoulder, t);
    link(b.neck, b.rightShoulder, t);
    link(b.leftShoulder, b.leftElbow, t);
    link(b.leftElbow, b.leftHand, t);
    link(b.rightShoulder, b.rightElbow, t);
    link(b.rightElbow, b.rightHand, t);
    link(b.pelvis, b.leftKnee, t);
    link(b.pelvis, b.rightKnee, t);
    link(b.leftKnee, b.leftFoot, t);
    link(b.rightKnee, b.rightFoot, t);

    // 头部圆点
    Vec2 head{};
    if (project(b.head, head)) {
        draw.AddFillCircle(head, 2.5f, color);
    }
}

void EspRenderer::DrawRadar(const FrameContext& ctx, DrawList& draw) {
    const float radius = 90.0f;
    const Vec2 center{static_cast<float>(ctx.width) - radius - 24.0f,
                      static_cast<float>(ctx.height) - radius - 24.0f};

    draw.AddFillCircle(center, radius, Color{0.05f, 0.05f, 0.07f, 0.65f});
    draw.AddCircle(center, radius, Color{0.5f, 0.5f, 0.55f, 0.8f}, 1.0f);
    draw.AddCircle(center, radius * 0.5f, Color{0.35f, 0.35f, 0.4f, 0.5f}, 1.0f);
    draw.AddLine(Vec2{center.x - radius, center.y}, Vec2{center.x + radius, center.y},
                 Color{0.3f, 0.3f, 0.35f, 0.5f});
    draw.AddLine(Vec2{center.x, center.y - radius}, Vec2{center.x, center.y + radius},
                 Color{0.3f, 0.3f, 0.35f, 0.5f});

    // 玩家朝向
    const float yaw = ctx.snap.camera.rotation.yaw * kDeg2Rad;
    const Vec2 forward{std::cos(yaw), -std::sin(yaw)};
    draw.AddLine(center, Vec2{center.x + forward.x * 12.0f, center.y + forward.y * 12.0f},
                 Color{0.4f, 1.0f, 0.4f, 1.0f}, 2.0f);

    const float scale = radius / std::max(1.0f, ctx.settings.radarRange);
    for (const Entity& e : ctx.snap.entities) {
        if (e.kind != ActorKind::kEnemyPlayer && e.kind != ActorKind::kAi) continue;
        if (e.distance > ctx.settings.radarRange) continue;

        const Vec3 rel = e.position - ctx.snap.localPosition;
        // 世界 -> 以玩家朝向为前的平面坐标（UE4: X 前 Y 右）
        const float cy = std::cos(-yaw), sy = std::sin(-yaw);
        const float localX = rel.x * cy - rel.y * sy;
        const float localY = rel.x * sy + rel.y * cy;

        const Vec2 p{center.x + localY * 0.01f * scale, center.y - localX * 0.01f * scale};
        const bool inCircle = (p.x - center.x) * (p.x - center.x) + (p.y - center.y) * (p.y - center.y) <=
                              radius * radius;
        if (!inCircle) continue;

        draw.AddFillCircle(p, e.kind == ActorKind::kAi ? 2.0f : 3.0f, KindColor(e));
    }
}

void EspRenderer::DrawOffscreenIndicator(const FrameContext& ctx, DrawList& draw, const Entity& e) {
    const ScreenPoint sp = WorldToScreen(e.position, ctx.snap.camera, ctx.width, ctx.height);
    const float margin = 40.0f;
    const float w = static_cast<float>(ctx.width), h = static_cast<float>(ctx.height);

    const bool outside = !sp.onScreen || sp.depth <= 0.0f;
    if (!outside) return;

    // 用相机的相对角度决定指示器方向（背后目标做镜像处理）
    const Vec3 delta = e.position - ctx.snap.camera.location;
    const Rotator rot = VectorToRotator(delta);
    const float relYaw = NormalizeAngle(rot.yaw - ctx.snap.camera.rotation.yaw);
    const float relPitch = std::clamp(NormalizeAngle(rot.pitch - ctx.snap.camera.rotation.pitch), -80.0f, 80.0f);

    const float cx = w * 0.5f, cy = h * 0.5f;
    const float angle = relYaw * kDeg2Rad;
    const float rx = (w * 0.5f - margin), ry = (h * 0.5f - margin);
    const Vec2 pos{cx + std::sin(angle) * rx, cy - std::sin(relPitch * kDeg2Rad) * ry};

    const Vec2 clamped{std::clamp(pos.x, margin, w - margin), std::clamp(pos.y, margin, h - margin)};
    const Color c = KindColor(e);
    draw.AddFillCircle(clamped, 3.0f, c);
    TextShadowed(draw, Vec2{clamped.x, clamped.y + 6.0f}, FormatDistance(e.distance),
                 Color{0.9f, 0.9f, 0.9f, 0.8f}, 0.8f, true);
}

Vec2 ClampToScreen(const Vec2& p, int width, int height) {
    return Vec2{std::clamp(p.x, 0.0f, static_cast<float>(width)),
                std::clamp(p.y, 0.0f, static_cast<float>(height))};
}

}  // namespace dh
