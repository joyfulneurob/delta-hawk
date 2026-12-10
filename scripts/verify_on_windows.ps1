# SPDX-License-Identifier: MIT
# delta-hawk / scripts/verify_on_windows.ps1
#
# Windows 端一键验证：把"程序自己的问题"和"反作弊拦截"彻底分开。
#
# 分四步，每步独立判定，任何一步失败都会告诉你"这步说明什么"：
#   1) 产物存在与 PE 头合法
#   2) 能起窗口（不连游戏，只验证 D3D11 + DWM + ImGui 初始化）
#   3) 能附加并读取另一个普通进程（notepad.exe）—— 这是最关键的分界点
#   4) 报告游戏侧状态（有无客户端进程、ACE 驱动、偏移文件是否已生成）
#
# 用法（PowerShell，管理员可选，编译产物目录下）：
#   .\scripts\verify_on_windows.ps1
#   .\scripts\verify_on_windows.ps1 -ExePath .\out\delta-hawk.exe
#   .\scripts\verify_on_windows.ps1 -SkipWindowTest
#
# 退出码：0 = 全部可验证项通过；1 = 有项失败（见输出）；2 = 缺产物

[CmdletBinding()]
param(
    [string]$ExePath = "",
    [switch]$SkipWindowTest,
    [int]$WindowTestSeconds = 4
)

$ErrorActionPreference = 'Continue'
$Root = Split-Path -Parent $PSScriptRoot
Set-Location $Root

$script:Pass = 0
$script:Fail = 0
$script:Warn = 0
$Results = @()

function Add-Result($name, $status, $detail) {
    $script:Results += [pscustomobject]@{ 项 = $name; 结果 = $status; 说明 = $detail }
    switch ($status) {
        'PASS' { $script:Pass++; Write-Host "[PASS] $name  $detail" -ForegroundColor Green }
        'FAIL' { $script:Fail++; Write-Host "[FAIL] $name  $detail" -ForegroundColor Red }
        'WARN' { $script:Warn++; Write-Host "[WARN] $name  $detail" -ForegroundColor Yellow }
        default { Write-Host "[INFO] $name  $detail" -ForegroundColor Gray }
    }
}

Write-Host "`n=== delta-hawk Windows 验证 ===`n" -ForegroundColor Cyan

# ---------------------------------------------------------------- 1. 产物
if (-not $ExePath) {
    $candidates = @(
        "out\delta-hawk.exe",
        "build-win\delta-hawk.exe",
        "build\Release\delta-hawk.exe",
        "build\delta-hawk.exe"
    )
    foreach ($c in $candidates) {
        if (Test-Path $c) { $ExePath = $c; break }
    }
}

if (-not $ExePath -or -not (Test-Path $ExePath)) {
    Write-Host "[FAIL] 找不到 delta-hawk.exe" -ForegroundColor Red
    Write-Host "  试过: out/ build-win/ build/Release/ build/" -ForegroundColor Gray
    Write-Host "  先构建：.\scripts\build_msvc.ps1   或   ./scripts/build_mingw.sh" -ForegroundColor Gray
    exit 2
}

$exe = (Resolve-Path $ExePath).Path
$item = Get-Item $exe
Add-Result "产物存在" 'PASS' ("{0}  ({1:N1} MB)" -f $exe, ($item.Length / 1MB))

# PE 头合法（MZ + PE\0\0 + 机器类型 0x8664）
try {
    $fs = [System.IO.File]::OpenRead($exe)
    $br = New-Object System.IO.BinaryReader($fs)
    $mz = $br.ReadUInt16()
    $fs.Seek(0x3C, 'Begin') | Out-Null
    $peOff = $br.ReadUInt32()
    $fs.Seek($peOff, 'Begin') | Out-Null
    $sig = $br.ReadUInt32()
    $machine = $br.ReadUInt16()
    $br.Close(); $fs.Close()

    if ($mz -eq 0x5A4D -and $sig -eq 0x00004550 -and $machine -eq 0x8664) {
        Add-Result "PE 头" 'PASS' ("MZ/PE\0\0/AMD64  (e_lfanew=0x{0:X})" -f $peOff)
    } else {
        Add-Result "PE 头" 'FAIL' ("MZ=0x{0:X4} PE=0x{1:X8} machine=0x{2:X4}" -f $mz,$sig,$machine)
    }
} catch {
    Add-Result "PE 头" 'FAIL' $_.Exception.Message
}

