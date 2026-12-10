---
name: 缺陷报告
about: 崩溃、读不到数据、绘制异常、编译失败
title: "[bug] "
labels: ["bug"]
assignees: ""
---

## 环境

| 项 | 值 |
|---|---|
| delta-hawk 版本 / commit | <!-- git rev-parse --short HEAD --> |
| 操作系统 | <!-- Windows 11 23H2 x64 / macOS 15 / Ubuntu 24.04 --> |
| 编译器 | <!-- MSVC 19.4x / mingw-w64 g++ 16.2 / clang 17 --> |
| 构建方式 | <!-- cmake+MSVC / scripts/build_mingw.sh / CI artifact --> |
| 读取通道 | <!-- kUserRpm / kDriverIo / kDma --> |
| 游戏 build | <!-- 若与偏移相关必填 --> |

## 现象

<!-- 一句话说清：崩溃 / 全屏乱画 / ESP 不显示 / 距离数值离谱 / 编译报错 -->

## 复现步骤

1.
2.
3.

**可复现率**：<!-- 100% / 偶发（约 N 次一次）/ 只出现过一次 -->

## 期望 vs 实际

- 期望：
- 实际：

## 日志与输出

<!--
程序启动时的 stdout（含 [overlay] / [engine] / [probe] 前缀的行）
Probe 失败时的那一行最重要：它会打印读到的字节数与首 4 字节
-->

```
（贴在这里）
```

## 编译失败专用

<!-- 若是编译错误，请补齐下面三项，否则无法定位 -->

```
# 完整错误输出（至少包含第一条 error 的上下文 5 行）
```

- 我用的命令：<!-- 原样贴 -->
- `third_party/imgui` 是否存在：<!-- ls third_party/imgui/imgui.cpp -->
- 是否执行过 `git submodule update` / 手动 clone imgui

## 已排除

<!-- 帮助维护者少走弯路，例如：
- [x] 已确认 offsets.ini 不是全 0（跑过 offsets_scan.py）
- [x] 已确认进程名匹配（任务管理器里实际叫什么）
- [x] test_math 全绿
-->
