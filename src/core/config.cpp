// SPDX-License-Identifier: MIT
// delta-hawk / src/core/config.cpp
#include "dh/config.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>

namespace dh {
namespace {

std::string Trim(const std::string& s) {
    const char* ws = " \t\r\n";
    const size_t b = s.find_first_not_of(ws);
    if (b == std::string::npos) return "";
    const size_t e = s.find_last_not_of(ws);
    return s.substr(b, e - b + 1);
}

std::string ToLower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool ParseUInt64(const std::string& raw, uint64_t& out) {
    std::string s = Trim(raw);
    if (s.empty()) return false;
    int base = 10;
    if (s.size() > 2 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
        base = 16;
        s = s.substr(2);
    } else if (s.find_first_of("abcdefABCDEF") != std::string::npos) {
        base = 16;
    }
    char* end = nullptr;
    const unsigned long long v = std::strtoull(s.c_str(), &end, base);
    if (end == s.c_str()) return false;
    out = static_cast<uint64_t>(v);
    return true;
}

}  // namespace

bool IniFile::Load(const std::string& path) {
    std::ifstream in(path);
    if (!in.is_open()) return false;

    data_.clear();
    std::string line;
    std::string section = "default";

    while (std::getline(in, line)) {
        line = Trim(line);
        if (line.empty() || line[0] == ';' || line[0] == '#') continue;

        if (line.front() == '[' && line.back() == ']') {
            section = ToLower(Trim(line.substr(1, line.size() - 2)));
            continue;
        }
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;

        const std::string key = ToLower(Trim(line.substr(0, eq)));
        std::string value = Trim(line.substr(eq + 1));
        // 支持行尾注释
        const size_t semi = value.find(" ;");
        if (semi != std::string::npos) value = Trim(value.substr(0, semi));
        data_[section][key] = value;
    }
    return true;
}

bool IniFile::Save(const std::string& path) const {
    std::ofstream out(path, std::ios::trunc);
    if (!out.is_open()) return false;
    for (const auto& [section, kv] : data_) {
        out << "[" << section << "]\n";
        for (const auto& [k, v] : kv) out << k << "=" << v << "\n";
        out << "\n";
    }
    return true;
}

std::string IniFile::GetString(const std::string& section, const std::string& key,
                               const std::string& def) const {
    const auto s = data_.find(ToLower(section));
    if (s == data_.end()) return def;
    const auto k = s->second.find(ToLower(key));
    if (k == s->second.end()) return def;
    return k->second;
}

int IniFile::GetInt(const std::string& section, const std::string& key, int def) const {
    const std::string v = GetString(section, key, "");
    if (v.empty()) return def;
    char* end = nullptr;
    const long r = std::strtol(v.c_str(), &end, 10);
    return end == v.c_str() ? def : static_cast<int>(r);
}

float IniFile::GetFloat(const std::string& section, const std::string& key, float def) const {
    const std::string v = GetString(section, key, "");
    if (v.empty()) return def;
    char* end = nullptr;
    const float r = std::strtof(v.c_str(), &end);
    return end == v.c_str() ? def : r;
}

bool IniFile::GetBool(const std::string& section, const std::string& key, bool def) const {
    const std::string v = ToLower(GetString(section, key, ""));
    if (v.empty()) return def;
    if (v == "1" || v == "true" || v == "yes" || v == "on") return true;
    if (v == "0" || v == "false" || v == "no" || v == "off") return false;
    return def;
}

uint64_t IniFile::GetHex(const std::string& section, const std::string& key, uint64_t def) const {
    uint64_t out = 0;
    if (ParseUInt64(GetString(section, key, ""), out)) return out;
    return def;
}

void IniFile::Set(const std::string& section, const std::string& key, const std::string& value) {
    data_[ToLower(section)][ToLower(key)] = value;
}

bool IniFile::Has(const std::string& section, const std::string& key) const {
    const auto s = data_.find(ToLower(section));
    if (s == data_.end()) return false;
    return s->second.count(ToLower(key)) > 0;
}

// ---------------------------------------------------------------- Offsets

Offsets Offsets::FromIni(const IniFile& ini) {
    Offsets o{};
    o.gWorld = ini.GetHex("globals", "gworld", 0);
    o.gNames = ini.GetHex("globals", "gnames", 0);
    o.gObjects = ini.GetHex("globals", "gobjects", 0);

    o.objectIndex = ini.GetHex("ue", "object_index", o.objectIndex);
    o.objectClass = ini.GetHex("ue", "object_class", o.objectClass);
    o.objectName = ini.GetHex("ue", "object_name", o.objectName);
    o.objectOuter = ini.GetHex("ue", "object_outer", o.objectOuter);

    o.worldPersistentLevel = ini.GetHex("ue", "world_persistent_level", o.worldPersistentLevel);
    o.levelActors = ini.GetHex("ue", "level_actors", o.levelActors);
    o.levelActorCount = ini.GetHex("ue", "level_actor_count", o.levelActorCount);

    o.actorRootComponent = ini.GetHex("ue", "actor_root_component", o.actorRootComponent);
    o.actorOwner = ini.GetHex("ue", "actor_owner", o.actorOwner);
    o.actorHealth = ini.GetHex("ue", "actor_health", o.actorHealth);
    o.actorTeam = ini.GetHex("ue", "actor_team", o.actorTeam);

    o.pawnPlayerState = ini.GetHex("ue", "pawn_player_state", o.pawnPlayerState);
    o.characterMesh = ini.GetHex("ue", "character_mesh", o.characterMesh);

    o.componentToWorld = ini.GetHex("ue", "component_to_world", o.componentToWorld);
    o.skeletalBoneArray = ini.GetHex("ue", "skeletal_bone_array", o.skeletalBoneArray);
    o.skeletalBoneCount = ini.GetHex("ue", "skeletal_bone_count", o.skeletalBoneCount);

    o.playerStateName = ini.GetHex("ue", "playerstate_name", o.playerStateName);
    o.playerStateTeam = ini.GetHex("ue", "playerstate_team", o.playerStateTeam);

    o.controllerPawn = ini.GetHex("ue", "controller_pawn", o.controllerPawn);
    o.controllerCamera = ini.GetHex("ue", "controller_camera", o.controllerCamera);

    o.cameraCachePOV = ini.GetHex("ue", "camera_cache_pov", o.cameraCachePOV);
    o.cameraViewTarget = ini.GetHex("ue", "camera_view_target", o.cameraViewTarget);

    o.worldGameInstance = ini.GetHex("ue", "world_game_instance", o.worldGameInstance);
    o.gameInstanceLocalPlayers =
        ini.GetHex("ue", "game_instance_local_players", o.gameInstanceLocalPlayers);
    o.localPlayerController = ini.GetHex("ue", "local_player_controller", o.localPlayerController);

    o.boneHead = ini.GetInt("bones", "head", o.boneHead);
    o.boneNeck = ini.GetInt("bones", "neck", o.boneNeck);
    o.boneChest = ini.GetInt("bones", "chest", o.boneChest);
    o.bonePelvis = ini.GetInt("bones", "pelvis", o.bonePelvis);
    o.boneLeftShoulder = ini.GetInt("bones", "left_shoulder", o.boneLeftShoulder);
    o.boneRightShoulder = ini.GetInt("bones", "right_shoulder", o.boneRightShoulder);
    o.boneLeftElbow = ini.GetInt("bones", "left_elbow", o.boneLeftElbow);
    o.boneRightElbow = ini.GetInt("bones", "right_elbow", o.boneRightElbow);
    o.boneLeftHand = ini.GetInt("bones", "left_hand", o.boneLeftHand);
    o.boneRightHand = ini.GetInt("bones", "right_hand", o.boneRightHand);
    o.boneLeftKnee = ini.GetInt("bones", "left_knee", o.boneLeftKnee);
    o.boneRightKnee = ini.GetInt("bones", "right_knee", o.boneRightKnee);
    o.boneLeftFoot = ini.GetInt("bones", "left_foot", o.boneLeftFoot);
    o.boneRightFoot = ini.GetInt("bones", "right_foot", o.boneRightFoot);
    return o;
}

void Offsets::Dump() const {
    std::printf("[offsets] gWorld=0x%llX gNames=0x%llX gObjects=0x%llX\n",
                (unsigned long long)gWorld, (unsigned long long)gNames,
                (unsigned long long)gObjects);
    std::printf("[offsets] world->level=0x%llX level->actors=0x%llX actor->root=0x%llX "
                "pawn->ps=0x%llX mesh=0x%llX bones=0x%llX\n",
                (unsigned long long)worldPersistentLevel, (unsigned long long)levelActors,
                (unsigned long long)actorRootComponent, (unsigned long long)pawnPlayerState,
                (unsigned long long)characterMesh, (unsigned long long)skeletalBoneArray);
    std::printf("[offsets] camera->pov=0x%llX pov fov=0x%llX\n",
                (unsigned long long)cameraCachePOV, (unsigned long long)(cameraCachePOV + 0x1C));
}

// ---------------------------------------------------------------- Settings

bool Settings::Load(const std::string& path) {
    IniFile ini;
    if (!ini.Load(path)) return false;

    espEnabled = ini.GetBool("esp", "enabled", espEnabled);
    espBox = ini.GetBool("esp", "box", espBox);
    espSkeleton = ini.GetBool("esp", "skeleton", espSkeleton);
    espHealth = ini.GetBool("esp", "health", espHealth);
    espName = ini.GetBool("esp", "name", espName);
    espDistance = ini.GetBool("esp", "distance", espDistance);
    espWeapon = ini.GetBool("esp", "weapon", espWeapon);
    espVehicle = ini.GetBool("esp", "vehicle", espVehicle);
    espLoot = ini.GetBool("esp", "loot", espLoot);
    espRadar = ini.GetBool("esp", "radar", espRadar);
    espOffscreenIndicator = ini.GetBool("esp", "offscreen_indicator", espOffscreenIndicator);
    espMaxDistance = ini.GetFloat("esp", "max_distance", espMaxDistance);
    radarRange = ini.GetFloat("esp", "radar_range", radarRange);

    aimEnabled = ini.GetBool("aimbot", "enabled", aimEnabled);
    aimVisibleOnly = ini.GetBool("aimbot", "visible_only", aimVisibleOnly);
    aimFov = ini.GetFloat("aimbot", "fov", aimFov);
    aimSmoothing = ini.GetFloat("aimbot", "smoothing", aimSmoothing);
    aimMaxStep = ini.GetFloat("aimbot", "max_step", aimMaxStep);
    aimBone = ini.GetInt("aimbot", "bone", aimBone);
    aimHumanize = ini.GetBool("aimbot", "humanize", aimHumanize);
    aimJitter = ini.GetFloat("aimbot", "jitter", aimJitter);
    aimKey = ini.GetInt("aimbot", "key", aimKey);

    menuVisible = ini.GetBool("ui", "menu_visible", menuVisible);
    menuKey = ini.GetInt("ui", "menu_key", menuKey);
    streamproof = ini.GetBool("ui", "streamproof", streamproof);
    drawFps = ini.GetBool("ui", "draw_fps", drawFps);

    readerKind = ini.GetString("core", "reader", readerKind);
    return true;
}

bool Settings::Save(const std::string& path) const {
    IniFile ini;
    ini.Set("esp", "enabled", espEnabled ? "1" : "0");
    ini.Set("esp", "box", espBox ? "1" : "0");
    ini.Set("esp", "skeleton", espSkeleton ? "1" : "0");
    ini.Set("esp", "health", espHealth ? "1" : "0");
    ini.Set("esp", "name", espName ? "1" : "0");
    ini.Set("esp", "distance", espDistance ? "1" : "0");
    ini.Set("esp", "weapon", espWeapon ? "1" : "0");
    ini.Set("esp", "vehicle", espVehicle ? "1" : "0");
    ini.Set("esp", "loot", espLoot ? "1" : "0");
    ini.Set("esp", "radar", espRadar ? "1" : "0");
    ini.Set("esp", "offscreen_indicator", espOffscreenIndicator ? "1" : "0");
    ini.Set("esp", "max_distance", std::to_string(espMaxDistance));
    ini.Set("esp", "radar_range", std::to_string(radarRange));

    ini.Set("aimbot", "enabled", aimEnabled ? "1" : "0");
    ini.Set("aimbot", "visible_only", aimVisibleOnly ? "1" : "0");
    ini.Set("aimbot", "fov", std::to_string(aimFov));
    ini.Set("aimbot", "smoothing", std::to_string(aimSmoothing));
    ini.Set("aimbot", "max_step", std::to_string(aimMaxStep));
    ini.Set("aimbot", "bone", std::to_string(aimBone));
    ini.Set("aimbot", "humanize", aimHumanize ? "1" : "0");
    ini.Set("aimbot", "jitter", std::to_string(aimJitter));
    ini.Set("aimbot", "key", std::to_string(aimKey));

    ini.Set("ui", "menu_visible", menuVisible ? "1" : "0");
    ini.Set("ui", "menu_key", std::to_string(menuKey));
    ini.Set("ui", "streamproof", streamproof ? "1" : "0");
    ini.Set("ui", "draw_fps", drawFps ? "1" : "0");

    ini.Set("core", "reader", readerKind);
    return ini.Save(path);
}

}  // namespace dh
