#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# 交叉编译 delta-hawk（Linux/macOS -> Windows x64），产物在 out/
#
# 用法：
#   ./scripts/build_mingw.sh                 # 默认 x86_64-w64-mingw32，Release
#   MINGW_PREFIX=i686-w64-mingw32 ./scripts/build_mingw.sh   # 32 位
#   BUILD_DIR=build-x OUT_DIR=dist ./scripts/build_mingw.sh
#
# 依赖：
#   macOS          brew install mingw-w64
#   Debian/Ubuntu  sudo apt install g++-mingw-w64-x86-64
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"

TARGET="${MINGW_PREFIX:-${TARGET:-x86_64-w64-mingw32}}"
BUILD_DIR="${BUILD_DIR:-build-mingw}"
OUT_DIR="${OUT_DIR:-out}"
JOBS="${JOBS:-$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 4)}"

if ! command -v "${TARGET}-g++" >/dev/null 2>&1; then
    echo "[!] 未找到 ${TARGET}-g++"
    echo "    macOS:  brew install mingw-w64"
    echo "    Debian: sudo apt install g++-mingw-w64-x86-64"
    exit 1
fi

echo "[*] 编译器: $(${TARGET}-g++ --version | head -1)"

# ---------------------------------------------------------------- ImGui
# ImGui 不入库（体积 + License 隔离）。优先用本地 third_party，其次自动下载。
IMGUI_TAG="v1.90.9"
if [ ! -f third_party/imgui/imgui.cpp ]; then
    echo "[*] 下载 ImGui ${IMGUI_TAG} ..."
    mkdir -p third_party
    if command -v git >/dev/null 2>&1; then
        git clone --depth 1 --branch "${IMGUI_TAG}" https://github.com/ocornut/imgui.git third_party/imgui
    else
        echo "[!] 缺少 git，请手动把 imgui 放到 third_party/imgui"
        echo "    curl -L https://github.com/ocornut/imgui/archive/refs/tags/${IMGUI_TAG}.tar.gz | tar xz"
        echo "    mv imgui-${IMGUI_TAG#v} third_party/imgui"
        exit 1
    fi
fi
if [ ! -f third_party/imgui/backends/imgui_impl_dx11.cpp ]; then
    echo "[!] third_party/imgui/backends 缺失 —— 解压时漏了 backends/ 目录"
    exit 1
fi

mkdir -p "$BUILD_DIR/obj" "$OUT_DIR"

# ---------------------------------------------------------------- 编译
SOURCES=(
    src/core/math.cpp
    src/core/config.cpp
    src/core/process.cpp
    src/engine/engine.cpp
    src/features/esp.cpp
    src/features/aimbot.cpp
    src/overlay/d3d11_overlay.cpp
    src/overlay/menu.cpp
    src/main.cpp
    third_party/imgui/imgui.cpp
    third_party/imgui/imgui_draw.cpp
    third_party/imgui/imgui_tables.cpp
    third_party/imgui/imgui_widgets.cpp
    third_party/imgui/backends/imgui_impl_dx11.cpp
    third_party/imgui/backends/imgui_impl_win32.cpp
)

CXXFLAGS=(
    -std=c++17 -O2 -Wall -Wextra
    -DNDEBUG -DNOMINMAX -D_CRT_SECURE_NO_WARNINGS
    -DUNICODE -D_UNICODE -DIMGUI_DEFINE_MATH_OPERATORS
    -Iinclude -Ithird_party/imgui -Ithird_party/imgui/backends
)

OBJS=()
for src in "${SOURCES[@]}"; do
    obj="$BUILD_DIR/obj/$(echo "$src" | tr '/' '_' | sed 's/\.cpp$/.o/')"
    # 增量：源文件比 .o 新才重编
    if [ ! -f "$obj" ] || [ "$src" -nt "$obj" ]; then
        echo "[CC] $src"
        "${TARGET}-g++" "${CXXFLAGS[@]}" -c "$src" -o "$obj"
    fi
    OBJS+=("$obj")
done

# ---------------------------------------------------------------- 资源（manifest + 版本信息）
# manifest 必须嵌进 PE 资源节：外部同名 .manifest 在部分启动方式下不生效，
# 而 DPI 感知失效会直接导致覆盖窗口尺寸错误（150% 缩放下 ESP 只画在左上角）。
RES_OBJ="$BUILD_DIR/obj/resources_delta-hawk.res.o"
if [ ! -f "$RES_OBJ" ] || [ resources/delta-hawk.rc -nt "$RES_OBJ" ]; then
    echo "[RC] resources/delta-hawk.rc"
    "${TARGET}-windres" -I resources -O coff resources/delta-hawk.rc -o "$RES_OBJ"
fi
OBJS+=("$RES_OBJ")

# ---------------------------------------------------------------- 链接
# 关键项（每条都对应一个真实踩过的坑，见 docs/06）：
#   -static/-lwinpthread  否则依赖 libwinpthread-1.dll，干净 Windows 上静默闪退
#   -ldxguid              IID_ID3D11Texture2D 等 GUID 在 libdxguid.a，不在 libd3d11.a
#   -ld3dcompiler         ImGui DX11 后端用 D3DCompile 编译内嵌 shader
#   不加 -municode        入口是 char** main()，-municode 会去找 wmain 导致链接失败
echo "[LD] $OUT_DIR/delta-hawk.exe"
"${TARGET}-g++" -o "$OUT_DIR/delta-hawk.exe" "${OBJS[@]}" \
    -static -static-libgcc -static-libstdc++ \
    -Wl,--major-subsystem-version,6 -Wl,--minor-subsystem-version,1 \
    -Wl,--major-os-version,6 -Wl,--minor-os-version,1 \
    -Wl,-Bstatic -lstdc++ -lwinpthread -Wl,-Bdynamic \
    -ld3d11 -ldxgi -ldxguid -ldwmapi -ld3dcompiler -lpsapi -lgdi32 -luser32 -lshell32

# ---------------------------------------------------------------- 核对
echo
echo "[+] 产物: $OUT_DIR/delta-hawk.exe"
ls -lh "$OUT_DIR/delta-hawk.exe"
echo "[*] 依赖核对（不应出现 libwinpthread / libstdc++ / libgcc）:"
"${TARGET}-objdump" -p "$OUT_DIR/delta-hawk.exe" 2>/dev/null \
    | grep -i "DLL Name" | sort -u | sed 's/^/      /' || true

if "${TARGET}-objdump" -p "$OUT_DIR/delta-hawk.exe" 2>/dev/null | grep -qiE "libwinpthread|libstdc\+\+|libgcc"; then
    echo "[!] 仍存在第三方运行库依赖 —— 目标机上会启动失败"
    exit 2
fi
echo "[OK] 无第三方运行库依赖"
