# 更新日志 / Changelog

格式遵循 [Keep a Changelog](https://keepachangelog.com/zh-CN/1.1.0/)，
版本号遵循 [语义化版本](https://semver.org/lang/zh-CN/)。

本项目处于 `0.x`，**API 与配置键可能在小版本间变化**，升级前请看「变更」段落。

## [Unreleased]

### 计划中

- `engine.cpp::ReadBones` 改为单次整块读取（当前 14 次 RPM/角色/帧）
- actor 分类加类指针缓存（当前每帧对 1000+ actor 重复解 FName）
- 血量/队伍字段的半自动校准脚本
- 21:9 / 32:9 超宽屏投影测试用例

## [0.9.2] - 2026-12-11

首个**公开 GitHub 开源版本**的收尾整理（代码与 0.9.1 一致，只动仓库外观与入口）。

### 变更

- **README**：删掉会显示 `build: failing` 的 Actions 徽章（本仓库暂不启用 CI），换成 Releases 版本徽章；"没有 Windows 机器"的下载指引从 Actions Artifacts 改为 Releases 里的预编译 exe。
- **README / Issue 模板**：`github.com/OWNER/delta-hawk` 占位符替换为实际仓库地址 `github.com/joyfulneurob/delta-hawk`。
- **README**：新增「交流群」段落 —— Telegram [https://t.me/jiaoliuqunsbl](https://t.me/jiaoliuqunsbl)，偏移失效 / 编译报错 / 配置调参都走群里。
- 仓库结构说明里移除 `workflows/build.yml` 条目（CI 工作流文件保留在本地，未随本次公开推送）。

## [0.9.1] - 2026-12-10

本轮是**开源发布前的工程收敛**：把"能编"这件事从"人工审阅认为能编"变成"交叉编译器实际链接出 PE32+"。

### 修复

- **`CMakeLists.txt`**：`enable_testing()` 原来写在 `add_test()` 之后，导致 `ctest` 不注册用例。已前移。
- **`d3d11_overlay.cpp`**：`__uuidof(ID3D11Texture2D)` 是 MSVC 扩展，MinGW 下编译失败。改用 `IID_ID3D11Texture2D` 常量。
- **`d3d11_overlay.cpp`**：`swprintf` 缺 `<cwchar>`，MSVC 靠间接包含蒙过去，GCC 直接报错。已补。
- **`main.cpp`**：非 Windows 分支引用了未定义的 `VK_F1`（`windows.h` 才有）。已加 `#ifndef VK_F1` 兜底。
- **`process.cpp` / `d3d11_overlay.cpp`**：`#pragma comment(lib, ...)` 是 MSVC 专有，MinGW 下产生 `-Wunknown-pragmas`。已用 `#ifdef _MSC_VER` 包裹，链接库改由 CMake `target_link_libraries` 管理。
- **`process.h` / `process.cpp` / `main.cpp`**：`EnumProcesses()` 与 `psapi.h` 的对象式宏 `#define EnumProcesses K32EnumProcesses` 冲突——定义被改名，而调用方（未 include `psapi.h` 的 TU）仍引用原名，链接期 `undefined reference`。重命名为 `ListProcesses()`。
- **`d3d11_overlay.cpp`**：`Overlay::Create()` 的 `title` 参数未使用（`-Wunused-parameter`），窗口标题硬编码为空串。改为 UTF-8 → UTF-16 转换后传给 `CreateWindowExW`。
- **`scripts/build_mingw.sh`**：原脚本带 `-municode`，但入口是 `char** main()`，MinGW 会去找 `wmain`/`wWinMain` 从而链接失败。已移除；同时补齐 `-ldxguid`（`IID_ID3D11Texture2D` 等 GUID 在 `libdxguid.a`）、`-ld3dcompiler`（ImGui 的 DX11 后端需要 `D3DCompile`）、`-static -lwinpthread`（否则产物依赖 `libwinpthread-1.dll`，用户机器上会直接启动失败）。

### 新增

- `DISCLAIMER.md` / `SECURITY.md` / `CONTRIBUTING.md` / `CODE_OF_CONDUCT.md`
- `CHANGELOG.md`（本文件）
- `.github/ISSUE_TEMPLATE/{bug_report,offset_update,feature_request}.md` 与 `config.yml`
- `.github/PULL_REQUEST_TEMPLATE.md`
- `docs/README.md`（文档索引）、`docs/05-快速上手.md`、`docs/06-构建与验证记录.md`
- `tools/requirements.txt`
- `scripts/build_msvc.ps1`（Windows 一键构建）
- `scripts/toolchain-mingw64.cmake`（CMake 交叉编译工具链文件）
- `scripts/check_readonly.sh`（只读约定自检）
- CI 增加 `mingw-cross` job：Ubuntu 上交叉编译出 `delta-hawk.exe` 并上传 artifact，无需 Windows 即可拿到可执行产物

### 验证

```
x86_64-w64-mingw32-g++ 16.2.0 / mingw-w64 14.0.0
15 个 TU 编译通过 → 链接产出 out/delta-hawk.exe
file: PE32+ executable (console) x86-64, for MS Windows
PE 头: Subsystem=6.1 CUI, NX_COMPAT|DYNAMIC_BASE|HIGH_ENTROPY_VA
导入表: d3d11.dll / dwmapi.dll / D3DCOMPILER_47.dll / KERNEL32 / USER32 / GDI32
无 libwinpthread-1.dll 依赖（已静态链接）
ctest: 1/1 passed（24 条数学断言）
check_readonly.sh: 通过（无写内存 / 注入 / 网络调用）
```

### 新增（补充）

- `scripts/verify_on_windows.ps1`：Windows 端一键四步验证（PE 头 → 起窗口 → 附加 notepad 读 MZ → 游戏侧现状），把"代码问题"与"ACE 拦截"分开
- `--reader rpm|driver|dma` CLI 参数 + `config [core] reader=` 键；**默认改为 `rpm`**（原硬编码 `driver`，新用户无驱动时连 `Probe` 都走不到，无法区分"缺驱动"与"代码错"）
- PE 子系统版本显式指定为 6.1（mingw 默认 5.2，与实际用到的 Win10 API 不符）
- `resources/delta-hawk.manifest` + `delta-hawk.rc`：嵌入 PE 资源节的 DPI 感知清单（PerMonitorV2）与版本信息
- `main.cpp::EnableDpiAwareness()`：三级回退（`SetProcessDpiAwarenessContext` → `SetProcessDpiAwareness` → `SetProcessDPIAware`），全部 `GetProcAddress` 动态取

### 修复（补充）

- **高 DPI 下覆盖层尺寸错误**：进程未声明 DPI 感知时，150%/200% 缩放下 `GetSystemMetrics(SM_CXSCREEN)` 返回逻辑像素（如 1280×720 而不是 1920×1080），覆盖窗口建得比屏幕小，ESP 只画在左上角且整体偏移。manifest + 启动时动态设置双保险。
- `.rsrc` 节此前不存在（无版本信息、无 manifest），资源管理器里看不到版本，也无法被系统识别 DPI 声明

## [0.9.0] - 2026-12-10

首个可构建版本。

### 新增

- `Reader → Engine → Feature → Overlay` 四层架构，上层不感知读取通道
- 三通道读取：`ReadProcessMemory` / 自建驱动 IOCTL（`{pid,size,address,data[]}` 固定布局）/ DMA 回调
- `Process::Probe()`：读 PE 头 `MZ(0x5A4D)` + `PE\0\0(0x00004550)` 双校验，识别"RPM 返回成功但读 0 字节"的假成功
- UE4 世界遍历：`GWorld → PersistentLevel → Actors → Pawn/Camera/Bone`
- ESP：方框（四角强调）、14 点骨骼、名字/距离/血量条、雷达（本地朝向为前）、屏幕外方向指示、载具与物资标记
- 自瞄：FOV 筛选 → 骨骼目标 → 三维约束（平滑滤波 + 单帧像素上限 + 正弦抖动）
- Overlay：独立 D3D11 透明窗口，`DwmExtendFrameIntoClientArea` 透明、`WS_EX_TRANSPARENT` 穿透、`WDA_EXCLUDEFROMCAPTURE` streamproof、随机窗口类名、不落 `imgui.ini`
- 偏移全外置：40+ 偏移在 `config/offsets.ini`，游戏更新不重编译
- `tools/offsets_scan.py`：`.data` 扫 FNamePool → 验证 TUObjectArray → 找 UWorld → 回扫 GWorld → 推导 Level/Actors/RootComponent
- `tools/sdk_dump.py`：类统计 + 字段探针（`--probe <Class>`）
- `tests/test_math.cpp`：24 条投影/旋转/包围盒断言
- `docs/01~04`：生态调研、技术分析与反作弊、偏移获取手册、反检测与 OPSEC

### 已知限制

- `Entity::visible` 恒 `true`（外部读不到引擎 LineTrace 结果），`visible_only` 不生效
- 血量/队伍字段需手工校准
- 独立进程方案比注入多 1~3 帧延迟
