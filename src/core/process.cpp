// SPDX-License-Identifier: MIT
// delta-hawk / src/core/process.cpp
// 进程附加与内存读取。Windows 走 Win32 API，其它平台编译为 stub（便于本地静态验证）。
#include "dh/process.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

#ifdef _WIN32
#include <windows.h>
#include <tlhelp32.h>
#include <psapi.h>
#ifdef _MSC_VER
#pragma comment(lib, "psapi.lib")   // MSVC 自动链接；MinGW 走 CMake 的 target_link_libraries
#endif
#endif

namespace dh {
namespace {

std::string ToLower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool IsReadableAddress(uint64_t a) { return a > 0x10000 && a < 0x00007FFFFFFFFFFFULL; }

}  // namespace

Process::~Process() { Detach(); }

std::vector<std::pair<uint32_t, std::string>> ListProcesses() {
    std::vector<std::pair<uint32_t, std::string>> out;
#ifdef _WIN32
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return out;
    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    if (Process32FirstW(snap, &pe)) {
        do {
            char name[MAX_PATH * 2]{};
            WideCharToMultiByte(CP_UTF8, 0, pe.szExeFile, -1, name, sizeof(name), nullptr, nullptr);
            out.emplace_back(static_cast<uint32_t>(pe.th32ProcessID), name);
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
#else
    // 非 Windows：尽力而为地读 /proc（Linux）/ 直接返回空（macOS 用 ps 太慢，略）
    (void)out;
#endif
    return out;
}

bool Process::AttachByName(const std::vector<std::string>& candidates) {
    const auto procs = ListProcesses();
    for (const auto& cand : candidates) {
        const std::string want = ToLower(cand);
        for (const auto& [pid, name] : procs) {
            if (ToLower(name) == want) {
                if (AttachByPid(pid)) {
                    name_ = name;
                    return true;
                }
            }
        }
    }
    return false;
}

bool Process::AttachByPid(uint32_t pid) {
    Detach();
    pid_ = pid;

#ifdef _WIN32
    // 1) 先试带读权限；ACE 会把 PROCESS_VM_READ 剥掉，这里可能失败
    if (OpenHandle(true)) {
        reader_ = ReaderKind::kUserRpm;
    } else if (OpenHandle(false)) {
        // 2) 只能拿到 QUERY 权限 -> 必须换驱动/DMA 通道
        reader_ = ReaderKind::kDriverIo;
    } else {
        pid_ = 0;
        return false;
    }
#endif

    // 主模块基址
    const auto modules = [&]() {
        std::vector<ModuleInfo> list;
#ifdef _WIN32
        HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid_);
        if (snap != INVALID_HANDLE_VALUE) {
            MODULEENTRY32W me{};
            me.dwSize = sizeof(me);
            if (Module32FirstW(snap, &me)) {
                do {
                    char name[MAX_PATH * 2]{};
                    WideCharToMultiByte(CP_UTF8, 0, me.szModule, -1, name, sizeof(name), nullptr,
                                        nullptr);
                    list.push_back({name, reinterpret_cast<uint64_t>(me.modBaseAddr), me.modBaseSize});
                } while (Module32NextW(snap, &me));
            }
            CloseHandle(snap);
        }
#endif
        return list;
    }();

    if (!modules.empty()) {
        base_ = modules.front().base;
    }

    attached_ = true;
    return true;
}

void Process::Detach() {
#ifdef _WIN32
    if (handle_) {
        CloseHandle(reinterpret_cast<HANDLE>(handle_));
    }
#endif
    handle_ = nullptr;
    attached_ = false;
    pid_ = 0;
    base_ = 0;
}

bool Process::OpenHandle(bool needRead) {
#ifdef _WIN32
    DWORD access = PROCESS_QUERY_INFORMATION | PROCESS_QUERY_LIMITED_INFORMATION;
    if (needRead) access |= PROCESS_VM_READ;
    HANDLE h = OpenProcess(access, FALSE, pid_);
    if (!h) return false;
    handle_ = h;
    return true;
#else
    (void)needRead;
    return false;
#endif
}

uint64_t Process::ModuleBase(const std::string& module) const {
#ifdef _WIN32
    if (!attached_) return 0;
    const std::string want = ToLower(module);
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid_);
    if (snap == INVALID_HANDLE_VALUE) return 0;
    MODULEENTRY32W me{};
    me.dwSize = sizeof(me);
    uint64_t found = 0;
    if (Module32FirstW(snap, &me)) {
        do {
            char name[MAX_PATH * 2]{};
            WideCharToMultiByte(CP_UTF8, 0, me.szModule, -1, name, sizeof(name), nullptr, nullptr);
            if (ToLower(name) == want) {
                found = reinterpret_cast<uint64_t>(me.modBaseAddr);
                break;
            }
        } while (Module32NextW(snap, &me));
    }
    CloseHandle(snap);
    return found;
#else
    (void)module;
    return 0;
#endif
}

void Process::ConfigureDriver(const std::string& devicePath, uint32_t ioctlRead,
                              uint32_t ioctlBase) {
    driverDevice_ = devicePath;
    driverIoctlRead_ = ioctlRead;
    driverIoctlBase_ = ioctlBase;
    reader_ = ReaderKind::kDriverIo;
}

bool Process::ReadViaDriver(uint64_t address, void* buffer, size_t size) const {
    // 驱动 IOCTL 协议（与 tools/driver/README.md 中的参考驱动一致）：
    //   struct { uint32 pid; uint64 address; uint32 size; uint8 data[...]; }
    // 设备由用户自行加载的驱动创建，本程序不携带任何 .sys。
    if (driverDevice_.empty() || size > 0x1000) return false;
#ifdef _WIN32
    HANDLE dev = CreateFileA(driverDevice_.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                             OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (dev == INVALID_HANDLE_VALUE) return false;

    struct Request {
        uint32_t pid;
        uint32_t size;
        uint64_t address;
        uint8_t data[0x1000];
    } req{};
    req.pid = pid_;
    req.size = static_cast<uint32_t>(size);
    req.address = address;

    DWORD returned = 0;
    const BOOL ok = DeviceIoControl(dev, driverIoctlRead_, &req, sizeof(req), &req, sizeof(req),
                                    &returned, nullptr);
    if (ok) std::memcpy(buffer, req.data, size);
    CloseHandle(dev);
    return ok != 0;
#else
    (void)address;
    (void)buffer;
    return false;
#endif
}

bool Process::ReadRaw(uint64_t address, void* buffer, size_t size) const {
    if (!attached_ || !IsReadableAddress(address) || size == 0 || size > 0x1000 * 64) return false;

    switch (reader_) {
        case ReaderKind::kDma:
            return dmaRead_ ? dmaRead_(pid_, address, buffer, size) : false;
        case ReaderKind::kDriverIo:
            return ReadViaDriver(address, buffer, size);
        case ReaderKind::kUserRpm:
        default:
            break;
    }

#ifdef _WIN32
    SIZE_T read = 0;
    const BOOL ok = ReadProcessMemory(reinterpret_cast<HANDLE>(handle_),
                                      reinterpret_cast<LPCVOID>(address), buffer, size, &read);
    return ok && read == size;
#else
    return false;
#endif
}

uint64_t Process::ReadChain(uint64_t base, const std::vector<uint64_t>& offsets) const {
    uint64_t addr = base;
    for (size_t i = 0; i < offsets.size(); ++i) {
        uint64_t next = 0;
        if (!Read<uint64_t>(addr + offsets[i], next)) return 0;
        addr = next;
    }
    return addr;
}

std::string Process::ReadFString(uint64_t address, size_t maxChars) const {
    // UE4 FString: { TCHAR* Data; int32 ArrayNum; int32 ArrayMax; }
    uint64_t data = 0;
    int32_t num = 0;
    if (!Read<uint64_t>(address, data)) return {};
    if (!Read<int32_t>(address + 8, num)) return {};
    if (!data || num <= 0 || static_cast<size_t>(num) > maxChars * 4) return {};

    std::vector<char16_t> buf(static_cast<size_t>(num) + 1);
    if (!ReadRaw(data, buf.data(), sizeof(char16_t) * static_cast<size_t>(num))) return {};
    buf[static_cast<size_t>(num)] = u'\0';

    // UTF-16 -> UTF-8
    std::string out;
    out.reserve(static_cast<size_t>(num));
    for (size_t i = 0; i < static_cast<size_t>(num); ++i) {
        const char16_t c = buf[i];
        if (c == 0) break;
        if (c < 0x80) {
            out.push_back(static_cast<char>(c));
        } else if (c < 0x800) {
            out.push_back(static_cast<char>(0xC0 | (c >> 6)));
            out.push_back(static_cast<char>(0x80 | (c & 0x3F)));
        } else {
            out.push_back(static_cast<char>(0xE0 | (c >> 12)));
            out.push_back(static_cast<char>(0x80 | ((c >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (c & 0x3F)));
        }
    }
    return out;
}

bool Process::Probe() {
    if (!attached_) return false;

    // 读 PE 头验证通道真的可用：ACE 会让 ReadProcessMemory "成功但读到 0 字节"。
    const uint64_t base = base_ ? base_ : ModuleBase(name_);
    if (!base) return false;

    uint16_t mz = 0;
    if (!ReadRaw(base, &mz, sizeof(mz))) return false;
    if (mz != 0x5A4D) {  // 'MZ'
        std::printf("[reader] 探测失败：MZ 头不符（0x%04X），通道可能被拦截\n", mz);
        return false;
    }

    uint32_t peOffset = 0;
    if (!Read<uint32_t>(base + 0x3C, peOffset)) return false;
    if (peOffset == 0 || peOffset > 0x1000) return false;

    uint32_t peSig = 0;
    if (!Read<uint32_t>(base + peOffset, peSig)) return false;
    return peSig == 0x00004550;  // 'PE\0\0'
}

}  // namespace dh
