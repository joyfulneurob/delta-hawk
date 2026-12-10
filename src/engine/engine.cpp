// SPDX-License-Identifier: MIT
// delta-hawk / src/engine/engine.cpp
// UE4 只读遍历实现。所有结构偏移取自 offsets.ini，缺一即降级而非崩溃。
#include "dh/engine.h"

#include <chrono>
#include <cstdio>
#include <cstring>

namespace dh {
namespace {

int64_t NowMs() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

std::string ToLower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool Contains(const std::string& hay, const char* needle) {
    return ToLower(hay).find(ToLower(needle)) != std::string::npos;
}

// UE4 FTransform 布局：FQuat(0x00) + FVector Translation(0x10) + FVector Scale(0x1C)
constexpr uint64_t kTransformTranslation = 0x10;

}  // namespace

bool Engine::GetGWorld(uint64_t& out) const {
    if (!moduleBase_) moduleBase_ = proc_.ModuleBase(proc_.Name());
    if (!moduleBase_) return false;
    if (!gWorldPtr_) {
        if (!off_.gWorld) return false;
        gWorldPtr_ = moduleBase_ + off_.gWorld;
    }
    if (!proc_.Read<uint64_t>(gWorldPtr_, out)) return false;
    return out > 0x10000;
}

bool Engine::GetLocalPawn(uint64_t& out) const {
    uint64_t pc = 0;
    if (!GetPlayerController(pc)) return false;
    uint64_t pawn = 0;
    if (!proc_.Read<uint64_t>(pc + off_.controllerPawn, pawn)) return false;
    out = pawn;
    return pawn > 0x10000;
}

bool Engine::GetPlayerController(uint64_t& out) const {
    if (NowMs() - cacheStampMs_ < 2000 && cachedController_) {
        out = cachedController_;
        return true;
    }

    uint64_t world = 0;
    if (!GetGWorld(world)) return false;

    // 路径 A：UWorld -> OwningGameInstance -> LocalPlayers[0] -> PlayerController
    if (off_.worldGameInstance && off_.gameInstanceLocalPlayers) {
        uint64_t gameInstance = 0;
        if (proc_.Read<uint64_t>(world + off_.worldGameInstance, gameInstance) && gameInstance) {
            uint64_t localPlayersData = 0;
            int32_t count = 0;
            if (proc_.Read<uint64_t>(gameInstance + off_.gameInstanceLocalPlayers, localPlayersData) &&
                localPlayersData &&
                proc_.Read<int32_t>(gameInstance + off_.gameInstanceLocalPlayers + 8, count) &&
                count > 0 && count < 8) {
                uint64_t localPlayer = 0;
                if (proc_.Read<uint64_t>(localPlayersData, localPlayer) && localPlayer) {
                    uint64_t pc = 0;
                    if (proc_.Read<uint64_t>(localPlayer + off_.localPlayerController, pc) && pc) {
                        cachedController_ = pc;
                        cacheStampMs_ = NowMs();
                        out = pc;
                        return true;
                    }
                }
            }
        }
    }

    // 路径 B：从世界里的 Level Actors 扫 APlayerController（慢，但偏移缺失时可用）
    uint64_t level = 0;
    if (!proc_.Read<uint64_t>(world + off_.worldPersistentLevel, level) || !level) return false;
    std::vector<uint64_t> actors;
    if (!proc_.ReadTArray<uint64_t>(level + off_.levelActors, actors, 8192)) return false;

    for (uint64_t actor : actors) {
        if (!actor) continue;
        if (!IsPlayerController(actor)) continue;
        // 只取本地控制器：其 Pawn 非空且 PlayerState 存在
        uint64_t pawn = 0;
        if (proc_.Read<uint64_t>(actor + off_.controllerPawn, pawn) && pawn) {
            cachedController_ = actor;
            cacheStampMs_ = NowMs();
            out = actor;
            return true;
        }
    }
    return false;
}

bool Engine::GetCamera(Camera& out) const {
    uint64_t pc = 0;
    if (!GetPlayerController(pc)) return false;

    uint64_t camMgr = 0;
    if (!proc_.Read<uint64_t>(pc + off_.controllerCamera, camMgr) || !camMgr) return false;

    // FMinimalViewInfo: Location(0x00,12) Rotation(0x0C,12) FOV(0x18,4)
    const uint64_t pov = camMgr + off_.cameraCachePOV;
    Vec3 loc{};
    Rotator rot{};
    float fov = 90.0f;
    if (!proc_.Read<Vec3>(pov, loc)) return false;
    if (!proc_.Read<Rotator>(pov + 0x0C, rot)) return false;
    proc_.Read<float>(pov + 0x18, fov);

    // 合法性：坐标不能是 0，FOV 在 30~150 之间，pitch 在 ±90
    if (loc.IsZero()) return false;
    if (fov < 30.0f || fov > 150.0f) fov = 90.0f;
    if (rot.pitch < -90.0f || rot.pitch > 90.0f) return false;

    out.location = loc;
    out.rotation = rot;
    out.fov = fov;
    return true;
}

std::string Engine::GetObjectName(uint64_t uobject) const {
    if (!uobject) return {};
    if (!moduleBase_) moduleBase_ = proc_.ModuleBase(proc_.Name());
    if (!moduleBase_ || !off_.gNames) return {};

    if (!gNamesPtr_) gNamesPtr_ = moduleBase_ + off_.gNames;

    uint32_t nameIndex = 0;
    if (!proc_.Read<uint32_t>(uobject + off_.objectName, nameIndex)) return {};

    // UE4.23+ FNamePool:
    //   +0x00  SRWLOCK
    //   +0x08  uint32 CurrentBlock
    //   +0x0C  uint32 CurrentByteCursor
    //   +0x10  uint8* Blocks[8192]
    const uint32_t block = nameIndex >> 16;
    const uint32_t offset = nameIndex & 0xFFFF;
    if (block > 8191) return {};

    uint64_t pool = 0;
    if (!proc_.Read<uint64_t>(gNamesPtr_, pool) || !pool) return {};

    uint64_t blockPtr = 0;
    if (!proc_.Read<uint64_t>(pool + 0x10 + block * 8, blockPtr) || !blockPtr) return {};

    const uint64_t entry = blockPtr + static_cast<uint64_t>(offset) * 2;
    uint16_t header = 0;
    if (!proc_.Read<uint16_t>(entry, header)) return {};

    const bool wide = (header & 1) != 0;
    const int len = header >> 1;
    if (len <= 0 || len > 128) return {};

    std::string out;
    out.reserve(static_cast<size_t>(len));
    if (wide) {
        std::vector<char16_t> buf(static_cast<size_t>(len) + 1, 0);
        if (!proc_.ReadRaw(entry + 2, buf.data(), sizeof(char16_t) * static_cast<size_t>(len)))
            return {};
        for (int i = 0; i < len; ++i) {
            const char16_t c = buf[static_cast<size_t>(i)];
            if (!c) break;
            out.push_back(c < 0x80 ? static_cast<char>(c) : '?');
        }
    } else {
        std::vector<char> buf(static_cast<size_t>(len) + 1, 0);
        if (!proc_.ReadRaw(entry + 2, buf.data(), static_cast<size_t>(len))) return {};
        out.assign(buf.data(), static_cast<size_t>(len));
    }
    return out;
}

std::string Engine::ClassName(uint64_t cls) const {
    if (!cls) return {};
    return GetObjectName(cls);
}

bool Engine::IsPlayerController(uint64_t obj) const {
    uint64_t cls = 0;
    if (!proc_.Read<uint64_t>(obj + off_.objectClass, cls)) return false;
    const std::string name = ClassName(cls);
    return Contains(name, "PlayerController");
}

bool Engine::IsPawn(uint64_t obj) const {
    uint64_t cls = 0;
    if (!proc_.Read<uint64_t>(obj + off_.objectClass, cls)) return false;
    const std::string name = ClassName(cls);
    return Contains(name, "Character") || Contains(name, "Pawn");
}

ActorKind Engine::Classify(uint64_t actor, uint64_t cls) const {
    const std::string name = ClassName(cls);
    if (name.empty()) return ActorKind::kUnknown;

    if (Contains(name, "Vehicle") || Contains(name, "Car") || Contains(name, "Tank") ||
        Contains(name, "Helicopter") || Contains(name, "Boat"))
        return ActorKind::kVehicle;
    if (Contains(name, "AmmoBox") || Contains(name, "Ammo"))
        return ActorKind::kAmmoBox;
    if (Contains(name, "Pickup") || Contains(name, "Loot") || Contains(name, "Item"))
        return ActorKind::kLoot;
    if (Contains(name, "AI") || Contains(name, "Bot") || Contains(name, "Soldier"))
        return ActorKind::kAi;
    if (Contains(name, "Character") || Contains(name, "Pawn"))
        return ActorKind::kEnemyPlayer;
    (void)actor;
    return ActorKind::kUnknown;
}

bool Engine::ReadBones(uint64_t skeletalMesh, BoneSet& out) const {
    if (!skeletalMesh) return false;

    // 骨骼数组：TArray<FTransform>，每个 0x30（quat 16 + trans 12 + scale 12 + pad）
    uint64_t data = 0;
    int32_t count = 0;
    if (!proc_.Read<uint64_t>(skeletalMesh + off_.skeletalBoneArray, data) || !data) return false;
    if (!proc_.Read<int32_t>(skeletalMesh + off_.skeletalBoneCount, count)) return false;
    if (count < 32 || count > 512) return false;

    auto boneAt = [&](int index, Vec3& dst) {
        if (index < 0 || index >= count) return;
        Vec3 p{};
        if (proc_.Read<Vec3>(data + static_cast<uint64_t>(index) * 0x30 + kTransformTranslation, p))
            dst = p;
    };

    BoneSet b{};
    boneAt(off_.boneHead, b.head);
    boneAt(off_.boneNeck, b.neck);
    boneAt(off_.boneChest, b.chest);
    boneAt(off_.bonePelvis, b.pelvis);
    boneAt(off_.boneLeftShoulder, b.leftShoulder);
    boneAt(off_.boneRightShoulder, b.rightShoulder);
    boneAt(off_.boneLeftElbow, b.leftElbow);
    boneAt(off_.boneRightElbow, b.rightElbow);
    boneAt(off_.boneLeftHand, b.leftHand);
    boneAt(off_.boneRightHand, b.rightHand);
    boneAt(off_.boneLeftKnee, b.leftKnee);
    boneAt(off_.boneRightKnee, b.rightKnee);
    boneAt(off_.boneLeftFoot, b.leftFoot);
    boneAt(off_.boneRightFoot, b.rightFoot);

    // 合理性：头必须在骨盆上方，且间距在 20~250 单位
    const float headToPelvis = Distance(b.head, b.pelvis);
    b.valid = headToPelvis > 20.0f && headToPelvis < 250.0f && !b.head.IsZero();
    out = b;
    return b.valid;
}

bool Engine::ResolveActor(uint64_t actor, const Vec3& cameraLocation, const std::string& localName,
                          Entity& out) {
    uint64_t cls = 0;
    if (!proc_.Read<uint64_t>(actor + off_.objectClass, cls)) return false;

    const ActorKind kind = Classify(actor, cls);
    if (kind == ActorKind::kUnknown) return false;

    uint64_t root = 0;
    if (!proc_.Read<uint64_t>(actor + off_.actorRootComponent, root) || !root) return false;

    Vec3 pos{};
    if (!proc_.Read<Vec3>(root + off_.componentToWorld + kTransformTranslation, pos)) return false;
    if (pos.IsZero() || std::fabs(pos.x) > 200000.0f || std::fabs(pos.y) > 200000.0f ||
        std::fabs(pos.z) > 200000.0f)
        return false;

    Entity e{};
    e.address = actor;
    e.rootComponent = root;
    e.kind = kind;
    e.position = pos;
    e.distance = Distance(pos, cameraLocation) / 100.0f;  // UE4 单位 cm -> m

    // 玩家状态：名字 / 队伍 / 血量
    uint64_t playerState = 0;
    if (proc_.Read<uint64_t>(actor + off_.pawnPlayerState, playerState) && playerState) {
        e.playerState = playerState;
        e.name = proc_.ReadFString(playerState + off_.playerStateName);
        int team = -1;
        if (proc_.Read<int>(playerState + off_.playerStateTeam, team)) e.team = team;
        if (off_.actorHealth) {
            float hp = 0.0f;
            if (proc_.Read<float>(playerState + off_.actorHealth, hp) && hp > 0.0f && hp <= 1000.0f)
                e.health = hp;
        }
    }

    if (e.name.empty() && localName.empty()) e.name = "";

    // 骨骼
    if (kind == ActorKind::kEnemyPlayer || kind == ActorKind::kAi) {
        uint64_t mesh = 0;
        if (proc_.Read<uint64_t>(actor + off_.characterMesh, mesh) && mesh) {
            e.hasBones = ReadBones(mesh, e.bones);
        }
    }

    // 包围盒：玩家用骨骼推，载具用固定尺寸
    if (e.hasBones) {
        const float top = e.bones.head.z + 10.0f;
        const float bottom = std::min(e.bones.leftFoot.z, e.bones.rightFoot.z);
        e.extent = Vec3{35.0f, 35.0f, std::max(20.0f, (top - bottom) * 0.5f)};
        e.position = Vec3{e.position.x, e.position.y, (top + bottom) * 0.5f};
    } else if (kind == ActorKind::kVehicle) {
        e.extent = Vec3{150.0f, 250.0f, 120.0f};
    } else if (kind == ActorKind::kLoot || kind == ActorKind::kAmmoBox) {
        e.extent = Vec3{25.0f, 25.0f, 25.0f};
    }

    out = e;
    return true;
}

WorldSnapshot Engine::Tick() {
    WorldSnapshot snap{};
    const auto t0 = std::chrono::steady_clock::now();

    uint64_t world = 0;
    if (!GetGWorld(world)) return snap;

    Camera cam{};
    if (!GetCamera(cam)) return snap;
    snap.camera = cam;

    uint64_t localPawn = 0;
    GetLocalPawn(localPawn);
    snap.localPawn = localPawn;

    if (localPawn) {
        uint64_t root = 0;
        if (proc_.Read<uint64_t>(localPawn + off_.actorRootComponent, root) && root) {
            proc_.Read<Vec3>(root + off_.componentToWorld + kTransformTranslation, snap.localPosition);
        }
        uint64_t ps = 0;
        if (proc_.Read<uint64_t>(localPawn + off_.pawnPlayerState, ps) && ps) {
            int team = -1;
            if (proc_.Read<int>(ps + off_.playerStateTeam, team)) snap.localTeam = team;
        }
    }

    uint64_t level = 0;
    if (!proc_.Read<uint64_t>(world + off_.worldPersistentLevel, level) || !level) return snap;

    std::vector<uint64_t> actors;
    if (!proc_.ReadTArray<uint64_t>(level + off_.levelActors, actors, 16384)) return snap;
    snap.actorScanned = static_cast<int>(actors.size());

    snap.entities.reserve(actors.size() / 4 + 8);
    for (uint64_t actor : actors) {
        if (!actor || actor == localPawn) continue;

        Entity e{};
        if (!ResolveActor(actor, cam.location, "", e)) continue;

        if (e.team >= 0 && snap.localTeam >= 0 && e.team == snap.localTeam) {
            e.kind = ActorKind::kTeammate;
        }
        if (e.playerState && snap.localPawn) {
            uint64_t localPs = 0;
            if (proc_.Read<uint64_t>(snap.localPawn + off_.pawnPlayerState, localPs) &&
                localPs == e.playerState) {
                e.isLocal = true;
                e.kind = ActorKind::kLocalPlayer;
                snap.localPosition = e.position;
            }
        }
        if (e.kind == ActorKind::kTeammate || e.isLocal) continue;

        snap.entities.push_back(std::move(e));
    }
    snap.actorAccepted = static_cast<int>(snap.entities.size());

    const auto t1 = std::chrono::steady_clock::now();
    snap.readMs = std::chrono::duration<double, std::milli>(t1 - t0).count();
    snap.valid = true;
    return snap;
}

}  // namespace dh
