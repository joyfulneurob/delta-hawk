#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""delta-hawk 偏移扫描器（UE4 / 三角洲行动）

目标：游戏每次更新后，10 分钟内重新产出可用的 config/offsets.ini。

用法：
    pip install pymem
    python tools/offsets_scan.py --list
    python tools/offsets_scan.py --process DeltaForceClient-Win64-Shipping.exe \
                                --out config/offsets.ini --verbose

流程：
    1. Attach 进程，解析主模块 PE，得到 .data/.rdata 段范围
    2. 在 .data 中扫 FNamePool 指针  -> GNames RVA
    3. 在 .data 中扫 TUObjectArray   -> GObjects RVA（用 GNames 验证前 N 个对象可解析）
    4. 遍历对象找 UWorld 实例，再扫 .data 找指向它的全局指针 -> GWorld RVA
    5. 从 UWorld 推导：PersistentLevel / Level.Actors
    6. 从 Character 推导：RootComponent / PlayerState / Mesh / ComponentToWorld
    7. 输出 offsets.ini（含置信度注释）

注意：脚本只读内存（PROCESS_VM_READ），不写、不注入。
"""
from __future__ import annotations

import argparse
import struct
import sys
from dataclasses import dataclass
from typing import Iterable, Optional

try:
    import pymem
except ImportError:
    print("[!] 缺少依赖：pip install pymem", file=sys.stderr)
    raise SystemExit(2)

PAGE = 0x1000


# --------------------------------------------------------------------------- 基础读取
class Reader:
    def __init__(self, pm: "pymem.Pymem"):
        self.pm = pm

    def read(self, addr: int, size: int) -> Optional[bytes]:
        if addr <= 0 or size <= 0 or size > 0x10000:
            return None
        try:
            return self.pm.read_bytes(addr, size)
        except Exception:
            return None

    def u64(self, addr: int) -> Optional[int]:
        b = self.read(addr, 8)
        return struct.unpack("<Q", b)[0] if b else None

    def u32(self, addr: int) -> Optional[int]:
        b = self.read(addr, 4)
        return struct.unpack("<I", b)[0] if b else None

    def i32(self, addr: int) -> Optional[int]:
        b = self.read(addr, 4)
        return struct.unpack("<i", b)[0] if b else None

    def f32(self, addr: int) -> Optional[float]:
        b = self.read(addr, 4)
        return struct.unpack("<f", b)[0] if b else None

    def vec3(self, addr: int) -> Optional[tuple]:
        b = self.read(addr, 12)
        return struct.unpack("<fff", b) if b else None

    def ptr_ok(self, addr: Optional[int]) -> bool:
        return bool(addr) and 0x10000 < addr < 0x7FFFFFFFFFFF


# --------------------------------------------------------------------------- PE 段
@dataclass
class Section:
    name: str
    va: int
    vsize: int


def parse_sections(r: Reader, base: int) -> list[Section]:
    out: list[Section] = []
    dos = r.read(base, 0x40)
    if not dos or dos[:2] != b"MZ":
        return out
    e_lfanew = struct.unpack("<I", dos[0x3C:0x40])[0]
    nt = r.read(base + e_lfanew, 0x108)
    if not nt or nt[:4] != b"PE\0\0":
        return out
    num_sections = struct.unpack("<H", nt[6:8])[0]
    opt_size = struct.unpack("<H", nt[20:22])[0]
    sec_off = 0x18 + opt_size
    raw = r.read(base + e_lfanew + sec_off, 40 * num_sections)
    if not raw:
        return out
    for i in range(num_sections):
        chunk = raw[i * 40:(i + 1) * 40]
        name = chunk[:8].rstrip(b"\0").decode("ascii", "ignore")
        vsize = struct.unpack("<I", chunk[8:12])[0]
        va = struct.unpack("<I", chunk[12:16])[0]
        out.append(Section(name, base + va, vsize))
    return out


def iter_qwords(r: Reader, start: int, size: int, step: int = 8) -> Iterable[tuple[int, int]]:
    """按步长产出 (地址, 值)，分块读取减少 IO。"""
    chunk = 0x4000
    offset = 0
    while offset < size:
        to_read = min(chunk, size - offset)
        data = r.read(start + offset, to_read)
        if not data:
            offset += PAGE
            continue
        for i in range(0, len(data) - 7, step):
            yield start + offset + i, struct.unpack_from("<Q", data, i)[0]
        offset += len(data)


# --------------------------------------------------------------------------- FName
def read_fname(r: Reader, pool: int, index: int) -> Optional[str]:
    block = index >> 16
    offset = index & 0xFFFF
    if block > 8191:
        return None
    blocks = r.u64(pool + 0x10 + block * 8)
    if not r.ptr_ok(blocks):
        return None
    entry = blocks + offset * 2
    header = r.read(entry, 2)
    if not header:
        return None
    h = struct.unpack("<H", header)[0]
    wide = h & 1
    length = h >> 1
    if length <= 0 or length > 128:
        return None
    if wide:
        raw = r.read(entry + 2, length * 2)
        if not raw:
            return None
        try:
            return raw.decode("utf-16-le", "ignore")
        except Exception:
            return None
    raw = r.read(entry + 2, length)
    if not raw:
        return None
    try:
        return raw.decode("ascii")
    except Exception:
        return None


def looks_like_fname_pool(r: Reader, pool: int) -> bool:
    if not r.ptr_ok(pool):
        return False
    current_block = r.u32(pool + 0x08)
    cursor = r.u32(pool + 0x0C)
    if current_block is None or cursor is None:
        return False
    if current_block > 8191 or cursor > 0x20000:
        return False
    blocks0 = r.u64(pool + 0x10)
    if not r.ptr_ok(blocks0):
        return False
    header = r.read(blocks0, 2)
    if not header:
        return False
    h = struct.unpack("<H", header)[0]
    length = h >> 1
    if not (0 < length <= 64):
        return False
    text = r.read(blocks0 + 2, min(length, 32))
    if not text:
        return False
    printable = sum(1 for c in text if 32 <= c < 127)
    return printable >= max(1, len(text) * 3 // 4)


def find_gnames(r: Reader, sections: list[Section], verbose: bool) -> list[int]:
    cands: list[int] = []
    for sec in sections:
        if sec.name.lower() not in (".data", ".rdata", ".bss"):
            continue
        for addr, value in iter_qwords(r, sec.va, sec.vsize):
            if not r.ptr_ok(value):
                continue
            if looks_like_fname_pool(r, value):
                cands.append(addr)
    if verbose:
        print(f"[*] GNames 候选 {len(cands)} 个: {[hex(c) for c in cands[:5]]}")
    return cands


# --------------------------------------------------------------------------- GObjects
def looks_like_objects_array(r: Reader, ptr: int, count: int, gnames: int) -> bool:
    if not r.ptr_ok(ptr) or not (1000 < count < 6_000_000):
        return False
    # 抽样：前 64 个对象里，要求 >60% 能解出名字，且名字是 ASCII
    ok = 0
    sampled = 0
    for i in range(0, min(count, 4096), max(1, min(count, 4096) // 64)):
        obj = r.u64(ptr + i * 8)
        if not r.ptr_ok(obj):
            continue
        sampled += 1
        name_index = r.u32(obj + 0x18)
        if name_index is None:
            continue
        name = read_fname(r, gnames, name_index)
        if name and len(name) > 1 and all(32 <= ord(c) < 127 for c in name[:16]):
            ok += 1
    return sampled >= 8 and ok >= sampled * 0.6


def find_gobjects(r: Reader, sections: list[Section], gnames: int, verbose: bool) -> list[tuple]:
    cands: list[tuple] = []
    for sec in sections:
        if sec.name.lower() not in (".data", ".rdata", ".bss"):
            continue
        for addr, value in iter_qwords(r, sec.va, sec.vsize):
            if not r.ptr_ok(value):
                continue
            num = r.i32(addr + 8)
            mx = r.i32(addr + 12)
            if num is None or mx is None or num <= 0 or mx < num or mx > 8_000_000:
                continue
            if looks_like_objects_array(r, value, num, gnames):
                cands.append((addr, value, num))
    if verbose:
        print(f"[*] GObjects 候选 {len(cands)} 个: "
              f"{[(hex(a), n) for a, _, n in cands[:5]]}")
    return cands


# --------------------------------------------------------------------------- World
def object_name(r: Reader, gnames: int, obj: int) -> Optional[str]:
    if not r.ptr_ok(obj):
        return None
    name_index = r.u32(obj + 0x18)
    if name_index is None:
        return None
    return read_fname(r, gnames, name_index)


def object_class_name(r: Reader, gnames: int, obj: int) -> Optional[str]:
    cls = r.u64(obj + 0x10)
    if not r.ptr_ok(cls):
        return None
    return object_name(r, gnames, cls)


def iterate_objects(r: Reader, objects: int, count: int, limit: int = 2_000_000):
    shown = min(count, limit)
    for i in range(shown):
        obj = r.u64(objects + i * 8)
        if r.ptr_ok(obj):
            yield obj


def find_world_instance(r: Reader, gnames: int, objects: int, count: int, verbose: bool) -> Optional[int]:
    hits = []
    for obj in iterate_objects(r, objects, count):
        cls = object_class_name(r, gnames, obj)
        if cls in ("World", "UWorld"):
            hits.append(obj)
    if verbose:
        print(f"[*] UWorld 实例 {len(hits)} 个: {[hex(h) for h in hits[:5]]}")
    return hits[0] if hits else None


def find_global_for(r: Reader, sections: list[Section], target: int) -> list[int]:
    out = []
    for sec in sections:
        if sec.name.lower() not in (".data", ".rdata"):
            continue
        for addr, value in iter_qwords(r, sec.va, sec.vsize):
            if value == target:
                out.append(addr)
    return out


# --------------------------------------------------------------------------- 结构推导
def read_tarray(r: Reader, addr: int) -> Optional[tuple]:
    data = r.u64(addr)
    num = r.i32(addr + 8)
    mx = r.i32(addr + 12)
    if not r.ptr_ok(data) or num is None or mx is None:
        return None
    if num <= 0 or num > mx or mx > 200000:
        return None
    return data, num, mx


def derive_world_offsets(r: Reader, gnames: int, world: int, verbose: bool) -> dict:
    """在 UWorld 上扫指针，找 PersistentLevel（类名 Level，且内部含 Actors TArray）。"""
    result = {}
    for off in range(0, 0x800, 8):
        ptr = r.u64(world + off)
        if not r.ptr_ok(ptr):
            continue
        cls = object_class_name(r, gnames, ptr)
        if not cls or "Level" not in cls:
            continue
        # 在该 Level 上找 Actors 数组：TArray<AActor*>，元素类名可解析
        for aoff in range(0, 0x400, 8):
            tarr = read_tarray(r, ptr + aoff)
            if not tarr:
                continue
            data, num, _ = tarr
            if not (20 <= num <= 20000):
                continue
            sample_ok = 0
            sample_total = 0
            for i in range(0, min(num, 100), max(1, min(num, 100) // 20 or 1)):
                actor = r.u64(data + i * 8)
                if not r.ptr_ok(actor):
                    continue
                sample_total += 1
                acls = object_class_name(r, gnames, actor)
                if acls and len(acls) > 2 and all(32 <= ord(c) < 127 for c in acls[:12]):
                    sample_ok += 1
            if sample_total >= 5 and sample_ok >= sample_total * 0.7:
                result["world_persistent_level"] = off
                result["level_actors"] = aoff
                result["_level_ptr"] = ptr
                result["_actors_data"] = data
                result["_actors_num"] = num
                if verbose:
                    print(f"[+] PersistentLevel +0x{off:X}, Actors +0x{aoff:X} "
                          f"(count={num}, 命中率={sample_ok}/{sample_total})")
                return result
    return result


def derive_character_offsets(r: Reader, gnames: int, actors_data: int, actors_num: int,
                             verbose: bool) -> dict:
    """从一个 Character 实例上推导 RootComponent / PlayerState / Mesh。"""
    out = {}
    char = None
    for i in range(min(actors_num, 4000)):
        actor = r.u64(actors_data + i * 8)
        if not r.ptr_ok(actor):
            continue
        cls = object_class_name(r, gnames, actor)
        if cls and ("Character" in cls or "Pawn" in cls):
            char = actor
            break
    if char is None:
        return out
    out["_character"] = char
    if verbose:
        print(f"[+] 样本 Character: 0x{char:X} ({object_class_name(r, gnames, char)})")

    # RootComponent：指向 SceneComponent，且其 +0x10 平移为合理坐标
    for off in range(0, 0x600, 8):
        ptr = r.u64(char + off)
        if not r.ptr_ok(ptr):
            continue
        cls = object_class_name(r, gnames, ptr)
        if not cls or ("Component" not in cls and "SceneComponent" not in cls):
            continue
        # 在组件上找 FTransform：quat 归一 + 平移合理
        for toff in range(0, 0x500, 8):
            q = r.read(ptr + toff, 16)
            if not q:
                continue
            qx, qy, qz, qw = struct.unpack("<ffff", q)
            norm = qx * qx + qy * qy + qz * qz + qw * qw
            if not (0.97 < norm < 1.03):
                continue
            t = r.vec3(ptr + toff + 0x10)
            if not t:
                continue
            if abs(t[0]) < 200000 and abs(t[1]) < 200000 and abs(t[2]) < 200000 and \
               (abs(t[0]) > 1 or abs(t[1]) > 1):
                out["actor_root_component"] = off
                out["component_to_world"] = toff
                out["_root"] = ptr
                if verbose:
                    print(f"[+] RootComponent +0x{off:X}, ComponentToWorld +0x{toff:X}, "
                          f"loc={tuple(round(v,1) for v in t)}")
                break
        if "actor_root_component" in out:
            break

    # PlayerState / Mesh：按类名过滤
    for off in range(0, 0x800, 8):
        ptr = r.u64(char + off)
        if not r.ptr_ok(ptr):
            continue
        cls = object_class_name(r, gnames, ptr) or ""
        if "PlayerState" in cls and "pawn_player_state" not in out:
            out["pawn_player_state"] = off
            if verbose:
                print(f"[+] PlayerState +0x{off:X}")
        elif "SkeletalMeshComponent" in cls and "character_mesh" not in out:
            out["character_mesh"] = off
            if verbose:
                print(f"[+] SkeletalMesh +0x{off:X}")
        if "pawn_player_state" in out and "character_mesh" in out:
            break
    return out


# --------------------------------------------------------------------------- 输出
def write_ini(path: str, values: dict, base: int, notes: dict) -> None:
    def hexv(k: str, default: str = "0x0") -> str:
        v = values.get(k)
        return f"0x{v:X}" if isinstance(v, int) else default

    lines = [
        "; delta-hawk offsets -- 由 tools/offsets_scan.py 自动生成",
        "; 更新方式: python tools/offsets_scan.py --process <游戏进程> --out config/offsets.ini",
        "",
        "[globals]",
        f"gworld={hexv('gworld')}          ; {notes.get('gworld', '')}",
        f"gnames={hexv('gnames')}          ; {notes.get('gnames', '')}",
        f"gobjects={hexv('gobjects')}      ; {notes.get('gobjects', '')}",
        "",
        "[ue]",
        "object_index=0xC",
        "object_class=0x10",
        "object_name=0x18",
        "object_outer=0x20",
        f"world_game_instance={hexv('world_game_instance', '0x1D0')}",
        "game_instance_local_players=0x38",
        "local_player_controller=0x30",
        f"world_persistent_level={hexv('world_persistent_level', '0x30')}",
        f"level_actors={hexv('level_actors', '0x98')}",
        f"level_actor_count={hexv('level_actor_count', '0xA0')}",
        f"actor_root_component={hexv('actor_root_component', '0x130')}",
        "actor_owner=0x190",
        "actor_health=0x0            ; 血量字段需按角色类单独校准",
        "actor_team=0x0",
        f"pawn_player_state={hexv('pawn_player_state', '0x248')}",
        f"character_mesh={hexv('character_mesh', '0x280')}",
        f"component_to_world={hexv('component_to_world', '0x1C0')}",
        "skeletal_bone_array=0x5B0",
        "skeletal_bone_count=0x5B8",
        "playerstate_name=0x2E0",
        "playerstate_team=0xE8",
        "controller_pawn=0x2A8",
        "controller_camera=0x2C8",
        "camera_cache_pov=0x9F0",
        "camera_view_target=0x9D0",
        "",
        "[bones]",
        "; UE4 Mannequin 默认索引，换模型后请用 tools/sdk_dump.py 校准",
        "head=110",
        "neck=66",
        "chest=7",
        "pelvis=1",
        "left_shoulder=37",
        "right_shoulder=84",
        "left_elbow=38",
        "right_elbow=85",
        "left_hand=40",
        "right_hand=87",
        "left_knee=44",
        "right_knee=92",
        "left_foot=45",
        "right_foot=93",
        "",
        f"; 主模块基址: 0x{base:X}",
    ]
    with open(path, "w", encoding="utf-8") as f:
        f.write("\n".join(lines) + "\n")
    print(f"[+] 已写出 {path}")


def main() -> int:
    ap = argparse.ArgumentParser(description="delta-hawk UE4 偏移扫描器")
    ap.add_argument("--process", default="DeltaForceClient-Win64-Shipping.exe")
    ap.add_argument("--pid", type=int, default=0)
    ap.add_argument("--out", default="config/offsets.ini")
    ap.add_argument("--list", action="store_true", help="列出包含 Delta 的进程")
    ap.add_argument("--verbose", action="store_true")
    args = ap.parse_args()

    if args.list:
        for p in pymem.process.list_processes():
            name = p.szExeFile.decode("utf-8", "ignore") if isinstance(p.szExeFile, bytes) else str(p.szExeFile)
            if "delta" in name.lower() or "df" in name.lower():
                print(f"pid={p.th32ProcessID:<8} {name}")
        return 0

    try:
        pm = pymem.Pymem(args.pid) if args.pid else pymem.Pymem(args.process)
    except Exception as e:
        print(f"[!] 附加失败: {e}", file=sys.stderr)
        return 1

    r = Reader(pm)
    base = pm.base_address
    print(f"[*] 已附加 pid={pm.process_id} base=0x{base:X}")

    sections = parse_sections(r, base)
    if not sections:
        print("[!] PE 解析失败", file=sys.stderr)
        return 1
    if args.verbose:
        for s in sections:
            print(f"    {s.name:<10} va=0x{s.va:X} size=0x{s.vsize:X}")

    print("[*] 扫描 GNames (FNamePool)...")
    gnames_cands = find_gnames(r, sections, args.verbose)
    if not gnames_cands:
        print("[!] 未找到 GNames，游戏可能更换了 FName 结构或有反扫描", file=sys.stderr)
        return 1
    gnames_global = gnames_cands[0]
    gnames_pool = r.u64(gnames_global)
    print(f"[+] GNames RVA = 0x{gnames_global - base:X} (pool=0x{gnames_pool:X})")

    print("[*] 扫描 GObjects (TUObjectArray)...")
    gobjects_cands = find_gobjects(r, sections, gnames_pool, args.verbose)
    if not gobjects_cands:
        print("[!] 未找到 GObjects", file=sys.stderr)
        return 1
    gobjects_global, objects_ptr, objects_num = gobjects_cands[0]
    print(f"[+] GObjects RVA = 0x{gobjects_global - base:X} (objects={objects_num})")

    print("[*] 定位 UWorld 实例...")
    world = find_world_instance(r, gnames_pool, objects_ptr, objects_num, args.verbose)
    if not world:
        print("[!] 未找到 UWorld 实例（可能不在对局中，请进训练场后重试）", file=sys.stderr)
        return 1
    print(f"[+] UWorld = 0x{world:X}")

    gworld_hits = find_global_for(r, sections, world)
    if not gworld_hits:
        print("[!] 未找到 GWorld 全局指针", file=sys.stderr)
        return 1
    gworld_global = gworld_hits[0]
    print(f"[+] GWorld RVA = 0x{gworld_global - base:X}"
          f"{' (多个候选)' if len(gworld_hits) > 1 else ''}")

    print("[*] 推导世界结构...")
    world_offs = derive_world_offsets(r, gnames_pool, world, args.verbose)

    values = {
        "gworld": gworld_global - base,
        "gnames": gnames_global - base,
        "gobjects": gobjects_global - base,
    }
    values.update({k: v for k, v in world_offs.items() if not k.startswith("_")})

    if world_offs.get("_actors_data"):
        print("[*] 推导角色结构...")
        char_offs = derive_character_offsets(
            r, gnames_pool, world_offs["_actors_data"], world_offs["_actors_num"], args.verbose)
        values.update({k: v for k, v in char_offs.items() if not k.startswith("_")})

    notes = {
        "gworld": "UWorld* 全局指针",
        "gnames": "FNamePool*",
        "gobjects": "TUObjectArray {Data,Max,Num}",
    }
    write_ini(args.out, values, base, notes)

    missing = [k for k in ("world_persistent_level", "level_actors", "actor_root_component")
               if k not in values]
    if missing:
        print(f"[!] 以下偏移未能自动推导，需手工校准: {missing}")
        print("    参考 docs/03-偏移获取手册.md 的『人工兜底』一节")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
