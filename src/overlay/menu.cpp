// SPDX-License-Identifier: MIT
// delta-hawk / src/overlay/menu.cpp
// ImGui 菜单：全部配置项绑定 Settings，热键驱动显示/隐藏。
#include "dh/overlay.h"

#ifdef _WIN32
#include <windows.h>

#include "imgui.h"
#include "dh/config.h"

namespace dh {

bool DrawMenu(void* settingsVoid, const char* statusLine) {
    auto* s = static_cast<Settings*>(settingsVoid);
    if (!s || !s->menuVisible) return false;

    bool requestSave = false;

    ImGui::SetNextWindowSize(ImVec2(430, 620), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowBgAlpha(0.92f);
    if (ImGui::Begin(u8"DELTA HAWK  |  by SLB", &s->menuVisible,
                     ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings)) {
        if (statusLine) {
            ImGui::TextColored(ImVec4(0.4f, 1.0f, 0.5f, 1.0f), "%s", statusLine);
            ImGui::Separator();
        }

        if (ImGui::BeginTabBar("##tabs")) {
            if (ImGui::BeginTabItem(u8"视觉")) {
                ImGui::Checkbox(u8"总开关", &s->espEnabled);
                ImGui::SameLine();
                ImGui::Checkbox(u8"方框", &s->espBox);
                ImGui::SameLine();
                ImGui::Checkbox(u8"骨骼", &s->espSkeleton);
                ImGui::Checkbox(u8"血量", &s->espHealth);
                ImGui::SameLine();
                ImGui::Checkbox(u8"名字", &s->espName);
                ImGui::Checkbox(u8"距离", &s->espDistance);
                ImGui::SameLine();
                ImGui::Checkbox(u8"武器", &s->espWeapon);
                ImGui::Checkbox(u8"载具", &s->espVehicle);
                ImGui::SameLine();
                ImGui::Checkbox(u8"物资/容器", &s->espLoot);
                ImGui::Checkbox(u8"屏幕外指示", &s->espOffscreenIndicator);
                ImGui::Separator();
                ImGui::SliderFloat(u8"最远距离 (m)", &s->espMaxDistance, 50.0f, 2000.0f, "%.0f");
                ImGui::SliderFloat(u8"雷达半径 (m)", &s->radarRange, 50.0f, 1000.0f, "%.0f");
                ImGui::EndTabItem();
            }

            if (ImGui::BeginTabItem(u8"瞄准")) {
                ImGui::Checkbox(u8"启用瞄准辅助", &s->aimEnabled);
                ImGui::Checkbox(u8"仅可见目标", &s->aimVisibleOnly);
                ImGui::Checkbox(u8"人类化抖动", &s->aimHumanize);
                ImGui::Separator();
                ImGui::SliderFloat(u8"FOV 半径 (px)", &s->aimFov, 20.0f, 600.0f, "%.0f");
                ImGui::SliderFloat(u8"平滑系数", &s->aimSmoothing, 1.0f, 20.0f, "%.1f");
                ImGui::SliderFloat(u8"单帧最大角度", &s->aimMaxStep, 0.5f, 20.0f, "%.1f");
                ImGui::SliderFloat(u8"抖动幅度", &s->aimJitter, 0.0f, 1.0f, "%.2f");

                static const char* bones[] = {u8"头部", u8"胸部", u8"骨盆"};
                ImGui::Combo(u8"瞄准部位", &s->aimBone, bones, IM_ARRAYSIZE(bones));

                static const char* keys[] = {u8"鼠标右键", u8"鼠标侧键 4", u8"Left Alt", u8"Shift"};
                static int keyValues[] = {0x02, 0x05, 0x12, 0x10};
                int keyIndex = 0;
                for (int i = 0; i < 4; ++i)
                    if (keyValues[i] == s->aimKey) keyIndex = i;
                if (ImGui::Combo(u8"触发键", &keyIndex, keys, IM_ARRAYSIZE(keys)))
                    s->aimKey = keyValues[keyIndex];
                ImGui::EndTabItem();
            }

            if (ImGui::BeginTabItem(u8"界面")) {
                ImGui::Checkbox(u8"直播隐藏 (streamproof)", &s->streamproof);
                ImGui::Checkbox(u8"显示 FPS", &s->drawFps);
                ImGui::Separator();
                ImGui::Text(u8"菜单热键: Insert");
                ImGui::Text(u8"穿透点击: 菜单隐藏时自动开启");
                ImGui::EndTabItem();
            }

            if (ImGui::BeginTabItem(u8"关于")) {
                ImGui::TextUnformatted(u8"delta-hawk  |  external reader + overlay");
                ImGui::TextUnformatted(u8"纯只读, 不注入, 不修改游戏内存");
                ImGui::Separator();
                ImGui::TextUnformatted(u8"偏移更新: python tools/offsets_scan.py");
                ImGui::TextUnformatted(u8"文档: docs/03-偏移获取手册.md");
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }

        ImGui::Separator();
        if (ImGui::Button(u8"保存配置", ImVec2(120, 0))) requestSave = true;
        ImGui::SameLine();
        ImGui::TextDisabled("%s", u8"F1 隐藏菜单");
    }
    ImGui::End();

    return requestSave;
}

}  // namespace dh

#else

namespace dh {
bool DrawMenu(void*, const char*) { return false; }
}  // namespace dh

#endif
