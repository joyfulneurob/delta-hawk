# SPDX-License-Identifier: MIT
# delta-hawk / scripts/build_msvc.ps1
# Windows 一键构建：定位 VS 环境 → 拉 ImGui → CMake 配置 → 编译 → 跑测试 → 报产物
#
# 用法（PowerShell，仓库根目录）：
#   .\scripts\build_msvc.ps1
#   .\scripts\build_msvc.ps1 -Clean
#   .\scripts\build_msvc.ps1 -Arch x64 -Config Release
#
# 若提示"无法加载文件，因为在此系统上禁止运行脚本"：
#   Set-ExecutionPolicy -Scope Process -ExecutionPolicy Bypass

[CmdletBinding()]
param(
    [ValidateSet('x64', 'Win32')]
    [string]$Arch = 'x64',
    [ValidateSet('Release', 'Debug', 'RelWithDebInfo')]
    [string]$Config = 'Release',
    [switch]$Clean,
    [switch]$SkipTests,
    [switch]$NoFetchImGui
)

$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'

$Root = Split-Path -Parent $PSScriptRoot
Set-Location $Root
$BuildDir = Join-Path $Root 'build'
$ImguiTag = 'v1.90.9'

function Write-Step($msg) { Write-Host "`n=== $msg ===" -ForegroundColor Cyan }
function Write-Ok($msg)   { Write-Host "[OK] $msg" -ForegroundColor Green }
function Write-Warn2($msg){ Write-Host "[!] $msg" -ForegroundColor Yellow }

# ---------------------------------------------------------------- 0. 前置检查
Write-Step '0/6 环境检查'

if (-not (Get-Command cmake -ErrorAction SilentlyContinue)) {
    throw "未找到 cmake。请安装 CMake >= 3.20 并加入 PATH：https://cmake.org/download/"
}
$cmakeVer = (cmake --version | Select-Object -First 1)
Write-Ok $cmakeVer

if (-not (Get-Command git -ErrorAction SilentlyContinue)) {
    Write-Warn2 '未找到 git：将无法自动拉取 ImGui，请手动放到 third_party/imgui'
}

# 定位 Visual Studio（vswhere 是 VS 2017+ 自带的可靠入口）
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
if (Test-Path $vswhere) {
    $vsPath = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if ($vsPath) {
        Write-Ok "Visual Studio: $vsPath"
    } else {
        Write-Warn2 'vswhere 未找到含 C++ 工具集的 VS 实例，尝试继续（CMake 也许能找到）'
    }
} else {
    Write-Warn2 '未找到 vswhere，若 CMake 报找不到编译器，请安装 VS 2019+ 的"使用 C++ 的桌面开发"工作负载'
}

# ---------------------------------------------------------------- 1. 清理
if ($Clean -and (Test-Path $BuildDir)) {
    Write-Step '1/6 清理 build/'
    Remove-Item -Recurse -Force $BuildDir
    Write-Ok '已删除 build/'
} else {
    Write-Step '1/6 跳过清理（需要时加 -Clean）'
}

# ---------------------------------------------------------------- 2. ImGui
Write-Step "2/6 准备 ImGui ($ImguiTag)"
$imguiCpp = Join-Path $Root 'third_party/imgui/imgui.cpp'
if (Test-Path $imguiCpp) {
    Write-Ok 'third_party/imgui 已存在，跳过'
} elseif ($NoFetchImGui) {
    throw "third_party/imgui 缺失且指定了 -NoFetchImGui。请手动 clone：`n  git clone --depth 1 --branch $ImguiTag https://github.com/ocornut/imgui.git third_party/imgui"
} else {
    New-Item -ItemType Directory -Force -Path (Join-Path $Root 'third_party') | Out-Null
    git clone --depth 1 --branch $ImguiTag https://github.com/ocornut/imgui.git (Join-Path $Root 'third_party/imgui')
    if ($LASTEXITCODE -ne 0) { throw "ImGui clone 失败（网络？代理？）。可手动下载后解压到 third_party/imgui" }
    Write-Ok 'ImGui 已就绪'
}

# ---------------------------------------------------------------- 3. 配置
Write-Step "3/6 CMake 配置 (-A $Arch)"
$gen = 'Visual Studio 17 2022'
# VS 2022 不在时退回 2019 生成器
$vs2022 = & $vswhere -latest -version '[17.0,18.0)' -property installationPath 2>$null
if (-not $vs2022) {
    $vs2019 = & $vswhere -latest -version '[16.0,17.0)' -property installationPath 2>$null
    if ($vs2019) { $gen = 'Visual Studio 16 2019'; Write-Warn2 '未检测到 VS2022，改用 VS2019 生成器' }
}
cmake -B $BuildDir -G $gen -A $Arch -DCMAKE_BUILD_TYPE=$Config
if ($LASTEXITCODE -ne 0) { throw 'CMake 配置失败，看上面第一条红字' }
Write-Ok '配置完成'

# ---------------------------------------------------------------- 4. 编译
Write-Step "4/6 编译 ($Config|$Arch)"
cmake --build $BuildDir --config $Config --parallel
if ($LASTEXITCODE -ne 0) {
    Write-Warn2 '编译失败。常见原因：'
    Write-Host '  1) __uuidof / #pragma comment 之类 MSVC 专有写法在 MinGW 下炸 —— 本机是 MSVC 则跳过'
    Write-Host '  2) third_party/imgui 版本不对（需要 v1.90.9 的 backends/imgui_impl_dx11.cpp）'
    Write-Host '  3) 未安装"使用 C++ 的桌面开发"工作负载'
    throw '编译失败'
}
Write-Ok '编译完成'

# ---------------------------------------------------------------- 5. 测试
if (-not $SkipTests) {
    Write-Step '5/6 单元测试'
    ctest --test-dir $BuildDir -C $Config --output-on-failure
    if ($LASTEXITCODE -ne 0) { throw '测试失败' }
    Write-Ok '24 条数学断言通过'
} else {
    Write-Step '5/6 跳过测试（-SkipTests）'
}

# ---------------------------------------------------------------- 6. 产物
Write-Step '6/6 产物'
$exe = Join-Path $BuildDir "$Config/delta-hawk.exe"
if (Test-Path $exe) {
    $item = Get-Item $exe
    Write-Ok ("{0}  ({1:N1} MB)" -f $item.FullName, ($item.Length / 1MB))
    Write-Host ''
    Write-Host '运行前请确认：' -ForegroundColor Yellow
    Write-Host '  1) config/offsets.ini 不是全 0（先跑 tools/offsets_scan.py）'
    Write-Host '  2) config/config.ini 里的进程名与实际一致（任务管理器 → 详细信息）'
    Write-Host '  3) 读取通道：默认 kUserRpm 在有 ACE 的客户端上会被拒，需驱动或 DMA'
    Write-Host ''
    Write-Host '启动示例：' -ForegroundColor Cyan
    Write-Host "  $exe --offsets config/offsets.ini --config config/config.ini"
} else {
    Write-Warn2 "未找到 $exe —— 检查 CMakeLists 里 WIN32 分支是否被跳过"
}
