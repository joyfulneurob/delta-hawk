// SPDX-License-Identifier: MIT
// delta-hawk / include/dh/process.h
// 进程 / 模块 / 内存读取抽象。
// 设计要点：读取通道可替换（用户态 RPM / 驱动 IOCTL / DMA），上层不感知。
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace dh {

// 读取通道类型
enum class ReaderKind {
    kUserRpm,     // 直接 ReadProcessMemory（ACE 下通常被句柄剥离，仅作回退）
    kDriverIo,    // 通过加载好的驱动 IOCTL 读取（推荐）
    kDma,         // 外部 DMA 硬件
};

struct ModuleInfo {
    std::string name;
    uint64_t base = 0;
    uint64_t size = 0;
};

class Process {
public:
    Process() = default;
    ~Process();

    Process(const Process&) = delete;
    Process& operator=(const Process&) = delete;

    // 按候选进程名列表附加（大小写不敏感，自动挑选第一个命中的）
    bool AttachByName(const std::vector<std::string>& candidates);
    bool AttachByPid(uint32_t pid);
    void Detach();

    bool IsAttached() const { return attached_; }
    uint32_t Pid() const { return pid_; }
    const std::string& Name() const { return name_; }
    uint64_t BaseAddress() const { return base_; }   // 主模块基址
    uint64_t ModuleBase(const std::string& module) const;

    // 读取原始字节。所有上层读取都必须经过这里，方便统一换通道。
    bool ReadRaw(uint64_t address, void* buffer, size_t size) const;

    template <typename T>
    bool Read(uint64_t address, T& out) const {
        return ReadRaw(address, &out, sizeof(T));
    }

    // 读指针链：base -> [base+o1] -> [..+o2] -> ...
    uint64_t ReadChain(uint64_t base, const std::vector<uint64_t>& offsets) const;

    // 读 UE4 FString（UTF-16，带合法性校验）
    std::string ReadFString(uint64_t address, size_t maxChars = 64) const;

    // 读 TArray（UE4: {T* Data; int32 Num; int32 Max}）
    template <typename T>
    bool ReadTArray(uint64_t address, std::vector<T>& out, int maxCount = 4096) const {
        uint64_t data = 0;
        int32_t num = 0, max = 0;
        if (!Read<uint64_t>(address, data)) return false;
        if (!Read<int32_t>(address + 8, num)) return false;
        if (!Read<int32_t>(address + 12, max)) return false;
        if (num <= 0 || num > maxCount || data < 0x10000) return false;
        out.resize(static_cast<size_t>(num));
        return ReadRaw(data, out.data(), sizeof(T) * static_cast<size_t>(num));
    }

    // 探测：主动验证当前通道是否真能读（ACE 会将 ReadProcessMemory 变成 0 字节成功）
    bool Probe();

    // 读取通道设置
    void SetReaderKind(ReaderKind kind) { reader_ = kind; }
    ReaderKind GetReaderKind() const { return reader_; }

    // 驱动通道（用户自行加载驱动后填写设备名与 IOCTL 码）
    void ConfigureDriver(const std::string& devicePath, uint32_t ioctlRead, uint32_t ioctlBase);
    // DMA 通道（可选：自定义读写回调）
    using DmaReadFn = bool (*)(uint32_t pid, uint64_t address, void* buffer, size_t size);
    void SetDmaReader(DmaReadFn fn) { dmaRead_ = fn; }

private:
    bool OpenHandle(bool needRead);
    bool ReadViaDriver(uint64_t address, void* buffer, size_t size) const;

    uint32_t pid_ = 0;
    std::string name_;
    uint64_t base_ = 0;
    void* handle_ = nullptr;      // HANDLE，非 Windows 下为 nullptr
    bool attached_ = false;
    ReaderKind reader_ = ReaderKind::kUserRpm;
    DmaReadFn dmaRead_ = nullptr;

    std::string driverDevice_;
    uint32_t driverIoctlRead_ = 0;
    uint32_t driverIoctlBase_ = 0;
};

// 枚举所有进程名（调试/确认游戏进程名用）
// 注意：不要命名为 EnumProcesses —— psapi.h 有对象式宏 #define EnumProcesses K32EnumProcesses，
// 会把定义改名，而调用点（未 include psapi.h 的 TU）仍引用原名，导致链接期 undefined reference。
std::vector<std::pair<uint32_t, std::string>> ListProcesses();

}  // namespace dh
