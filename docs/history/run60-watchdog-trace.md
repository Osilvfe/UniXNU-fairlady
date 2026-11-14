# Run 60：watchdogd 用户态断点与绘屏开销

## 照片实际说明了什么

最近实机为 Run 59，照片 `2026-10-26-22-46-34-414.jpg`：

```text
watchdogd[106] exited -- exit reason namespace 2 subcode 0x5 description: none
RAM DATA: stage=4 status=0 RO=0 ready=1 bytes=0x2000000
writes=0x7f failures=0 dirs=0x20
```

本轮 XNU reason.h 中 namespace 2 是 OS_REASON_SIGNAL，signal.h 中 5 是 SIGTRAP。
关键进程异常终止后，`proc_prepareexit` 中的原 critical-exit 策略触发内核 panic。
并非签名检查拒绝，也不能因为名字叫 watchdogd 就认定发生硬件 watchdog 超时。
顶部 `exec process signature accepted`、`setconf returned` 是旧检查点；
`root stage age=0x48` 是距该根盘检查点 72 秒，不是故障指令或精确 daemon 超时时间。
caller 是内核 panic 调用的返回地址，不是 watchdogd 用户态 PC。

Data 目录数确为 32，写请求增加到 127，无 RAM/UFS 失败，ephemeral 分支继续成立。
已越过 tzinit/status=2 的停止点，但没有直接采集 tzinit 退出状态。
内存 available=0x92b0 高于 critical=0x3332；不据 free 值调整 jetsam。

## 上游与原始程序

