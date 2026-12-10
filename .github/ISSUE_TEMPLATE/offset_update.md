---
name: 偏移更新
about: 游戏版本更新后偏移失效，提交新的偏移值（最常见的 PR 类型，建议直接开 PR）
title: "[offset] <游戏 build 号> 偏移适配"
labels: ["offset"]
assignees: ""
---

## 版本信息

| 项 | 值 |
|---|---|
| 游戏 build | <!-- 客户端版本号，右下角 / version.txt --> |
| 平台 | <!-- Steam / WeGame / Epic --> |
| 更新日期 | <!-- 2026-03-xx --> |
| 上一份可用偏移对应 build | <!-- 从哪个版本升级过来 --> |

## 扫描器输出

```bash
python tools/offsets_scan.py --process DeltaForceClient-Win64-Shipping.exe --verbose
```

```
（贴完整输出，特别是 [*] GWorld / GNames / GObjects 的定位过程与最终值）
```

## 变化的偏移

| 键 | 旧值 | 新值 | 是否验证 |
|---|---|---|---|
| `gworld` | `0x0` | `0x0` | ✅ / ⬜ |
| `gnames` | | | |
| `gobjects` | | | |
| `persistentLevel` | | | |
| `actors` | | | |
| `rootComponent` | | | |
| `boneArray` | | | |
| （其它） | | | |

## 实测

- [ ] ESP 方框贴合目标（不是偏左/偏上）
- [ ] 骨骼连线不歪（head→neck→pelvis 顺序正确）
- [ ] 距离数值与游戏内标尺一致（±5m 内）
- [ ] 血量为 0~100 且随受伤下降（若校准过）
- [ ] 队伍判定正确（队友不画敌人色）

**截图**：（可打码，只要能看出方框贴合度）

## 推不出的字段

<!-- 扫描器只能定位全局指针链。血量/队伍/骨骼索引必须手工校准，
     请按 docs/03-偏移获取手册.md 的 sdk_dump.py --probe 流程，
     并列出你试过但失败的候选偏移（避免下一个人重复踩） -->

| 字段 | 试过的偏移 | 结果 |
|---|---|---|
| 血量 | `0x2A8` | 读到的是弹药数 |
| | | |

## 配置

<!-- 附上能用的 offsets 片段（不要贴整份含本地路径的 config） -->

```ini
[core]
gworld  = 0x0
gnames  = 0x0
gobjects= 0x0
```
