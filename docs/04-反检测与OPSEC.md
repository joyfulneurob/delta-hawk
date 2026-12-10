# 反检测与 OPSEC

本文按"被检测 → 为什么会中 → 怎么缓解"组织，目标是**降低被判定为作弊的概率**，而不是"绝对安全"。ACE 是内核态方案，任何用户态结论都只能是概率性的。

## 一、ACE 的检测面与我们的暴露点

| 检测面 | 机制 | 我们的暴露点 | 缓解 |
|---|---|---|---|
| 进程句柄 | `ObRegisterCallbacks` 剥离 `PROCESS_VM_READ` | 裸 `OpenProcess` 直接读会失败（这是第一道坎） | 驱动通道 / DMA，见第二节 |
| 驱动加载 | 签名校验 + 已知脆弱驱动（BYOVD）黑名单 | 自带 `.sys` 一定会被识别 | **本项目不携带任何驱动**，由用户自备 |
| 窗口特征 | 枚举顶层窗口，匹配类名/标题/样式 | Overlay 窗口 | 类名随机（`DH_%04X%04X`）、`WS_EX_TOOLWINDOW` 不进 Alt-Tab、标题为空 |
| 截图识别 | 抓屏后做透视图案检测（方框/文字） | Overlay 被录进画面 | `SetWindowDisplayAffinity(WDA_EXCLUDEFROMCAPTURE)`，菜单里可开关 |
| 输入行为 | 鼠标位移加速度分布、RawInput 与系统光标不一致 | 自瞄的 `SendInput` | 平滑 + 单帧角度上限 + 正弦抖动；不要固定 FOV |
| 内存写入 | `PROCESS_VM_WRITE` 额外回调 + 代码段 CRC | 我们完全不写 | 保持只读，永不实现"改血量/改坐标" |
| 模块完整性 | 游戏主模块代码段哈希 | 我们不注入 | 不注入即规避 |
| 行为回溯 | 命中率、爆头率、视野外反应时间、压枪曲线 | 功能使用强度 | 节奏控制，见第四节 |

**结论**：把风险从"技术检测"转移到"行为检测"是唯一可控的方向。技术上纯读 + 独立窗口已经是最小暴露面，剩下的全靠使用节奏。

## 二、读取通道（第一道坎）

三角洲 PC 端 ACE 加载后会注册进程对象回调，把 `PROCESS_VM_READ` 从 DesiredAccess 里摘掉。表现：`OpenProcess` 返回有效句柄，`ReadProcessMemory` 返回 `TRUE` 但读到全 0 或 `ERROR_PARTIAL_COPY`。

`Process::Probe()` 就是专门验证这件事的：读 PE 头 `MZ` + `PE\0\0`，两个都对才算通道可用。

### 方案 A：驱动附加读取（本项目默认接口）

流程：用户态进程发 IOCTL → 驱动 `PsLookupProcessByProcessId` 拿 EPROCESS → `KeStackAttachProcess` 切到目标地址空间 → 直接读 → 恢复。

```c
// 驱动侧核心（用户自备，本项目不提供 .sys）
NTSTATUS ReadProcessMemory(HANDLE pid, PVOID address, PVOID buffer, SIZE_T size) {
    PEPROCESS process = NULL;
    if (!NT_SUCCESS(PsLookupProcessByProcessId(pid, &process))) return STATUS_NOT_FOUND;

    KAPC_STATE apc;
    KeStackAttachProcess(process, &apc);
    __try {
        ProbeForRead(address, size, 1);
        RtlCopyMemory(buffer, address, size);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        KeUnstackDetachProcess(&apc);
        ObDereferenceObject(process);
        return STATUS_ACCESS_VIOLATION;
    }
    KeUnstackDetachProcess(&apc);
    ObDereferenceObject(process);
    return STATUS_SUCCESS;
}
```

对接本项目的配置：

```cpp
proc.ConfigureDriver("\\\\.\\DhReader", IOCTL_DH_READ /*0x222000*/, 0);
```

请求结构在 `src/core/process.cpp::ReadViaDriver` 中固定为 `{pid, size, address, data[0x1000]}`，驱动按此布局解析即可。

风险：驱动必须有有效签名；用来加载它的"加载器"如果本身在黑名单里，会被识别。这是整条链上最脆的一环，也是市面上"卡密版"卖高价的真正原因。

