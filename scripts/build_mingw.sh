#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# 交叉编译 delta-hawk（Linux/macOS -> Windows x64），产物在 out/
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"

TARGET="${TARGET:-x86_64-w64-mingw32}"
BUILD_DIR="${BUILD_DIR:-build-mingw}"
OUT_DIR="${OUT_DIR:-out}"

if ! command -v "${TARGET}-g++" >/dev/null 2>&1; then
    echo "[!] 未找到 ${TARGET}-g++"
    echo "    macOS:  brew install mingw-w64"
    echo "    Debian: sudo apt install mingw-w64"
    exit 1
fi

# ImGui：优先用本地 third_party，其次自动下载
if [ ! -f third_party/imgui/imgui.cpp ]; then
    echo "[*] 下载 ImGui v1.90.9 ..."
    mkdir -p third_party
    if command -v git >/dev/null 2>&1; then
        git clone --depth 1 --branch v1.90.9 https://github.com/ocornut/imgui.git third_party/imgui
    else
        echo "[!] 缺少 git，请手动把 imgui 放到 third_party/imgui"
        exit 1
    fi
fi

mkdir -p "$BUILD_DIR" "$OUT_DIR"

SOURCES=(
    src/main.cpp
    src/core/math.cpp
    src/core/config.cpp
    src/core/process.cpp
    src/engine/engine.cpp
    src/features/esp.cpp
    src/features/aimbot.cpp
    src/overlay/d3d11_overlay.cpp
    src/overlay/menu.cpp
    third_party/imgui/imgui.cpp
    third_party/imgui/imgui_draw.cpp
    third_party/imgui/imgui_tables.cpp
    third_party/imgui/imgui_widgets.cpp
    third_party/imgui/backends/imgui_impl_dx11.cpp
    third_party/imgui/backends/imgui_impl_win32.cpp
)

"${TARGET}-g++" \
    -std=c++17 -O2 -municode -DNDEBUG -DNOMINMAX -D_CRT_SECURE_NO_WARNINGS \
    -Iinclude -Ithird_party/imgui -Ithird_party/imgui/backends \
    "${SOURCES[@]}" \
    -o "$OUT_DIR/delta-hawk.exe" \
    -static-libgcc -static-libstdc++ \
    -ld3d11 -ldxgi -ldwmapi -lgdi32 -luser32 -lshell32 -lntdll

echo "[+] 产物: $OUT_DIR/delta-hawk.exe"
ls -lh "$OUT_DIR/delta-hawk.exe"
