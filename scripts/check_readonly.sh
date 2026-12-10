#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# delta-hawk / scripts/check_readonly.sh
# 只读约定自检：项目的立身之本是"绝不写游戏内存"。
# 任何 PR 引入下列 API 都会被这里拦下来。
#
# 兼容 bash 3.2（macOS 自带），不用 mapfile / 关联数组。
#
# 用法：./scripts/check_readonly.sh        # 有违规时退出码 1

set -u

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT" || exit 1

FAIL=0

grep_src() {
    # $1 = 固定字符串模式；只扫 src/ include/ 下的 C/C++ 文件，忽略注释行
    grep -rn --include='*.cpp' --include='*.h' --include='*.hpp' -F -- "$1" src include 2>/dev/null \
        | grep -v ':[0-9]*:[[:space:]]*//' \
        | grep -v ':[0-9]*:[[:space:]]*\*' \
        || true
}

# ---------------------------------------------------------------- 1. 写内存 / 注入 API
echo "[*] 1/4 写内存与注入类 API"
WRITE_APIS="WriteProcessMemory VirtualAllocEx VirtualProtectEx CreateRemoteThread CreateRemoteThreadEx NtWriteVirtualMemory ZwWriteVirtualMemory SetWindowsHookEx QueueUserAPC NtMapViewOfSection"

for api in $WRITE_APIS; do
    hits="$(grep_src "$api")"
    if [ -n "$hits" ]; then
        echo "[FAIL] 发现 $api"
        echo "$hits" | sed 's/^/         /'
        FAIL=1
    fi
done
[ "$FAIL" -eq 0 ] && echo "[OK]   无写内存 / 注入 API"

# ---------------------------------------------------------------- 2. 网络调用
echo "[*] 2/4 网络调用（本项目不含任何回连）"
NET_APIS="WSAStartup InternetOpen WinHttpOpen curl_easy_init"
NET_FAIL=0
for api in $NET_APIS; do
    hits="$(grep_src "$api")"
    if [ -n "$hits" ]; then
        echo "[FAIL] 发现网络调用 $api"
        echo "$hits" | sed 's/^/         /'
        NET_FAIL=1
    fi
done
# socket( / send( / recv( 带括号，单独处理避免误伤 "sent" 之类
for api in 'socket(' 'send(' 'recv('; do
    hits="$(grep_src "$api")"
    if [ -n "$hits" ]; then
        echo "[FAIL] 发现网络调用 $api"
        echo "$hits" | sed 's/^/         /'
        NET_FAIL=1
    fi
done
[ "$NET_FAIL" -eq 0 ] && echo "[OK]   无网络调用"
[ "$NET_FAIL" -eq 1 ] && FAIL=1

# ---------------------------------------------------------------- 3. 敏感落地
echo "[*] 3/4 敏感文件落地"
if [ -d src ]; then
    ini_hits="$(grep -rn --include='*.cpp' 'io.IniFilename' src 2>/dev/null \
                | grep -v 'nullptr' | grep -v ':[0-9]*:[[:space:]]*//' || true)"
    if [ -n "$ini_hits" ]; then
        echo "[FAIL] io.IniFilename 未置 nullptr —— 会把 imgui.ini 落到磁盘"
        echo "$ini_hits" | sed 's/^/         /'
        FAIL=1
    else
        echo "[OK]   io.IniFilename = nullptr"
    fi

    tmp_hits="$(grep -rn --include='*.cpp' -e 'GetTempPath' -e 'SHGetFolderPath' src 2>/dev/null \
                 | grep -v ':[0-9]*:[[:space:]]*//' || true)"
    if [ -n "$tmp_hits" ]; then
        echo "[WARN] 命中临时目录 API（人工确认用途）："
        echo "$tmp_hits" | sed 's/^/         /'
    else
        echo "[OK]   未使用临时目录 API"
    fi
fi

# ---------------------------------------------------------------- 4. 偏移模板
echo "[*] 4/4 偏移模板存在性"
if [ -f config/offsets.example.ini ]; then
    echo "[OK]   config/offsets.example.ini 存在"
else
    echo "[FAIL] 缺少 config/offsets.example.ini（新用户无模板）"
    FAIL=1
fi

# ---------------------------------------------------------------- 结论
echo
if [ "$FAIL" -eq 0 ]; then
    echo "=== 只读约定自检通过 ==="
    exit 0
fi

echo "=== 自检失败：见上面 [FAIL] 项 ==="
echo "    依据：SECURITY.md「安全设计约定」第 1、2、4 条"
exit 1