### 方案 B：DMA（最安全，成本最高）

PCIe 抓取卡（如 Raptor / LeetDMA）旁路读物理内存，**不产生任何进程句柄**，ACE 无从感知。代价是需要第二台机器 + 硬件。

接口已预留：

```cpp
proc.SetDmaReader([](uint32_t pid, uint64_t addr, void* buf, size_t size) -> bool {
    return dma_read(pid, addr, buf, size);   // 接你的 DMA SDK
});
proc.SetReaderKind(ReaderKind::kDma);
```

DMA 方案下还要注意：不要在游戏机器上运行任何读取进程，UI 建议放第二台机（或用 KVM 画面叠加），否则"无句柄但有进程"本身也是异常。

### 方案 C：不推荐的做法

| 做法 | 问题 |
|---|---|
| 手映射 DLL 进游戏进程 | 模块扫描 + 线程枚举 + 页属性（无 backing file 的 MEM_PRIVATE 可执行页）三连必中 |
| Hook `Present` | 同上，且 Hook 会改代码段 → CRC 校验 |
| 用已知脆弱驱动（如 `iqvw64e.sys`）加载 | 驱动黑名单会直接命中 |
| 改游戏内存（血量/坐标） | 服务端权威校验 + `PROCESS_VM_WRITE` 回调，双重暴露 |

## 三、窗口与画面

已实现（`src/overlay/d3d11_overlay.cpp`）：

1. **类名随机化**：每次运行 `DH_xxxxYYYY`，避免固定特征
2. **`WS_EX_TOOLWINDOW`**：不出现在 Alt-Tab、任务栏
3. **`WS_EX_TRANSPARENT`**：菜单隐藏时鼠标穿透，玩家操作不受影响（也避免"有个隐形窗口在吃点击"的异常）
4. **streamproof**：`WDA_EXCLUDEFROMCAPTURE (0x11)`，OBS/Discord/游戏内截图都拍不到；旧系统回退 `WDA_MONITOR`
5. **不落 `imgui.ini`**：`io.IniFilename = nullptr`，减少磁盘痕迹

未实现但值得做的：

- 窗口创建前用 `SetProcessMitigationPolicy` 关闭一些非常规行为（可选）
- Overlay 进程名不叫 `delta-hawk.exe`，改名成常见的系统进程名（发布时用 `-o` 重命名）
- 不注册全局热键（`RegisterHotKey` 会在系统层留痕），本项目用 `GetAsyncKeyState` 轮询

## 四、行为层（决定会不会被封）

技术检测决定"能不能被抓到现行"，行为检测决定"事后回溯会不会被判"。

| 行为特征 | 风险 | 建议 |
|---|---|---|
| 局局开、全天开 | 极高。回溯样本足够多，统计显著性必然命中 | 一天 2~3 局，间隔开 |
| 固定 FOV 圈 + 固定平滑 | 高。自瞄轨迹的"收敛曲线"高度规律 | 每次启动随机化 FOV ±15%、平滑 ±20% |
| 爆头率 > 60% | 极高。正常玩家 20~35% | 瞄准部位混用（胸/头 3:1），不要锁头 |
| 视野外 0.1s 内转身 | 极高。人类反应 200ms+ | 目标必须在屏幕内 300ms 以上才允许吸附 |
| 压枪曲线完美 | 高。No Recoil 的弹道是水平直线 | 保留 10~20% 后坐力 |
| 只杀不搜（烽火地带） | 中。物资 ESP 会让人跳过搜索流程 | 正常搜物资，物资 ESP 只用于"确认房间有没有人" |
| 连续多局 KD 异常 | 中 | 主动送几局，别刷数据 |

菜单里已有 `aimSmoothing` / `aimMaxStep` / `aimJitter` 三个参数就是给这件事用的。默认值（6.0 / 6.0 / 0.35）是保守侧，不要为了"手感"调到 1.0。

## 五、更新与发布

1. **每次游戏更新后**：先跑 `tools/offsets_scan.py`，只用方框验证 3 局，再开自瞄
2. **不要发布预编译 exe 到公开仓库**：会被直接特征化；只发源码 + 构建脚本
3. **不要在 README 里写具体偏移值**：偏移是活的，写死会误导用户，也会成为检测特征
4. **配置分离**：`config/offsets.ini` 不进 git（`.gitignore` 已排除），每个用户本地生成
