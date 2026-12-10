# 贡献指南 / Contributing

感谢参与。本项目是**逆向工程 + 图形编程**的技术样本，代码量不大但对正确性要求高（一个偏移算错就是全屏乱画）。请按下面的规矩来，PR 会快很多。

## 先决条件

提交代码前，确认你能跑通这三条：

```bash
# 1) 数学层单测（任何平台）
cmake -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build --target test_math
./build/test_math        # 期望 24 passed, 0 failed

# 2) Windows 侧语法检查（macOS/Linux 用交叉编译器）
./scripts/build_mingw.sh

# 3) 只读约定自检
./scripts/check_readonly.sh
```

第 2 步在 macOS 上要求 `brew install mingw-w64`；在 Debian/Ubuntu 上是 `sudo apt install g++-mingw-w64-x86-64`。

## 分支与提交

```
main            受保护，只接受 PR 合并
feat/xxx        新功能
fix/xxx         缺陷修复
offset/yyyy-mm  某次游戏更新后的偏移适配
docs/xxx        纯文档
```

提交信息用 **Conventional Commits**（这样 CHANGELOG 能自动分类）：

```
feat(esp): 增加容器开箱状态标记
fix(engine): ReadBones 改为整块读取，修 14 次 RPM 的帧耗
docs(offsets): 补 2026-03 版本的血量字段偏移
perf(engine): actor 分类加类指针缓存
test(math): 补 21:9 超宽屏投影边界用例
```

允许的 type：`feat` `fix` `perf` `refactor` `docs` `test` `build` `ci` `chore`。
scope 用模块名：`math` `config` `process` `engine` `esp` `aimbot` `overlay` `menu` `tools` `docs`。

**禁止**一个 commit 混多个不相关改动。改了 5 个模块就拆 5 个 commit。

## 代码规范

### 通用

- C++17，不用编译器扩展（`__uuidof` 这类 MSVC 专有写法一律改成 `IID_xxx` 常量，否则 MinGW 编译失败）
- 4 空格缩进，行宽 100，`clang-format` 配置见 `.clang-format`
- 文件名 `snake_case.cpp`，类型 `PascalCase`，变量 `snake_case` 或 `camelCase_` 后缀（成员变量带下划线）
- 命名空间一律 `dh`，内部实现进匿名 namespace

### 硬性约定（违反直接打回）

| # | 约定 | 原因 |
|---|---|---|
| 1 | `Process` 类内不得出现写内存 API | 项目的立身之本是"只读"，见 SECURITY.md |
| 2 | 不得引入网络调用（socket/HTTP/WinINet） | 排除"回连"嫌疑，也让程序行为可审计 |
| 3 | 所有跨进程读取必须走 `ReadRaw` | 换通道时不用改上层 |
| 4 | 新增偏移必须同时更新 `config/offsets.example.ini` 与 `docs/03` | 否则别人拿到的是会崩的配置 |
| 5 | 平台相关代码必须 `#ifdef _WIN32` 包起来 | macOS/Linux 上要能编 `test_math` |
| 6 | MSVC 专有 pragma 必须 `#ifdef _MSC_VER` 包起来 | 交叉编译时是 warning，容易漏 |

### 数学层特别要求

任何改动 `math.cpp` 的 PR **必须带测试**。至少覆盖：

- 正前方目标 → 屏幕中心（误差 < 0.01px）
- 屏幕四边的解析解（给定 FOV + 宽高比，手算期望值）
- 背后目标必须被剔除（`w <= 0` 分支）
- 极端 FOV（30°/90°/120°）不产生 `NaN` / `Inf`

`tests/test_math.cpp` 里已有 24 条，照着格式加。

## 偏移校准贡献流程（最常见的 PR 类型）

游戏每次大版本更新都会挪偏移。贡献一份新的偏移请走这条流程：

1. **记录版本信息**：游戏 build 号（客户端右下角或 `version.txt`）、日期、平台（Steam / WeGame / Epic）
2. **跑扫描器拿基线**：

   ```bash
   python tools/offsets_scan.py --process DeltaForceClient-Win64-Shipping.exe \
       --out config/offsets.$(date +%Y%m%d).ini --verbose
   ```

3. **补扫描器推不出的字段**（血量、队伍、骨骼索引），按 `docs/03-偏移获取手册.md` 的 `sdk_dump.py --probe` 流程逐个校准
4. **实测验证**：ESP 方框贴合、骨骼连线不歪、距离数值与游戏内标尺一致
5. 提交 PR，标题格式 `offset(2026-03): build 1.2.3 偏移适配`，正文贴：

   ```
   - 游戏 build：
   - 扫描器输出摘要（哪几个偏移变了）：
   - 实测截图/录屏（可打码）：
   - 未验证的字段（如有）：
   ```

**不要**提交 `config/offsets.ini` 本体（已在 `.gitignore`），只提交 `offsets.example.ini` 与文档更新。

## PR 检查清单

复制到 PR 正文里逐条勾：

```markdown
- [ ] 我在单机/私服/自建靶场验证过（在线服务器不适用）
- [ ] `./build/test_math` 全绿（若改了 math）
- [ ] `./scripts/build_mingw.sh` 编译通过（若改了 Windows 侧代码）
- [ ] `./scripts/check_readonly.sh` 通过（无写内存 API）
- [ ] 新增偏移已同步 `offsets.example.ini` + `docs/03`
- [ ] 无新增第三方依赖（若有，已在正文说明用途/License/体积）
- [ ] 提交信息符合 Conventional Commits
- [ ] 我同意以 MIT 协议授权本次贡献
```

## 不接受的 PR

- 把项目包装成"开箱即用成品"的改动（加一键注入、加自动更新下载、加壳、加混淆）
- 任何形式的反作弊绕过模块（驱动签名伪造、句柄窃取、检测阈值探测）
- 引入 `imgui` 之外的 UI 框架（体积和依赖不可控）
- 只改格式、不改语义的大规模重排（review 成本 > 收益）
- 删除或弱化 `DISCLAIMER.md` / `SECURITY.md` 中的约束条款

## 沟通

- 提问用 Discussions，缺陷用 issue 模板
- 提交前先搜一遍已有 issue，避免重复
- 不要在任何渠道索要"成品 exe"——本项目只发布源码，构建产物请自己编（或取 CI artifact）
