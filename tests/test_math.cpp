// SPDX-License-Identifier: MIT
// delta-hawk / tests/test_math.cpp
// 投影数学的已知答案测试：可在 macOS / Linux 直接编译运行，不依赖 Windows。
#include <cstdio>
#include <cmath>
#include "dh/math.h"

using namespace dh;

static int g_failed = 0;
static int g_passed = 0;

static bool Near(float a, float b, float eps = 0.5f) { return std::fabs(a - b) <= eps; }

static void Check(const char* name, bool ok) {
    if (ok) { ++g_passed; std::printf("  [PASS] %s\n", name); }
    else { ++g_failed; std::printf("  [FAIL] %s\n", name); }
}

int main() {
    std::printf("== delta-hawk math tests ==\n");

    // 1) 相机在原点朝向 +X，FOV 90，屏幕 1920x1080
    Camera cam{};
    cam.location = Vec3{0, 0, 0};
    cam.rotation = Rotator{0, 0, 0};
    cam.fov = 90.0f;

    // 正前方 100 单位 -> 屏幕正中
    ScreenPoint p = WorldToScreen(Vec3{100, 0, 0}, cam, 1920, 1080);
    Check("forward -> center x", Near(p.pos.x, 960.0f));
    Check("forward -> center y", Near(p.pos.y, 540.0f));
    Check("forward depth == 100", Near(p.depth, 100.0f, 0.01f));

    // 右侧 100 单位、深度 100 -> tan(45)=1 -> 右边缘
    p = WorldToScreen(Vec3{100, 100, 0}, cam, 1920, 1080);
    Check("right edge x == 1920", Near(p.pos.x, 1920.0f));
    Check("right edge y == 540", Near(p.pos.y, 540.0f));

    // 垂直半角: tan(vfov/2) = tan(45)/aspect = 0.5625 -> vfov/2 = 29.36°
    // 深度 100、上偏 100 -> 仰角 45° 已超出垂直视锥 -> 屏幕外（y 为负）
    p = WorldToScreen(Vec3{100, 0, 100}, cam, 1920, 1080);
    Check("up 100 (45deg) off-screen top", Near(p.pos.y, -420.0f) && !p.onScreen);

    // 深度 100、上偏 30 -> ndcY = 30/(100*0.5625) = 0.5333 -> y = 252
    p = WorldToScreen(Vec3{100, 0, 30}, cam, 1920, 1080);
    Check("up 30 -> y==252 on-screen", Near(p.pos.y, 252.0f) && p.onScreen);

    // 背后 -> depth <= 0
    p = WorldToScreen(Vec3{-100, 0, 0}, cam, 1920, 1080);
    Check("behind camera", p.depth <= 0.0f && !p.onScreen);

    // 2) 偏航 90 度：世界 +Y 方向应落在屏幕中心
    cam.rotation = Rotator{0, 90, 0};
    p = WorldToScreen(Vec3{0, 100, 0}, cam, 1920, 1080);
    Check("yaw90 -> center x", Near(p.pos.x, 960.0f));
    Check("yaw90 -> center y", Near(p.pos.y, 540.0f));

    // 3) 俯仰 -30 度看向下方，目标在正下方 100 单位
    cam.rotation = Rotator{-30, 0, 0};
    const Vec3 down{100 * std::cos(30 * kDeg2Rad), 0, -100 * std::sin(30 * kDeg2Rad)};
    p = WorldToScreen(down * 1.0f + Vec3{0, 0, -0.0f}, cam, 1920, 1080);
    // 目标就在视线方向上 -> 屏幕中心
    Check("pitch -30 aim center", Near(p.pos.x, 960.0f) && Near(p.pos.y, 540.0f));

    // 4) VectorToRotator 往返
    const Vec3 dir = Vec3{0, 100, 0};
    Rotator r = VectorToRotator(dir);
    Check("VectorToRotator yaw 90", Near(r.yaw, 90.0f, 0.01f));
    Check("VectorToRotator pitch 0", Near(r.pitch, 0.0f, 0.01f));

    const Vec3 upDir = Vec3{100, 0, 100};
    r = VectorToRotator(upDir);
    Check("VectorToRotator pitch 45", Near(r.pitch, 45.0f, 0.01f));

    // 5) ProjectBox：盒子在正前方，出框且宽高为正
    Box2D box{};
    const bool ok = ProjectBox(Vec3{200, 0, 0}, Vec3{30, 30, 80}, cam, 1920, 1080, box);
    Check("ProjectBox returns true", ok);
    Check("ProjectBox width>0", box.Width() > 0.0f);
    Check("ProjectBox height>0", box.Height() > 0.0f);
    Check("ProjectBox centered", std::fabs(box.CenterX() - 960.0f) < 40.0f);

    // 6) 骨骼矩阵平移解析（行主序，位置在 m[3][0..2]）
    Matrix4x4 m{};
    m.m[0][0] = m.m[1][1] = m.m[2][2] = 1.0f;
    m.m[3][0] = 10.0f; m.m[3][1] = 20.0f; m.m[3][2] = 30.0f;
    Check("Matrix translation", Near(m.Translation().x, 10.0f) && Near(m.Translation().z, 30.0f));
    Check("Matrix identity scale", m.IsIdentityScale());

    // 7) 角度归一化
    Check("NormalizeAngle 190 -> -170", Near(NormalizeAngle(190.0f), -170.0f));
    Check("NormalizeAngle -190 -> 170", Near(NormalizeAngle(-190.0f), 170.0f));

    // 8) 平滑步进上限
    Check("SmoothStepMax clamp", Near(SmoothStepMax(30.0f, 10.0f, 1.0f), 1.0f));
    Check("SmoothStepMax partial", Near(SmoothStepMax(30.0f, 10.0f, 10.0f), 3.0f));

    std::printf("== result: %d passed, %d failed ==\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
