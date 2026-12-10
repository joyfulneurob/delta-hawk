// SPDX-License-Identifier: MIT
// delta-hawk / include/dh/engine.h
// UE4 世界模型：只读遍历 GWorld -> PersistentLevel -> Actors -> Pawn/Camera/Bones。
// 所有偏移来自 Offsets（offsets.ini），不硬编码任何版本相关数值。
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "dh/config.h"
#include "dh/math.h"
#include "dh/process.h"

namespace dh {

enum class ActorKind {
    kUnknown,
    kLocalPlayer,
    kEnemyPlayer,
    kTeammate,
    kVehicle,
    kLoot,
    kAmmoBox,
    kAi,
};

struct BoneSet {
    Vec3 head{};
    Vec3 neck{};
    Vec3 chest{};
    Vec3 pelvis{};
    Vec3 leftShoulder{};
    Vec3 rightShoulder{};
    Vec3 leftElbow{};
    Vec3 rightElbow{};
    Vec3 leftHand{};
    Vec3 rightHand{};
    Vec3 leftKnee{};
    Vec3 rightKnee{};
    Vec3 leftFoot{};
    Vec3 rightFoot{};
    bool valid = false;
};

struct Entity {
    uint64_t address = 0;
    uint64_t rootComponent = 0;
    uint64_t playerState = 0;
    ActorKind kind = ActorKind::kUnknown;
    Vec3 position{};
    Vec3 extent{40.0f, 40.0f, 90.0f};
    float distance = 0.0f;
    float health = 100.0f;
    float maxHealth = 100.0f;
    int team = -1;
    bool visible = true;      // 粗略可见性（被遮挡判断依赖游戏内字段）
    bool isLocal = false;
    std::string name;
    std::string weapon;
    BoneSet bones;
    bool hasBones = false;
};

struct WorldSnapshot {
    bool valid = false;
    Camera camera{};
    Vec3 localPosition{};
    int localTeam = -1;
    uint64_t localPawn = 0;
    uint64_t playerController = 0;
    std::vector<Entity> entities;
    int actorScanned = 0;
    int actorAccepted = 0;
    double readMs = 0.0;
};

class Engine {
public:
    Engine(Process& proc, const Offsets& off) : proc_(proc), off_(off) {}

    void SetOffsets(const Offsets& off) { off_ = off; }

    // 抓取一帧世界快照（主循环每帧调用一次）
    WorldSnapshot Tick();

    // 由 Actor 指针解析实体，失败返回 false
    bool ResolveActor(uint64_t actor, const Vec3& cameraLocation, const std::string& localName,
                      Entity& out);

    // 全局对象指针
    bool GetGWorld(uint64_t& out) const;
    bool GetPlayerController(uint64_t& out) const;
    bool GetCamera(Camera& out) const;
    bool GetLocalPawn(uint64_t& out) const;

    // 骨骼
    bool ReadBones(uint64_t skeletalMesh, BoneSet& out) const;

    // 名称解析（FName -> std::string），需要 gNames 有效
    std::string GetObjectName(uint64_t uobject) const;

    const Offsets& offsets() const { return off_; }
    Process& process() { return proc_; }

private:
    bool IsPlayerController(uint64_t obj) const;
    bool IsPawn(uint64_t obj) const;
    ActorKind Classify(uint64_t actor, uint64_t cls) const;
    std::string ClassName(uint64_t cls) const;

    Process& proc_;
    Offsets off_;

    // 缓存：基址 + 全局对象地址（游戏重启/更新后自动失效重建）
    mutable uint64_t moduleBase_ = 0;
    mutable uint64_t gWorldPtr_ = 0;
    mutable uint64_t gNamesPtr_ = 0;
    mutable uint64_t cachedController_ = 0;
    mutable int64_t cacheStampMs_ = 0;
};

}  // namespace dh
