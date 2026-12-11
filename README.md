# delta-hawk

[![build](https://github.com/joyfulneurob/delta-hawk/actions/workflows/build.yml/badge.svg)](https://github.com/joyfulneurob/delta-hawk/actions/workflows/build.yml)
[![license](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)
[![platform](https://img.shields.io/badge/platform-Windows%2010%2F11%20x64-lightgrey.svg)]()
[![mingw](https://img.shields.io/badge/mingw--w64-g%2B%2B%2016.2-brightgreen.svg)](docs/06-构建与验证记录.md)
[![c++](https://img.shields.io/badge/C%2B%2B-17-00599C.svg)]()
[![Telegram](https://img.shields.io/badge/Telegram-%E4%BA%A4%E6%B5%81%E7%BE%A4-26A5E4?style=flat-square&logo=telegram&logoColor=white)](https://t.me/jiaoliuqunsbl)

> ⚠️ **先读 [`DISCLAIMER.md`](DISCLAIMER.md)**：本项目是外部读取 + 图形编程的**技术研究样本**，只读、不注入、不写游戏内存、不含任何 `.sys`。禁止用于任何在线服务器。使用者自担全部后果。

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

三个入口，选一个：

```bash
# ① Windows + MSVC（推荐）
.\scripts\build_msvc.ps1
#   等价手动：
#   cmake -B build -G "Visual Studio 17 2022" -A x64
#   cmake --build build --config Release
#   产物: build\Release\delta-hawk.exe

# ② Linux/macOS 交叉编译出 Windows exe
brew install mingw-w64          # macOS
sudo apt install g++-mingw-w64-x86-64   # Debian/Ubuntu
./scripts/build_mingw.sh
#   产物: out/delta-hawk.exe（静态链接，无第三方 DLL 依赖）

# ③ 用 CMake 交叉工具链（等价于 ②）
cmake -B build-mingw -DCMAKE_TOOLCHAIN_FILE=scripts/toolchain-mingw64.cmake \
      -DCMAKE_BUILD_TYPE=Release
cmake --build build-mingw --parallel
```

**没有 Windows 机器？** 直接下 CI 产物：`Actions` → 最新 `build` → Artifacts → `delta-hawk-win64-mingw`（Ubuntu 交叉编译产出）或 `delta-hawk-win64-msvc`。

构建阶段的实际验证记录（15 个翻译单元、链接期踩的 3 个坑、导入表核对）见 [`docs/06-构建与验证记录.md`](docs/06-构建与验证记录.md)。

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
├── CMakeLists.txt              # MSVC / MinGW 双构建
├── README.md / LICENSE(MIT)
├── DISCLAIMER.md               # 用途边界与风险（先读这个）
├── SECURITY.md                 # 安全报告渠道 + 只读设计约定
├── CONTRIBUTING.md             # 提交规范 + 偏移校准贡献流程
├── CHANGELOG.md / CODE_OF_CONDUCT.md
├── .github/
│   ├── workflows/build.yml     # MSVC 构建 + mingw 交叉 + 数学测试 + Python 检查
│   ├── ISSUE_TEMPLATE/{bug_report,offset_update,feature_request}.md
│   └── PULL_REQUEST_TEMPLATE.md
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
│   ├── sdk_dump.py     # 类统计 / 字段探针
│   └── requirements.txt # 只有 pymem
├── config/
│   ├── offsets.example.ini  # 偏移模板（入库）
│   ├── offsets.ini     # 实际偏移（扫描器生成，不入库）
│   └── config.ini      # 运行时配置
├── tests/test_math.cpp # 24 条投影/数学断言
├── docs/
│   ├── README.md               # 文档索引（按"我要干什么"排）
│   ├── 01-生态调研.md
│   ├── 02-技术分析与反作弊.md
│   ├── 03-偏移获取手册.md
│   ├── 04-反检测与OPSEC.md
│   ├── 05-快速上手.md          # clone → 第一个方框
│   └── 06-构建与验证记录.md    # 真实构建日志与验证边界
├── resources/
│   ├── delta-hawk.rc         # 资源脚本（manifest + 版本信息）
│   └── delta-hawk.manifest   # DPI 感知 PerMonitorV2 + 兼容性声明
└── scripts/
    ├── build_msvc.ps1          # Windows 一键构建
    ├── build_mingw.sh          # 交叉编译（含依赖核对）
    ├── toolchain-mingw64.cmake # CMake 交叉工具链
    ├── verify_on_windows.ps1   # Windows 一键四步验证
    └── check_readonly.sh       # 只读约定自检
```

## 自检

```bash
# 数学层（任何平台）
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target test_math
ctest --test-dir build --output-on-failure     # 1/1 passed，24 条断言

# 只读约定（提交 PR 前必跑）
./scripts/check_readonly.sh
# → 无 WriteProcessMemory / VirtualAllocEx / CreateRemoteThread / socket / WinINet

# Windows 侧能不能编（macOS/Linux 上用交叉编译器）
./scripts/build_mingw.sh
# → PE32+ executable (console) x86-64 + 无第三方 DLL 依赖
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

## 验证状态

诚实分档，不把"编译过"说成"能跑"：

| 层面 | 状态 | 证据 |
|---|---|---|
| 数学/投影正确性 | ✅ 已验证 | `test_math` 24 条断言 + `ctest` 1/1 passed |
| Windows 侧可编译 | ✅ 已验证 | mingw-w64 g++ 16.2：15/15 翻译单元通过（[`docs/06`](docs/06-构建与验证记录.md)） |
| Windows 侧可链接 | ✅ 已验证 | 链接产出 `PE32+ executable (console) x86-64`，PE 头 6.1 / NX+ASLR，无第三方 DLL 依赖 |
| 只读约定 | ✅ 已验证 | `scripts/check_readonly.sh` 通过（无写内存/注入/网络调用） |
| 程序能起窗、能画 | ⚠️ 未验证 | 需 Windows + D3D11 环境执行产物；`scripts/verify_on_windows.ps1` 第 2 步可自动判定 |
| 能 attach 游戏读到内存 | ⚠️ 未验证 | 需真实游戏进程 + 可用读取通道（ACE 会拦 RPM）；`verify_on_windows.ps1` 第 3 步用 notepad 做分界判定 |
| ESP 贴合 / 骨骼 / 自瞄手感 | ⚠️ 未验证 | 需与当前游戏 build 匹配的偏移 + 游戏内实测 |

**为什么后三行不能打勾**：交叉编译只证明"能生成合法 PE"，不证明运行时行为。它依赖三个外部条件——Windows 执行环境、游戏客户端与可用读取通道、匹配当前版本的游戏偏移表——都不在本仓库控制范围内。

最快的自证路径（给有条件的人）：

```powershell
.\scripts\verify_on_windows.ps1
```

四步自动判定：PE 头 → 起窗口（D3D11+DWM+ImGui）→ 附加 notepad 读 `MZ`（关键分界点）→ 游戏侧现状。
第 3 步过了就说明"构建 + 权限"都没问题；此时游戏仍读不到，结论就是 ACE 拦截，与代码无关。

## Roadmap

按"收益 / 成本"排，不按新旧排。

### 0.9.x（当前，稳定性）

- [x] 15/15 翻译单元在 mingw 下编译 + 链接出 PE32+
- [x] 静态链接，消除 `libwinpthread-1.dll` 依赖
- [x] 只读约定自动自检
- [ ] `ReadBones` 改为单次整块读取（当前 14 次 RPM/角色/帧）
- [ ] actor 分类加类指针缓存（当前每帧对 1000+ actor 重复解 FName）
- [ ] 21:9 / 32:9 超宽屏投影测试用例

### 0.10（可用性）

- [ ] 血量/队伍字段半自动校准（`sdk_dump.py` 加批量探针打分）
- [ ] 偏移表版本化管理（`offsets/<build>.ini` + 启动时按客户端版本自动选）
- [ ] 配置热重载（菜单改动不必重启）
- [ ] 日志分级与落盘开关（默认不落盘）

### 1.0（工程完备）

- [ ] 读取通道抽象出插件接口（RPM / 驱动 / DMA 各自独立编译单元）
- [ ] 覆盖层支持多显示器与 DPI 缩放的显式处理（当前用 `GetSystemMetrics` 取主屏）
- [ ] 单元测试扩展到 config 解析（INI 边界、缺键默认值）
- [ ] 文档补齐：骨骼索引随角色变化的对照表

### 不做

- 注入、写内存、Hook 游戏进程（违反只读约定）
- 内置驱动二进制、签名伪造
- 自动更新下载、壳、混淆（可审计性优先）
- 任何形式的"一键成品包"

## 文档

完整索引见 [`docs/README.md`](docs/README.md)。最常用的四份：

| 文档 | 什么时候看 |
|---|---|
| [`docs/05-快速上手.md`](docs/05-快速上手.md) | 第一次跑，含 8 个真实踩坑点 |
| [`docs/06-构建与验证记录.md`](docs/06-构建与验证记录.md) | 编译失败 / 想知道验证到哪一步 |
| [`docs/03-偏移获取手册.md`](docs/03-偏移获取手册.md) | 游戏更新后偏移失效 |
| [`docs/02-技术分析与反作弊.md`](docs/02-技术分析与反作弊.md) | 理解 UE4 遍历链路与检测面 |

## 交流群

**Telegram 交流群：[https://t.me/jiaoliuqunsbl](https://t.me/jiaoliuqunsbl)** —— 偏移失效、编译报错、配置调参、功能建议，都在群里聊；比开 issue 快。

## License

MIT，见 [`LICENSE`](LICENSE)。

使用时请遵守 [`DISCLAIMER.md`](DISCLAIMER.md)：本项目仅用于单机/私服/自建靶场与反作弊研究，禁止用于任何在线服务器。"Delta Force"、"三角洲行动" 等商标归其权利人所有，本项目与其无任何关联。
