// SPDX-License-Identifier: MIT
// delta-hawk / include/dh/config.h
// 极简 INI 配置：解析 / 读取 / 保存。零第三方依赖，平台无关。
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace dh {

class IniFile {
public:
    bool Load(const std::string& path);
    bool Save(const std::string& path) const;

    std::string GetString(const std::string& section, const std::string& key,
                          const std::string& def = "") const;
    int GetInt(const std::string& section, const std::string& key, int def = 0) const;
    float GetFloat(const std::string& section, const std::string& key, float def = 0.0f) const;
    bool GetBool(const std::string& section, const std::string& key, bool def = false) const;

    // 16 进制偏移（支持 "0x" 前缀与纯数字）
    uint64_t GetHex(const std::string& section, const std::string& key, uint64_t def = 0) const;
    void Set(const std::string& section, const std::string& key, const std::string& value);
    bool Has(const std::string& section, const std::string& key) const;

private:
    std::map<std::string, std::map<std::string, std::string>> data_;
};

// 游戏内部结构偏移。更新客户端后只需改 offsets.ini，无需重编译。
struct Offsets {
    // 全局符号（模块基址 + RVA）
    uint64_t gWorld = 0;
    uint64_t gNames = 0;
    uint64_t gObjects = 0;

    // UObject
    uint64_t objectIndex = 0xC;       // UObjectBase::InternalIndex / ObjectIndex
    uint64_t objectClass = 0x10;      // UObjectBase::ClassPrivate
    uint64_t objectName = 0x18;       // FName (uint32 Index + uint32 Number)
    uint64_t objectOuter = 0x20;      // UObject::OuterPrivate

    // UWorld -> GameInstance -> LocalPlayers -> PlayerController
    uint64_t worldGameInstance = 0x1D0;
    uint64_t gameInstanceLocalPlayers = 0x38;
    uint64_t localPlayerController = 0x30;

    // UWorld -> ULevel -> Actors
    uint64_t worldPersistentLevel = 0x30;
    uint64_t levelActors = 0x98;      // TArray<AActor*>
    uint64_t levelActorCount = 0xA0;  // 若 TArray 布局为 {ptr,num,max} 则用 +8

    // AActor
    uint64_t actorRootComponent = 0x130;
    uint64_t actorOwner = 0x190;
    uint64_t actorHealth = 0;         // 无通用值，由角色类偏移补齐
    uint64_t actorTeam = 0;           // PlayerState::TeamID

    // APawn / ACharacter
    uint64_t pawnPlayerState = 0x248;
    uint64_t characterMesh = 0x280;

    // USceneComponent
    uint64_t componentToWorld = 0x1C0;   // FTransform
    uint64_t skeletalBoneArray = 0x5B0;  // TArray<FTransform>
    uint64_t skeletalBoneCount = 0x5B8;

    // APlayerState
    uint64_t playerStateName = 0x2E0;    // FString
    uint64_t playerStateTeam = 0xE8;     // uint8/int

    // APlayerController
    uint64_t controllerPawn = 0x2A8;
    uint64_t controllerCamera = 0x2C8;   // APlayerCameraManager*

    // APlayerCameraManager
    uint64_t cameraCachePOV = 0x9F0;     // FMinimalViewInfo {FVector Loc, FRotator Rot, float FOV}
    uint64_t cameraViewTarget = 0x9D0;

    // 骨骼索引（UE4 Mannequin 默认值，换模型/换版本必须用 sdk_dump.py 校准）
    int boneHead = 110;
    int boneNeck = 66;
    int boneChest = 7;
    int bonePelvis = 1;
    int boneLeftShoulder = 37;
    int boneRightShoulder = 84;
    int boneLeftElbow = 38;
    int boneRightElbow = 85;
    int boneLeftHand = 40;
    int boneRightHand = 87;
    int boneLeftKnee = 44;
    int boneRightKnee = 92;
    int boneLeftFoot = 45;
    int boneRightFoot = 93;

    static Offsets FromIni(const IniFile& ini);
    void Dump() const;
};

// 运行时/界面配置
struct Settings {
    // ESP
    bool espEnabled = true;
    bool espBox = true;
    bool espSkeleton = true;
    bool espHealth = true;
    bool espName = true;
    bool espDistance = true;
    bool espWeapon = false;
    bool espVehicle = true;
    bool espLoot = false;
    bool espRadar = true;
    bool espOffscreenIndicator = true;
    float espMaxDistance = 600.0f;
    float radarRange = 300.0f;

    // Aimbot
    bool aimEnabled = false;
    bool aimVisibleOnly = true;
    float aimFov = 120.0f;       // 屏幕像素半径
    float aimSmoothing = 6.0f;   // 越大越慢/越像人
    float aimMaxStep = 6.0f;     // 单帧最大角度（度）
    int aimBone = 0;             // 0=head 1=chest 2=pelvis
    bool aimHumanize = true;
    float aimJitter = 0.35f;
    int aimKey = 0x02;           // VK_RBUTTON

    // 显示
    bool menuVisible = true;
    int menuKey = 0x2D;          // VK_INSERT
    bool streamproof = true;
    bool drawFps = true;

    // 读取通道（rpm / driver / dma）。CLI --reader 优先于此值。
    // 默认 rpm：不依赖自备驱动，能走到 Probe 真正验证通道是否可用。
    std::string readerKind = "rpm";

    bool Load(const std::string& path);
    bool Save(const std::string& path) const;
};

}  // namespace dh