# 架构与当前系统匹配
if ([Environment]::Is64BitOperatingSystem) {
    Add-Result "系统架构" 'PASS' "64 位 Windows"
} else {
    Add-Result "系统架构" 'FAIL' "32 位系统无法运行 x64 产物"
}

# ---------------------------------------------------------------- 2. 起窗口
if ($SkipWindowTest) {
    Add-Result "窗口创建" 'WARN' "已跳过（-SkipWindowTest）"
} else {
    Write-Host "`n[*] 起窗口测试（$WindowTestSeconds 秒后自动结束）..." -ForegroundColor Gray
    # 用一个不存在的进程名：程序应当先起 Overlay，再因为找不到进程而退出
    # 这样正好验证 D3D11 + DWM + ImGui 全部初始化成功
    $tmpCfg = Join-Path $env:TEMP ("dh_verify_{0}.ini" -f (Get-Random))
    @"
[esp]
enabled=0
[aimbot]
enabled=0
[ui]
menu_visible=0
streamproof=0
[core]
reader=rpm
"@ | Set-Content -Encoding UTF8 $tmpCfg

    $proc = Start-Process -FilePath $exe `
        -ArgumentList @('--config', $tmpCfg, '--reader', 'rpm') `
        -PassThru -NoNewWindow -RedirectStandardOutput "$env:TEMP\dh_verify_out.txt" `
        -RedirectStandardError "$env:TEMP\dh_verify_err.txt"

    Start-Sleep -Seconds $WindowTestSeconds
    $alive = -not $proc.HasExited
    if ($alive) { $proc.Kill(); $proc.WaitForExit(3000) | Out-Null }

    $outTxt = ''
    if (Test-Path "$env:TEMP\dh_verify_out.txt") {
        $outTxt = Get-Content "$env:TEMP\dh_verify_out.txt" -Raw -ErrorAction SilentlyContinue
    }

    Write-Host '--- 程序输出 ---' -ForegroundColor Gray
    if ($outTxt) { Write-Host $outTxt.Trim() -ForegroundColor DarkGray } else { Write-Host '(空)' -ForegroundColor DarkGray }
    Write-Host '----------------' -ForegroundColor Gray

    # 判据：输出里出现版本行 = 走到了 main；出现 Overlay / 未找到游戏进程 = 走到了附加阶段
    if ($outTxt -match 'delta-hawk\s+0\.9') {
        Add-Result "程序启动" 'PASS' "打印了版本行（main 进入成功）"
    } else {
        Add-Result "程序启动" 'FAIL' "没有版本行输出 —— 可能是缺 DLL / 被杀软拦 / 架构不匹配"
    }

    if ($outTxt -match '读取通道:\s*rpm') {
        Add-Result "通道选择" 'PASS' "--reader rpm 生效"
    } else {
        Add-Result "通道选择" 'WARN' "未见通道行（可能被缓冲），不影响后续判定"
    }

    if ($outTxt -match 'Overlay 创建失败|D3D11CreateDeviceAndSwapChain 失败') {
        Add-Result "D3D11 初始化" 'FAIL' "见上面输出：显卡驱动 / 远程桌面 / 虚拟机可能不支持 D3D11 FL11_0"
    } elseif ($outTxt -match '未找到游戏进程') {
        Add-Result "D3D11 初始化" 'PASS' "已到附加阶段（说明 Overlay 与 ImGui 初始化完成）"
    } elseif ($alive) {
        Add-Result "D3D11 初始化" 'PASS' "$WindowTestSeconds 秒内未退出，窗口应已创建"
    } else {
        Add-Result "D3D11 初始化" 'WARN' "程序已退出但未匹配到已知输出，人工看上面的日志"
    }

    Remove-Item $tmpCfg -ErrorAction SilentlyContinue
}

# ---------------------------------------------------------------- 3. 附加 + 读取（关键分界点）
Write-Host "`n[*] 关键分界点：附加 notepad.exe 并读 PE 头" -ForegroundColor Cyan
Write-Host "    这一步过了 = 你的构建是对的，问题只可能在 ACE 或偏移" -ForegroundColor Gray

$np = Get-Process notepad -ErrorAction SilentlyContinue | Select-Object -First 1
if (-not $np) {
    Write-Host "[*] 启动 notepad.exe 作为测试目标..." -ForegroundColor Gray
    $np = Start-Process notepad.exe -PassThru
    Start-Sleep -Milliseconds 800
    $script:spawnedNotepad = $true
}

if ($np) {
    Add-Result "测试目标" 'INFO' ("notepad.exe pid={0}" -f $np.Id)

    # 用 PowerShell 直接做与 Process::Probe() 等价的事：
    # OpenProcess(PROCESS_VM_READ) -> ReadProcessMemory(模块基址, 2 字节) -> 必须是 0x5A4D
    $sig = @'
using System;
using System.Runtime.InteropServices;
public class MemProbe {
    [DllImport("kernel32.dll", SetLastError=true)]
    public static extern IntPtr OpenProcess(uint access, bool inherit, int pid);
    [DllImport("kernel32.dll", SetLastError=true)]
    public static extern bool ReadProcessMemory(IntPtr h, IntPtr addr, byte[] buf, IntPtr size, out IntPtr read);
    [DllImport("kernel32.dll")]
    public static extern bool CloseHandle(IntPtr h);
    public static string Probe(int pid, long addr) {
        IntPtr h = OpenProcess(0x0010, false, pid);   // PROCESS_VM_READ
        if (h == IntPtr.Zero) return "OpenProcess failed, err=" + Marshal.GetLastWin32Error();
        try {
            byte[] buf = new byte[2];
            IntPtr read;
            if (!ReadProcessMemory(h, new IntPtr(addr), buf, (IntPtr)2, out read))
                return "ReadProcessMemory failed, err=" + Marshal.GetLastWin32Error();
            if (read.ToInt64() != 2) return "short read: " + read.ToInt64() + " bytes";
            return string.Format("MZ=0x{0:X2}{1:X2}", buf[0], buf[1]);
        } finally { CloseHandle(h); }
    }
}
'@
    Add-Type -TypeDefinition $sig -ErrorAction SilentlyContinue
    $base = $np.MainModule.BaseAddress.ToInt64()
    $r = [MemProbe]::Probe($np.Id, $base)

    if ($r -match 'MZ=0x4D5A') {
        Add-Result "附加+读取" 'PASS' ("读 notepad 基址 0x{0:X} 得到 MZ 头 → 构建与权限都正常" -f $base)
    } else {
        Add-Result "附加+读取" 'FAIL' ("$r —— 若是 err=5，用管理员权限重跑；若是 err=87，地址无效")
    }

    if ($script:spawnedNotepad) {
        Stop-Process -Id $np.Id -Force -ErrorAction SilentlyContinue
        Write-Host "[*] 已关闭测试用的 notepad.exe" -ForegroundColor Gray
    }
} else {
    Add-Result "附加+读取" 'WARN' "无法启动 notepad 作为测试目标"
}

# ---------------------------------------------------------------- 4. 游戏侧现状
Write-Host "`n[*] 游戏侧现状（只报状态，不判定成败）" -ForegroundColor Cyan

$gameNames = @('DeltaForceClient-Win64-Shipping','DeltaForceClient','DeltaForce-Win64-Shipping')
$found = @()
foreach ($g in $gameNames) {
    $p = Get-Process -Name $g -ErrorAction SilentlyContinue
    if ($p) { $found += $p }
}
if ($found.Count -gt 0) {
    foreach ($p in $found) {
        Add-Result "游戏进程" 'INFO' ("{0}.exe pid={1}  架构={2}" -f $p.ProcessName, $p.Id, $(if([Environment]::Is64BitProcess){'x64'}else{'x86'}))
        try {
            $mb = $p.MainModule.BaseAddress.ToInt64()
            Add-Result "游戏基址" 'INFO' ("0x{0:X}" -f $mb)
            $rr = [MemProbe]::Probe($p.Id, $mb)
            if ($rr -match 'MZ=0x4D5A') {
                Add-Result "游戏可读性" 'PASS' "能读到 MZ 头（该客户端未拦 RPM 或已降权）"
            } else {
                Add-Result "游戏可读性" 'WARN' ("$rr —— 预期结果（ACE 拦截），需换 driver/dma")
            }
        } catch {
            Add-Result "游戏基址" 'WARN' "取 MainModule 失败（权限不足或进程受保护）"
        }
    }
} else {
    Add-Result "游戏进程" 'INFO' "未运行（进训练场后再验证 ESP）"
}

$aceDrv = @('ACE-BASE','ACE-GAME','anticheatexpert','ACE-BOOT')
$drvFound = @()
foreach ($d in $aceDrv) {
    $s = Get-Service -Name "*$d*" -ErrorAction SilentlyContinue
    if ($s) { $drvFound += $s }
}
if ($drvFound.Count -gt 0) {
    Add-Result "ACE 驱动" 'INFO' (($drvFound | ForEach-Object { "$($_.Name)=$($_.Status)" }) -join ', ')
} else {
    Add-Result "ACE 驱动" 'INFO' "未检测到（可能没启动客户端）"
}

$offFile = 'config\offsets.ini'
if (Test-Path $offFile) {
    $content = Get-Content $offFile -Raw
    $nonZero = ($content -match '=\s*0x0*[1-9A-Fa-f]')
    if ($nonZero) {
        Add-Result "偏移文件" 'PASS' "已生成且含非零值"
    } else {
        Add-Result "偏移文件" 'FAIL' "全是 0x0 —— 先跑 python tools/offsets_scan.py"
    }
} else {
    Add-Result "偏移文件" 'FAIL' "config\offsets.ini 不存在 —— 先跑 python tools/offsets_scan.py"
}

# ---------------------------------------------------------------- 汇总
Write-Host "`n=== 汇总 ===" -ForegroundColor Cyan
$Results | Format-Table -AutoSize | Out-String | Write-Host

Write-Host ("PASS {0} / WARN {1} / FAIL {2}" -f $script:Pass, $script:Warn, $script:Fail) -ForegroundColor Cyan

if ($script:Fail -eq 0) {
    Write-Host "`n[结论] 可自动验证的项全部通过。" -ForegroundColor Green
    Write-Host "  下一步（需人工）：进训练场 → 跑 offsets_scan.py → 启动 → 看 ESP 是否贴合目标" -ForegroundColor Green
    Write-Host "  若游戏侧'可读性'是 WARN，说明 ACE 拦了 RPM：换 --reader driver（需自备驱动）或 DMA" -ForegroundColor Yellow
    exit 0
} else {
    Write-Host "`n[结论] 有 $script:Fail 项失败，先按上面每项的'说明'修，再重跑本脚本。" -ForegroundColor Red
    Write-Host "  编译/依赖问题看 docs/06-构建与验证记录.md；偏移问题看 docs/03-偏移获取手册.md" -ForegroundColor Gray
    exit 1
}
