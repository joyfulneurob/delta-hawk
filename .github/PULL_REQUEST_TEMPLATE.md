## 改了什么

<!-- 一句话概括。例：ReadBones 从每骨骼一次 RPM 改为整块读取，帧耗从 4.1ms 降到 0.6ms -->

## 为什么

<!-- 关联 issue：Closes #123。若是性能改动，贴改动前后的数据 -->

| 指标 | 改动前 | 改动后 |
|---|---|---|
| | | |

## 影响面

- [ ] `math`（已加/改测试？）
- [ ] `config`（INI 键有变化？旧配置会失效吗）
- [ ] `process`（读取通道逻辑）
- [ ] `engine`（遍历链路）
- [ ] `esp` / `aimbot`（表现层）
- [ ] `overlay` / `menu`（仅 Windows）
- [ ] `tools`（Python 脚本）
- [ ] 仅文档

## 自检清单

```markdown
- [ ] ./build/test_math 全绿（24 passed, 0 failed）
- [ ] ./scripts/build_mingw.sh 编译通过（改了 Windows 侧代码时必做）
- [ ] ./scripts/check_readonly.sh 通过（无 WriteProcessMemory / VirtualAllocEx / CreateRemoteThread）
- [ ] 无新增 socket / HTTP / WinINet 调用
- [ ] 未提交 config/offsets.ini、build/、third_party/imgui/
- [ ] 新增偏移已同步 offsets.example.ini + docs/03
- [ ] 提交信息符合 Conventional Commits
- [ ] 我在单机/私服/自建 UE 项目里验证过（在线服务器不适用）
- [ ] 我同意以 MIT 协议授权本次贡献
```

## 验证方式

<!-- 怎么证明这次改动是对的？截图、录屏、日志片段、单测输出。
     偏移类改动必须附：ESP 方框贴合截图 + 骨骼连线截图 -->

## 断点续做备注

<!-- 可选。如果这个 PR 还有未完成部分，写清剩下什么、卡在哪，
     方便维护者判断是合并后再补还是等做完再合 -->