核对 UniXNU 的 cheeseburger 设备文档及 DinnerABC 的最新
[P18 记录](https://github.com/DinnerABC/UniXNU-cheeseburger/blob/main/docs/P18_BOOT_RESULT.md)。
后者同样停在 watchdogd[106]/SIGTRAP，明确仍需用户态 PC/栈，不提供已验证的对应修复。
本次下载快照保存在 `out/run60-analysis/upstream-cheeseburger-p18.md`。

原始 20H392 `/usr/libexec/watchdogd` 已只读提取，152,816 bytes：

```text
SHA256 7951d706d73f906b5e0a139b09c05982385469b46e872d75da5da53c1fc4b1e1
```

其断言既有缺 IOWatchdog 服务，也有 thread_policy_get/set、不同 IOConnect 方法等分支。
没有运行时 PC 或断言消息之前，不能把字符串存在当成命中了某一分支。
保留原程序及 disassembly，不修改用户态、信任输入或签名。

## 源码诊断

复用已存在的 `boot_progress_user_breakpoint(state, esr)` hook，
只观察原始 64-bit watchdogd 的第一个断点，不在正常日志中输出。

- 保存原始 ESR、PC/LR/SP/FP、x0/x1/x8/x16，以及 PC 上的 4-byte 指令。
- 用真实 copyin 读取最多 6 个 FP 链返回地址，限制 16-byte 对齐、距 SP 不超过 1 MiB、
  地址不溢出、链必须递增；copyin 失败或坏链立即停止。
- 用真实 copyinstr 从 x0、x8 各取最多 128 bytes，显示为 best-effort 候选文本，
  同时记录复制错误。它们不是已验证的 crash reason；读取失败也不是 daemon 根因。
- 地址按原样记录，不冒充 PAC stripping、完整 unwind 或已完成 ASLR 符号化。
- 不改 saved state，不分配内存，不跳过原 `exception_triage`，不把断点处理成成功。
  若 panic 没有该快照，应调查其他 SIGTRAP 来源，不伪造 PC 或堆栈。

已有 exit hook 为 watchdogd 的 signal/namespace 做只读快照，panic 中明确显示
`STOP: watchdogd SIGTRAP (signal 5)`，并在旧 keybag/Data 信息之前显示断点现场。
panic 后数据和画面仍冻结。原关键进程退出策略、watchdog daemon 和安全检查不变。

实现位于 `drivers/BootProgress/BootProgress.c`。该单元使用 startup 的 Mach 编译环境，
不能混入整套 BSD 类型头；proc_selfpid/proc_selfname 使用与原始公开头一致的标量声明，
copyin/copyinstr、saved-state accessor 仍来自原始 Mach 头，不自造保存状态布局。
主机测试布局和依赖是显式替身，真实目标编译另行验证 ABI。

## 绘屏优化与边界

原 console 每个字符都在屏蔽中断期间执行一次 `dsb sy`，glyph 又跨多行交错写像素。
本轮保留同步画字和单核保护，但改为连续行内写像素，普通字符屏障合并到
换行或最多 64 个字符一次。stage/poll/panic 的显式屏障保留。
没有新增正常日志过滤、采样、限速或异步顶行重绘；全屏、无 logo、从上向下覆盖不变。

主机确认 128 个普通字符只触发 2 次字符屏障，随后换行再触发 1 次；
95 个可打印字符的像素与原字体逐像素一致，换行/边界检查仍通过。
这是工作量/逻辑测试，**不是本机 ARM 屏障延迟或实机帧率测量**，
也不能据此宣称启动的所有卡顿都来自绘屏。

## 构建、验证与保留

独立 `out/run60-build` 从同 pin feed 构建，不复用旧 object。
实际已跟踪 XNU 源码、配置与 Run 59 逐字节一致；本轮变化是设备 console 的 C 源码实现。
最终 kernel 命令退出码 0。实际对象检查无 FP/SIMD、memcpy/memset/bzero 或栈保护依赖；
copyin/copyinstr/proc_selfname 等真实导入保留。

`drivers/BootProgress/Test/user-trap.c` 的 C/ASan/UBSan 测试覆盖进程/位宽过滤、
原寄存器不变、正常运行不绘屏、首错保持、读取失败、链循环/错位/长度上界、
候选文本截断/清洗、panic fit/freeze 和字体/屏障行为。
原 renderer、实际 panic 包装入口、Data 骨架、keybag/vnode、MIG、联合根、cache、owner
正负控及 15 配置/5 ADT/12 kernel feature/7 trust 回归通过。
这些主机替身不等于真实用户页 copyin、Apple APFS 或硬件异常现场已测试。

源码差异另存 `patches/run60/device-boot-progress-full.patch`，是针对设备 Git HEAD 的
**全量工作差异**，包含此前 console 改动，不是 Run 59→60 增量，也不是 XNU patch。
新 user-trap.c 另存于设备源码目录，不包含在该 tracked-file diff 中。
构建树的设备模块是符号链接，不是每轮 C 源码的不可变归档；
旧照片仍须用旧 kernel/object 和当轮记录分析，不能拿当前源文件重编译后当成旧产物。

预链接还是同 15 个原始组件；两个原生非空 executable 段逐字节保留，五项资格仍为 false。
独立解析实际 Android v4/gzip，Run 36 Shim、正确 fairlady RELEASE UEFI FD、DTB、签名
及除 kernel_size 外的 header 不变。提取 Run 59/60 全部 FAT 文件后只有 kernel 改变；
原始 trust、ADT、配置、同一 Run 58 RAM Data 种子不变。FAT32、种子 apfsck 和真实
DarwinBoot ARM64 ADT parser 检查通过，后者不运行 UEFI allocator。
不启用持久化、不 flash、不操作手机分区；未修复原 vnode 清理问题。

证据位于 `out/run60-analysis/`：`run59-hardware-observation.json`、
`source-inputs.json`、`regressions.log`、`actual-trap-object.disassembly`、
`actual-console-imports.txt`、`container-validation.json`、`firmware-parser.json`，
以及 source/prelink feature 和 owner manifest 报告。打包报告 `out/run60-image/boot.json`。

## 候选与下一张照片

```text
source kernel SHA256
4c57123cf2677819b20a1ca7a660c75894217795ee55e578b6a23969a6d28491

prelinked kernel SHA256
401f58a0bdb83909dee81e9f066d9367b609647e0a7d37610637e218d5230406

UniXNU-fairlady-run60-watchdog-trace-boot.img
75,046,912 bytes
SHA256 f9a2dcfc2c3f74ae5927bf8f6aeff0372e20b2f536556c5ec724f960b5dbc00e
```

仅由用户在父目录手动临时启动：

```sh
fastboot boot UniXNU-fairlady-run60-watchdog-trace-boot.img
```

这是定位/绘屏优化版，**不是已修复 watchdogd 的版本**，也尚未实测加速。
如果再次 panic，请拍完整 MESSAGE、STOP 和 FIRST USER BREAKPOINT 区域，
尤其 PC/LR、FP chain、x0/x8 text 及 copy 状态；以实际信息决定下一处源码修复。
