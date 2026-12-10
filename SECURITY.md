# 安全策略 / Security Policy

## 支持版本

| 版本 | 状态 |
|---|---|
| 0.9.x | ✅ 接受安全报告 |
| < 0.9 | ❌ 不再维护 |

## 报告什么

本仓库是**外部只读**工具，安全面很小但仍有三类问题值得报：

| 类型 | 例子 | 处理优先级 |
|---|---|---|
| **本程序自身的内存安全** | `ReadRaw` 尺寸溢出、`ReadTArray` 的 `maxCount` 被绕过导致 OOB、INI 解析越界 | 高 |
| **提权/持久化副作用** | 程序意外创建了不该有的注册表项、写入系统目录、残留可被第三方利用的命名管道/设备 | 高 |
| **信息泄露** | 日志里写入了用户路径、账号、硬件 ID；崩溃转储携带敏感内存 | 中 |
| **依赖漏洞** | ImGui / CMake / Python 依赖的已知 CVE 影响本仓库 | 中 |

**不要报**这些（已知且不修）：

- "这个程序能被反作弊检测到" —— 见 `docs/02-技术分析与反作弊.md`，这是设计前提而非缺陷
- "OpenProcess 返回 ACCESS_DENIED" —— 见 README「读取通道」一节
- 偏移失效（游戏更新导致读不到数据） —— 请走 issue 模板 `offset_update.md`

## 怎么报

1. **优先**：GitHub Security Advisories → `Security` 标签页 → `Report a vulnerability`（私密，只有维护者可见）
2. 次选：邮件到仓库 README 里 `SECURITY-CONTACT` 占位处填写的地址
3. **不要**在公开 issue 里贴可利用细节；先私密报告，修复后再公开讨论

报告请包含：

```
- 版本 / commit hash
- 复现步骤（最小化）
- 期望行为 vs 实际行为
- 影响评估（能读什么、能写什么、需要什么前提）
- 若涉及内存安全：ASan/Valgrind 输出或崩溃转储片段
```

## 响应时限

| 阶段 | 目标时间 |
|---|---|
| 确认收到 | 72 小时内 |
| 初步定级 | 7 天内 |
| 修复或缓解方案 | 高危 14 天内，中低危下个版本 |
| 公开致谢 | 修复发布后，除非你要求匿名 |

## 安全设计约定（贡献者必读）

提交 PR 前请确认没有破坏以下约定：

1. **只读原则**：`Process` 类**不得**出现 `WriteProcessMemory`、`VirtualAllocEx`、`CreateRemoteThread`、`SetWindowsHookEx` 调用。CI 里有一道 `grep` 检查（见 `scripts/check_readonly.sh`）。
2. **不落地敏感文件**：除 `config/config.ini` 与日志外，程序不得写其它文件；ImGui 的 `io.IniFilename` 必须保持 `nullptr`。
3. **尺寸校验**：所有 `ReadRaw` 的 `size` 必须来自可信常量或已校验的头部字段（`ReadTArray` 已限制 `maxCount`，新增读取点请沿用）。
4. **不引入网络回连**：本项目**不含任何** socket / HTTP 客户端代码。若你的 PR 引入了网络调用，会被直接拒绝。
5. **依赖最小化**：新增第三方依赖需在 PR 说明用途、License、体积。当前仅 ImGui（MIT）。
