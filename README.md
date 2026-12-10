# delta-hawk

《三角洲行动》（Delta Force / Hawk Ops，PC 端）外部辅助工具。**纯只读、不注入、不修改游戏内存**，独立进程 + 独立 D3D11 覆盖窗口。

```
┌──────────────── delta-hawk.exe（用户态独立进程）───────────────┐
│                                                                │
│  Reader   ReadProcessMemory / 驱动 IOCTL / DMA（三通道可换）     │
│     │                                                          │
│  Engine   GWorld → PersistentLevel → Actors → Pawn/Camera/Bone  │
│     │                                                          │
│  Feature  ESP / Aimbot / Radar / Loot（纯计算，无副作用）        │
│     │                                                          │
│  Overlay  独立透明窗口 + ImGui（DWM 扩展帧 / streamproof）       │
└────────────────────────────────────────────────────────────────┘
        不注入 · 不写内存 · 不创建远程线程 · 不 Hook 游戏
```

## 功能

| 模块 | 内容 | 状态 |
|---|---|---|
| **ESP 方框** | 3D 包围盒投影，四角强调，遮挡区分颜色 | ✅ |
| **骨骼透视** | 14 个关键点连线（头/颈/胸/盆/双肩/肘/手/膝/脚） | ✅ |
| **信息文本** | 名字 / 距离 / 血量条 / 武器（字段可配） | ✅ |
| **雷达** | 以本地朝向为前的圆形雷达，含朝向指示 | ✅ |
| **屏幕外指示** | FOV 外目标的方向点 + 距离 | ✅ |
| **载具 / 物资** | 载具血量、物资与容器标记（烽火地带） | ✅ |
| **瞄准辅助** | FOV 筛选 → 骨骼目标 → 平滑 + 单帧上限 + 人类化抖动 | ✅ |
| **Streamproof** | `WDA_EXCLUDEFROMCAPTURE`，录制/截图不可见 | ✅ |
| **配置持久化** | 菜单改动写回 `config/config.ini` | ✅ |
| **偏移自动更新** | `tools/offsets_scan.py` 重新定位 GWorld/GNames/GObjects | ✅ |

功能取舍来自对 77 个公开仓库的调研（见 `docs/01-生态调研.md`）：受欢迎的是**信息完整度**（方框+骨骼+距离血量+物品/载具+雷达），不是"最强的自瞄"。

## 快速开始

### 依赖

- Windows 10/11 x64
- Visual Studio 2019+ 或 MinGW-w64
- CMake ≥ 3.20
- ImGui（构建时自动 FetchContent v1.90.9，或放进 `third_party/imgui`）
- Python 3.9+ 与 `pymem`（仅偏移工具需要）

### 构建

```bash
# Windows (MSVC)
cmake -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
# 产物: build/Release/delta-hawk.exe

# 交叉编译（Linux/macOS -> Windows）
sudo apt install mingw-w64        # macOS: brew install mingw-w64
./scripts/build_mingw.sh
```

### 运行

```bash
# 1) 先进训练场/对局（需要有 UWorld 实例）
# 2) 生成偏移
python tools/offsets_scan.py --process DeltaForceClient-Win64-Shipping.exe --out config/offsets.ini
# 3) 启动
./delta-hawk.exe --offsets config/offsets.ini --config config/config.ini
```

启动后：

- `Insert` 开关菜单
- `F1` 强制鼠标穿透
- 菜单隐藏时自动穿透，不干扰游戏操作
- 按住 `鼠标右键`（可改）触发瞄准辅助

## 读取通道

三角洲 PC 端由 ACE（Anti-Cheat Expert）内核驱动保护，`OpenProcess` 通常拿不到 `PROCESS_VM_READ`。程序启动时会用 `Process::Probe()` 验证通道（读 PE 头 `MZ` + `PE\0\0`），失败会明确提示。

三条通道，代码里可切换：

```cpp
// 1) 直接 RPM（仅未加保护/其它游戏可用）
proc.SetReaderKind(dh::ReaderKind::kUserRpm);

// 2) 驱动 IOCTL（推荐）
proc.ConfigureDriver("\\\\.\\DhReader", IOCTL_DH_READ, 0);

// 3) DMA 硬件
proc.SetDmaReader([](uint32_t pid, uint64_t addr, void* buf, size_t n) { ... });
```

