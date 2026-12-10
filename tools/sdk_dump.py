#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""delta-hawk SDK dump / 字段探针

两个用途：
  1) `--classes`        统计所有 UClass 的实例数（确认类名，用于 Classify 规则校准）
  2) `--probe <Class>`  对某个类的实例做字段探针：扫描 +0x0 ~ +0x800，
                        把"偏移 -> 指向对象的类名"列出来，手工校准偏移时最有效

用法：
    python tools/sdk_dump.py --process DeltaForceClient-Win64-Shipping.exe --classes
    python tools/sdk_dump.py --process ... --probe BP_PlayerCharacter_C
    python tools/sdk_dump.py --process ... --probe PlayerController --json out.json

依赖：pip install pymem
"""
from __future__ import annotations

import argparse
import json
import struct
import sys
from collections import Counter, defaultdict
from typing import Optional

try:
    import pymem
except ImportError:
    print("[!] 缺少依赖：pip install pymem", file=sys.stderr)
    raise SystemExit(2)


class Reader:
    def __init__(self, pm):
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

    def f32(self, addr: int) -> Optional[float]:
        b = self.read(addr, 4)
        return struct.unpack("<f", b)[0] if b else None

    def ptr_ok(self, addr: Optional[int]) -> bool:
        return bool(addr) and 0x10000 < addr < 0x7FFFFFFFFFFF


def read_fname(r: Reader, pool: int, index: int) -> Optional[str]:
    block, offset = index >> 16, index & 0xFFFF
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
    wide, length = h & 1, h >> 1
    if not (0 < length <= 128):
        return None
    if wide:
        raw = r.read(entry + 2, length * 2)
        return raw.decode("utf-16-le", "ignore") if raw else None
    raw = r.read(entry + 2, length)
    try:
        return raw.decode("ascii") if raw else None
    except Exception:
        return None


def find_globals(r: Reader, base: int):
    """定位 GNames / GObjects（与 offsets_scan.py 相同的启发式，但更快：只扫 .data 前 8MB）"""
    dos = r.read(base, 0x40)
    if not dos or dos[:2] != b"MZ":
        raise SystemExit("[!] PE 解析失败")
    e_lfanew = struct.unpack("<I", dos[0x3C:0x40])[0]
    nt = r.read(base + e_lfanew, 0x108)
    nsec = struct.unpack("<H", nt[6:8])[0]
    opt_size = struct.unpack("<H", nt[20:22])[0]
    raw = r.read(base + e_lfanew + 0x18 + opt_size, 40 * nsec)

    sections = []
    for i in range(nsec):
        c = raw[i * 40:(i + 1) * 40]
        name = c[:8].rstrip(b"\0").decode("ascii", "ignore")
        vsize, va = struct.unpack("<I", c[8:12])[0], struct.unpack("<I", c[12:16])[0]
        sections.append((name, base + va, vsize))

    gnames_pool = None
    for name, va, size in sections:
        if name.lower() not in (".data", ".rdata"):
            continue
        off = 0
        while off < size and gnames_pool is None:
            data = r.read(va + off, 0x8000)
            if not data:
                off += 0x1000
                continue
            for i in range(0, len(data) - 8, 8):
                v = struct.unpack_from("<Q", data, i)[0]
                if not r.ptr_ok(v):
                    continue
                blocks0 = r.u64(v + 0x10)
                if not r.ptr_ok(blocks0):
                    continue
                header = r.read(blocks0, 2)
                if not header:
                    continue
                length = struct.unpack("<H", header)[0] >> 1
                if 0 < length <= 64 and r.read(blocks0 + 2, min(length, 16)):
                    gnames_pool = v
                    print(f"[+] FNamePool = 0x{v:X}")
                    break
            off += len(data)

    if not gnames_pool:
        raise SystemExit("[!] GNames 未找到")

    objects_ptr = objects_num = None
    for name, va, size in sections:
        if name.lower() not in (".data", ".rdata"):
            continue
        off = 0
        while off < size and objects_ptr is None:
            data = r.read(va + off, 0x8000)
            if not data:
                off += 0x1000
                continue
            for i in range(0, len(data) - 16, 8):
                p = struct.unpack_from("<Q", data, i)[0]
                num = struct.unpack_from("<i", data, i + 8)[0]
                mx = struct.unpack_from("<i", data, i + 12)[0]
                if not (r.ptr_ok(p) and 1000 < num <= mx < 8_000_000):
                    continue
                ok = 0
                for k in range(0, 32):
                    obj = r.u64(p + k * 8)
                    if not r.ptr_ok(obj):
                        continue
                    idx = r.u32(obj + 0x18)
                    if idx is not None and read_fname(r, gnames_pool, idx):
                        ok += 1
                if ok >= 20:
                    objects_ptr, objects_num = p, num
                    print(f"[+] UObjectArray = 0x{p:X}  count={num}")
                    break
            off += len(data)

    if not objects_ptr:
        raise SystemExit("[!] GObjects 未找到")
    return gnames_pool, objects_ptr, objects_num


def iterate(r: Reader, objects: int, count: int):
    for i in range(min(count, 3_000_000)):
        obj = r.u64(objects + i * 8)
        if r.ptr_ok(obj):
            yield obj


def main() -> int:
    ap = argparse.ArgumentParser(description="delta-hawk SDK dump / 字段探针")
    ap.add_argument("--process", default="DeltaForceClient-Win64-Shipping.exe")
    ap.add_argument("--classes", action="store_true", help="统计所有类的实例数")
    ap.add_argument("--probe", default="", help="对指定类名的实例做字段探针")
    ap.add_argument("--limit", type=int, default=6, help="探针最多分析几个实例")
    ap.add_argument("--json", default="", help="把结果写入 json")
    args = ap.parse_args()

    try:
        pm = pymem.Pymem(args.process)
    except Exception as e:
        print(f"[!] 附加失败: {e}", file=sys.stderr)
        return 1

    r = Reader(pm)
    gnames, objects, count = find_globals(r, pm.base_address)

    def name_of(obj: int) -> Optional[str]:
        idx = r.u32(obj + 0x18)
        return read_fname(r, gnames, idx) if idx is not None else None

    def class_of(obj: int) -> Optional[str]:
        cls = r.u64(obj + 0x10)
        return name_of(cls) if r.ptr_ok(cls) else None

    if args.classes:
        counter = Counter()
        for obj in iterate(r, objects, count):
            c = class_of(obj)
            if c:
                counter[c] += 1
        print(f"[+] 共 {len(counter)} 个类，Top 60：")
        for name, n in counter.most_common(60):
            print(f"    {n:>7}  {name}")
        if args.json:
            with open(args.json, "w", encoding="utf-8") as f:
                json.dump(counter.most_common(), f, ensure_ascii=False, indent=2)
            print(f"[+] 已写出 {args.json}")

    if args.probe:
        targets = []
        for obj in iterate(r, objects, count):
            if class_of(obj) == args.probe:
                targets.append(obj)
                if len(targets) >= args.limit:
                    break
        if not targets:
            print(f"[!] 没有找到类 {args.probe} 的实例（确认类名大小写）", file=sys.stderr)
            return 1

        report = {}
        for obj in targets:
            fields = []
            for off in range(0, 0x800, 8):
                v = r.u64(obj + off)
                line = {"offset": f"0x{off:X}"}
                if r.ptr_ok(v):
                    cname = class_of(v) or name_of(v)
                    if cname:
                        line["ptr"] = f"0x{v:X}"
                        line["class"] = cname
                        fields.append(line)
                        continue
                f = r.f32(obj + off)
                if f is not None and abs(f) < 1e7:
                    line["f32"] = round(f, 3)
                u = r.u32(obj + off)
                if u is not None and 0 < u < 1_000_000:
                    line["u32"] = u
                fields.append(line)
            report[f"0x{obj:X}"] = fields
            print(f"\n=== {args.probe} @ 0x{obj:X} ===")
            for f in fields:
                if "class" in f:
                    print(f"  {f['offset']}: -> {f['class']}  ({f['ptr']})")
                elif "f32" in f and abs(f["f32"]) > 0.001:
                    print(f"  {f['offset']}: f32={f['f32']} u32={f.get('u32', '-')}")

        if args.json:
            with open(args.json, "w", encoding="utf-8") as f:
                json.dump(report, f, ensure_ascii=False, indent=2)
            print(f"\n[+] 已写出 {args.json}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
