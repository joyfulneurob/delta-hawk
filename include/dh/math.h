// SPDX-License-Identifier: MIT
// delta-hawk / include/dh/math.h
// 平台无关数学层：UE4 坐标系（X 前 / Y 右 / Z 上，左手系）与投影。
#pragma once

#include <cmath>
#include <algorithm>

namespace dh {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kDeg2Rad = kPi / 180.0f;
constexpr float kRad2Deg = 180.0f / kPi;

struct Vec2 {
    float x = 0.0f;
    float y = 0.0f;
};

struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;

    Vec3() = default;
    Vec3(float x_, float y_, float z_) : x(x_), y(y_), z(z_) {}

    Vec3 operator+(const Vec3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vec3 operator-(const Vec3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    Vec3 operator*(float s) const { return {x * s, y * s, z * s}; }
    Vec3 operator/(float s) const { return {x / s, y / s, z / s}; }

    Vec3& operator+=(const Vec3& o) { x += o.x; y += o.y; z += o.z; return *this; }

    float Dot(const Vec3& o) const { return x * o.x + y * o.y + z * o.z; }
    float LengthSq() const { return x * x + y * y + z * z; }
    float Length() const { return std::sqrt(LengthSq()); }
    float Length2D() const { return std::sqrt(x * x + y * y); }
    bool IsZero() const { return x == 0.0f && y == 0.0f && z == 0.0f; }

    Vec3 Normalized() const {
        const float len = Length();
        return len > 1e-6f ? (*this) / len : Vec3{};
    }
};

inline Vec3 Cross(const Vec3& a, const Vec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

inline float Distance(const Vec3& a, const Vec3& b) { return (a - b).Length(); }

// UE4 FRotator：pitch 抬头为正，yaw 从 +X 转向 +Y，roll 绕前向轴。
struct Rotator {
    float pitch = 0.0f;
    float yaw = 0.0f;
    float roll = 0.0f;
};

// UE4 的 FMatrix 为行主序 4x4，位置在 m[3][0..2]（骨骼变换矩阵按此解析）。
struct Matrix4x4 {
    float m[4][4] = {};

    Vec3 Translation() const { return {m[3][0], m[3][1], m[3][2]}; }
    Vec3 Scale() const {
        return {std::sqrt(m[0][0] * m[0][0] + m[0][1] * m[0][1] + m[0][2] * m[0][2]),
                std::sqrt(m[1][0] * m[1][0] + m[1][1] * m[1][1] + m[1][2] * m[1][2]),
                std::sqrt(m[2][0] * m[2][0] + m[2][1] * m[2][1] + m[2][2] * m[2][2])};
    }
    bool IsIdentityScale() const {
        const Vec3 s = Scale();
        return std::fabs(s.x - 1.0f) < 0.01f && std::fabs(s.y - 1.0f) < 0.01f &&
               std::fabs(s.z - 1.0f) < 0.01f;
    }
};

struct Camera {
    Vec3 location{};
    Rotator rotation{};
    float fov = 90.0f;   // UE4 的 FOV 字段是水平 FOV
};

// Rotator -> 前向单位向量
inline Vec3 RotatorToVector(const Rotator& r) {
    const float cp = std::cos(r.pitch * kDeg2Rad);
    const float sp = std::sin(r.pitch * kDeg2Rad);
    const float cy = std::cos(r.yaw * kDeg2Rad);
    const float sy = std::sin(r.yaw * kDeg2Rad);
    return {cp * cy, cp * sy, sp};
}

// 向量 -> Rotator（自瞄求解用）
inline Rotator VectorToRotator(const Vec3& v) {
    Rotator r{};
    r.yaw = std::atan2(v.y, v.x) * kRad2Deg;
    r.pitch = std::atan2(v.z, v.Length2D()) * kRad2Deg;
    r.roll = 0.0f;
    return r;
}

// 角度归一化到 [-180, 180)
inline float NormalizeAngle(float deg) {
    while (deg >= 180.0f) deg -= 360.0f;
    while (deg < -180.0f) deg += 360.0f;
    return deg;
}

// 相机右向量（与 UE4 视角一致）
inline Vec3 CameraRight(const Rotator& r) {
    const float cy = std::cos(r.yaw * kDeg2Rad);
    const float sy = std::sin(r.yaw * kDeg2Rad);
    return {-sy, cy, 0.0f};
}

inline Vec3 CameraUp(const Rotator& r) {
    const Vec3 f = RotatorToVector(r);
    const Vec3 right = CameraRight(r);
    return Cross(f, right);   // 左手系下 forward x right = +Z
}

struct ScreenPoint {
    Vec2 pos{};
    float depth = 0.0f;       // 相机空间深度（前向分量），<=0 表示在背后
    bool onScreen = false;    // 在视锥内且在屏幕矩形内
};

// 世界坐标 -> 屏幕坐标（UE4 水平 FOV 约定）
inline ScreenPoint WorldToScreen(const Vec3& world, const Camera& cam, int width, int height) {
    ScreenPoint out{};
    if (width <= 0 || height <= 0) return out;

    const Vec3 forward = RotatorToVector(cam.rotation);
    const Vec3 right = CameraRight(cam.rotation);
    const Vec3 up = CameraUp(cam.rotation);

    const Vec3 d = world - cam.location;
    const float depth = d.Dot(forward);
    out.depth = depth;
    if (depth <= 0.01f) return out;

    const float tanHalf = std::tan(cam.fov * 0.5f * kDeg2Rad);
    if (tanHalf <= 1e-6f) return out;

    const float aspect = static_cast<float>(width) / static_cast<float>(height);
    const float ndcX = d.Dot(right) / (depth * tanHalf);
    const float ndcY = d.Dot(up) / (depth * tanHalf / aspect);

    out.pos.x = static_cast<float>(width) * 0.5f * (1.0f + ndcX);
    out.pos.y = static_cast<float>(height) * 0.5f * (1.0f - ndcY);
    out.onScreen = out.pos.x >= 0.0f && out.pos.x <= static_cast<float>(width) &&
                   out.pos.y >= 0.0f && out.pos.y <= static_cast<float>(height);
    return out;
}

// 3D 包围盒投影（用于方框 ESP）：取 8 角点投影后的外接矩形
struct Box2D {
    float left = 0.0f;
    float top = 0.0f;
    float right = 0.0f;
    float bottom = 0.0f;

    float Width() const { return right - left; }
    float Height() const { return bottom - top; }
    float CenterX() const { return (left + right) * 0.5f; }
};

inline bool ProjectBox(const Vec3& center, const Vec3& extent, const Camera& cam,
                       int width, int height, Box2D& out) {
    out.left = 1e9f;
    out.top = 1e9f;
    out.right = -1e9f;
    out.bottom = -1e9f;

    int visible = 0;
    for (int i = 0; i < 8; ++i) {
        const Vec3 corner{
            center.x + ((i & 1) ? extent.x : -extent.x),
            center.y + ((i & 2) ? extent.y : -extent.y),
            center.z + ((i & 4) ? extent.z : -extent.z),
        };
        const ScreenPoint p = WorldToScreen(corner, cam, width, height);
        if (p.depth <= 0.01f) continue;
        ++visible;
        out.left = std::min(out.left, p.pos.x);
        out.top = std::min(out.top, p.pos.y);
        out.right = std::max(out.right, p.pos.x);
        out.bottom = std::max(out.bottom, p.pos.y);
    }
    return visible > 0 && out.right > out.left && out.bottom > out.top;
}

// 人类化平滑：返回本帧允许的最大角度增量（度）
inline float SmoothStepMax(float deltaDeg, float smoothing, float maxStepDeg) {
    if (smoothing <= 1.0f) return std::min(deltaDeg, maxStepDeg);
    const float step = deltaDeg / smoothing;
    return std::min(step, maxStepDeg);
}

}  // namespace dh