驱动 IOCTL 请求布局固定在 `src/core/process.cpp::ReadViaDriver`（`{pid, size, address, data[]}`），驱动侧参考实现见 `docs/04-反检测与OPSEC.md` 第二节。**本项目不携带任何 `.sys` 文件。**

## 偏移更新

游戏每次更新都要重跑：

```bash
python tools/offsets_scan.py --process DeltaForceClient-Win64-Shipping.exe --verbose
```

脚本做的事：扫 `.data` 定位 `FNamePool` → 用 FName 验证 `TUObjectArray` → 遍历找 `UWorld` 实例 → 回扫全局指针得 `GWorld` → 从 Level 推导 `Actors` → 从 Character 推导 `RootComponent`/`PlayerState`/`Mesh`。

推不出来的部分（血量、队伍、骨骼索引）见 `docs/03-偏移获取手册.md` 的「人工兜底」。

辅助工具：

```bash
python tools/sdk_dump.py --classes                    # 所有类与实例数
python tools/sdk_dump.py --probe BP_PlayerCharacter_C # 字段探针：偏移 → 指向的类
```

## 目录结构

```
delta-hawk/
├── CMakeLists.txt
├── include/dh/
│   ├── math.h          # UE4 坐标系 / 旋转 / 投影（平台无关，可单测）
│   ├── config.h        # INI 解析 + Offsets + Settings
│   ├── process.h       # 进程 / 模块 / 三通道读取
│   ├── engine.h        # UE4 世界模型
│   ├── draw.h          # 绘制指令缓冲（与渲染后端解耦）
│   ├── features.h      # ESP / Aimbot 接口
│   └── overlay.h       # 覆盖窗口
├── src/
│   ├── core/           # math / config / process
│   ├── engine/         # UE4 遍历
│   ├── features/       # esp / aimbot
│   ├── overlay/        # d3d11 overlay + menu
│   └── main.cpp
├── tools/
│   ├── offsets_scan.py # 偏移自动扫描
│   └── sdk_dump.py     # 类统计 / 字段探针
├── config/
│   ├── offsets.example.ini  # 偏移模板（入库）
│   ├── offsets.ini     # 实际偏移（扫描器生成，不入库）
│   └── config.ini      # 运行时配置
├── tests/test_math.cpp # 24 条投影/数学断言
├── docs/
│   ├── 01-生态调研.md
│   ├── 02-技术分析与反作弊.md
│   ├── 03-偏移获取手册.md
│   └── 04-反检测与OPSEC.md
└── scripts/            # 构建脚本
```

## 自检

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build
ctest --test-dir build --output-on-failure     # 24 条数学断言
```

数学层（投影/旋转/包围盒）是唯一能在非 Windows 环境完整验证的部分，已覆盖：

- 正前方 → 屏幕中心
- 右/上边缘的解析解（含 90° 水平 FOV + 16:9 的垂直视锥计算）
- 背后目标剔除
- 偏航/俯仰旋转后的投影
- 行主序骨骼矩阵平移解析
- 角度归一化与平滑步进

## 已知限制

1. **可见性判断**：外部读不到引擎的射线检测结果，`Entity::visible` 目前恒为 true。真要实现需要读 `bLOS` 字段或在驱动层调引擎函数（代价大、风险高）。自瞄的 `visible_only` 因此形同虚设，实际靠 FOV + 平滑控制手感。
2. **血量/队伍偏移**：游戏自定义字段，脚本推不出来，必须按 `docs/03` 的手工流程校准。
3. **一帧延迟**：独立进程读取 + 独立 swapchain，比内部注入多 1~3 帧。对 ESP 无影响，对自瞄用平滑补偿。
4. **ACE 更新**：反作弊更新可能新增检测点（例如对 DMA 的总线特征、对覆盖窗口的合成器层检测）。本文档的缓解措施是"降低概率"而非"保证安全"。

## License

MIT，见 `LICENSE`。
