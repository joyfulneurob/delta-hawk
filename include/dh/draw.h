// SPDX-License-Identifier: MIT
// delta-hawk / include/dh/draw.h
// 与渲染后端解耦的绘制指令缓冲：feature 层只产出指令，overlay 层负责翻译成 ImGui。
#pragma once

#include <string>
#include <vector>

#include "dh/math.h"

namespace dh {

struct Color {
    float r = 1.0f;
    float g = 1.0f;
    float b = 1.0f;
    float a = 1.0f;

    static Color FromHex(unsigned int hex, float alpha = 1.0f) {
        return Color{((hex >> 16) & 0xFF) / 255.0f, ((hex >> 8) & 0xFF) / 255.0f,
                     (hex & 0xFF) / 255.0f, alpha};
    }
};

struct DrawCmd {
    enum class Type { kLine, kRect, kFillRect, kText, kCircle, kFillCircle, kTriangle } type;
    Vec2 a{};
    Vec2 b{};
    Vec2 c{};
    Color color{};
    float thickness = 1.0f;
    float radius = 0.0f;
    std::string text;
    float fontScale = 1.0f;
    bool centered = false;
};

class DrawList {
public:
    void Clear() { cmds_.clear(); }
    const std::vector<DrawCmd>& Commands() const { return cmds_; }
    bool Empty() const { return cmds_.empty(); }

    void AddLine(const Vec2& a, const Vec2& b, const Color& c, float thickness = 1.0f) {
        DrawCmd d{};
        d.type = DrawCmd::Type::kLine;
        d.a = a;
        d.b = b;
        d.color = c;
        d.thickness = thickness;
        cmds_.push_back(std::move(d));
    }

    void AddRect(const Vec2& min, const Vec2& max, const Color& c, float thickness = 1.0f) {
        DrawCmd d{};
        d.type = DrawCmd::Type::kRect;
        d.a = min;
        d.b = max;
        d.color = c;
        d.thickness = thickness;
        cmds_.push_back(std::move(d));
    }

    void AddFillRect(const Vec2& min, const Vec2& max, const Color& c) {
        DrawCmd d{};
        d.type = DrawCmd::Type::kFillRect;
        d.a = min;
        d.b = max;
        d.color = c;
        cmds_.push_back(std::move(d));
    }

    void AddText(const Vec2& pos, const std::string& text, const Color& c, float scale = 1.0f,
                 bool centered = false) {
        DrawCmd d{};
        d.type = DrawCmd::Type::kText;
        d.a = pos;
        d.color = c;
        d.text = text;
        d.fontScale = scale;
        d.centered = centered;
        cmds_.push_back(std::move(d));
    }

    void AddCircle(const Vec2& center, float radius, const Color& c, float thickness = 1.0f) {
        DrawCmd d{};
        d.type = DrawCmd::Type::kCircle;
        d.a = center;
        d.radius = radius;
        d.color = c;
        d.thickness = thickness;
        cmds_.push_back(std::move(d));
    }

    void AddFillCircle(const Vec2& center, float radius, const Color& c) {
        DrawCmd d{};
        d.type = DrawCmd::Type::kFillCircle;
        d.a = center;
        d.radius = radius;
        d.color = c;
        cmds_.push_back(std::move(d));
    }

    void AddTriangle(const Vec2& a, const Vec2& b, const Vec2& c2, const Color& c) {
        DrawCmd d{};
        d.type = DrawCmd::Type::kTriangle;
        d.a = a;
        d.b = b;
        d.c = c2;
        d.color = c;
        cmds_.push_back(std::move(d));
    }

private:
    std::vector<DrawCmd> cmds_;
};

}  // namespace dh
