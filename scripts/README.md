# 脚本入口分工

当前待测boot为Run162、最新实测Run160，见 `../docs/current-boot.md`；共用脚本保留稳定路径，避免破坏既有引用。

Run99补齐make-fairlady-adt.py的chip-id/unique-chip-id解析、宽度检查、chosen输出及manifest一致性。
正常CLI按十六进制接收平台种子；内部省略参数仅供历史重放，不等于完整平台身份。成品以Run99独立FAT/ADT校验为准。

| 类别 | 入口 |
| --- | --- |
| 同版用户态 | `build-fairlady-matched-userland.py`、对应 `test-` / `verify-` |
| 当前源码重放 | `replay-fairlady-build.py`，由 Run92 `build-source.py` 调用冻结配方 |
| 当前源码验收 | `verify-fairlady-source-snapshot.py`，由 Run92 `verify.py` 调用 |
| 布局与依赖 | `fairlady_layout.py`、`test-fairlady-layout.py`、`check-workspace-inputs.py` |
| 组件源码准备 | `export-component-sources.py`；提取兄弟UFS/GPU源码目录，校验摘要，不移动现有构建输入或推送 |
| GPU板级事实 | `audit-fairlady-gpu-profile.py`；只读核对实际DTB窗口/IRQ/clock-names/专用SMMU，零GPU MMIO |
| 原厂GPU对照 | `collect-fairlady-stock-gpu.py`、`test-fairlady-stock-gpu.py`；固定只读ADB请求、显式su、逐项哈希及失败记录，不触发寄存器访问/刷写/快照 |
| 本次一次性整理 | `organize-workspace.py prepare/prune`；先归档、迁移并验证，再显式清理 |
| 归档恢复 SDK 源引用 | `restore-workspace-source-feeds.py`；按原始摘要恢复七组源文件，修复 refer 链接 |
| 共用能力 | ADT、owner policy、原始 trust、初始 var、MIG、内存/签名/平台功能测试 |
| 历史兼容 | 早期二进制 patch、Run36/39/40 构建器和旧诊断脚本；保留源码，不作为当前启动建议 |

旧测试可能要求对应轮次的生成物；清理后不能把缺失历史生成物当作当前功能回归。
当前必须通过的回归命令见 `../docs/workspace-layout.md`。历史专用测试/构建器的原始输入
可以从源文件归档及证据索引追溯，但不会为了让所有旧实验可直接执行而保留数十套构建。
