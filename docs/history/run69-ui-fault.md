# Run 69：捕获 UI 故障 PC 与用户栈

## Run 68 的 21 张照片

照片覆盖 2026-10-27 18:42:39 至 18:45:19，退出区域已逐张目视核对。
原路径、SHA256、时序和计数见 `out/run69-analysis/run68-hardware-observations.json`。
这些信息已经提供了有效的下一步依据，用户无需自己挑字段。

| 名字 | 首次非零退出 | 末图 X/E（十进制） | 解释 |
| --- | --- | --- | --- |
| SpringBoard | PID 25，`st=5 ns=2 c=5` | 26/26 | SIGNAL/SIGTRAP |
| backboardd | PID 56，`st=6 ns=2 c=6` | 14/14 | SIGNAL/SIGABRT；同 PID 曾采到 PPID=1 |
| xpcproxy | 没有非零事件 | 184/0 | 最近原始状态为零，不能当成崩溃循环 |

Run 68 保留的是首次非零原因，不能据此排除后续其他信号、内存压力或 jetsam。
进程名字可能由 fork 继承，X/E 也不直接等于服务重启次数。
LD 已正确采到 PID 1；末图 `alive=a1 pages=58e6`，shared-cache slide 为 `0x490f0000`。
DISPLAY 仍是 stage 10，历史成功打开者为 `IOMFB_FDR_[89]`，RPC=0；尚无首帧证据。
旧进程样本中的 `s=9` 为 WAIT|UNINT，`s=4 pc=0` 为 runnable 时不取寄存器，不能解释成终止或未执行。

## 本轮核对的上游资料

主仓库 fetch 到 `0fc0fc1f9ddd0fbd4787738afef38667df5e0a95`；controller 仍保留
`eb4405b194dc9af57341a121f36fbf5ba6393b64` 及必要工作区修改。
sheng 参考固定在 `08cde20edc3254ed6f7df8d0f5384fb887786e8f`。
参考链接和结论保存在 `out/run69-analysis/upstream-references.json`。

- [Sheng BootFaultProbe.c](https://github.com/UniXNU/UniXNU-sheng/blob/08cde20edc3254ed6f7df8d0f5384fb887786e8f/package/BootFaultProbe.c)
  明确使用异常时只记寄存器、普通退出时读同进程有界用户栈的设计；abort/pthread_kill
  使用当前线程保存寄存器回退。Run 69 参考此设计，未整体导入其探针与服务策略。
- 最新 `docs/.vitepress/device-records/asteroids.toml` 已记录 T29 首图，方案包括持久 Data
  与 AppleKeyStore 状态替身，系统为 iPadOS 17.7.11。不能再把旧的“仍重启/无首帧”记录
  当作最新结论；但它与本机 RAM-only、iOS 16 用户态及混合 ABI 的条件不同，尚不能认定
  是同根因修复。其未认证根读取策略也不能直接用于本机的根盘校验路线。
- Alioth 有确定的 SIGABRT/SIGTRAP 与正常 status-0 xpcproxy 退出记录，属于相关现象，
  目前没有证明与本机相同根因。
- controller 中 FBSDisplayMonitor 的离线/HVF 异常分析针对另一份已捕获现场。
  在取得本机 PC/栈前，不能据此直接修补同名函数。

## 源码采集与屏幕

复用现有 breakpoint、abort 和普通 exit hook，不添加新的异常或退出拦截。
实际 XNU `exit_with_reason` 在 `proc_transend`、`proc_unlock` 后进入现有
`proc_prepareexit` hook，早于 `task_terminate_internal`。

`drivers/BootProgress/UserFaultTrace.h` 使用八槽原始异常历史及独立的 SB/BB 首次记录。
异常路径只记原始 PC/LR/SP/FP、少量寄存器、ESR/FAR、PID/名字和 task 元数据；
使用一次尝试的原子锁，无等待、分配、绘屏、`copyin` 或 `copyinstr`。
普通退出时要求 PID 等于当前进程、IRQ 开启，以及信号位为 3–12 且排除 SIGKILL。
读取用户地址前释放探针锁并恢复 IRQ；每个名字只发布一次完整故障快照。

读取上限为一条 4 字节指令、六个 FP 返回地址、dyld 16 字节头和首项 8 字节地址、
两个最多 128 字节字符串。FP 有对齐、相对 SP 的 1 MiB 范围、整数溢出和单调递增检查。
读取失败只保留错误码。SIGABRT 使用当前保存寄存器，避免把同 PID 的旧硬件异常当成本次 abort。
没有原始异常时也使用该回退，ESR 为零；它不是捕获到的硬件 syndrome。
八槽历史可能被覆盖，锁争用也可能丢记录；缺失现场不证明没有发生故障。
现有 console/退出计数仍沿用设备单 CPU 约束，未增加多 CPU 资格声明。

正常 UI 固定区仍为 12 行。在捕获前显示原进程采样；首次 SB/BB 故障发布后，
原来八行进程详情切换为 SB 四行、BB 四行固定面板，UI 标头和三行退出计数保留。
不轮页、不增加每 exec/exit 绘屏；继续由低频 poll 只更新变化行。

```text
SB p=<PID> sig=<signal> pc=<PC> lr=<LR>
b=<image> +=<slide> E<ESR> i<instruction> e<instruction>/<frame>/<image errors>
bt <return 1> <return 2> <return 3>
bt <return 4> <return 5> <return 6>
BB p=<PID> sig=<signal> pc=<PC> lr=<LR>
...
```

`p`、`sig` 和读取错误为十进制，其余地址/ESR/指令为十六进制。
`b` 是 dyld image table 首项地址，未验证它一定是 MH_EXECUTE；不能直接当作已确认主程序基址。
`+=` 是该故障所属 task 的 cache slide，后续符号化必须使用同轮现场，不能复用 Run 68 的 slide。
尚未捕获的角色显示 `fault not captured`；回溯零项可能是空尾或读取失败，结合错误码分析。
panic 保留固定故障面板并冻结；本轮合成双故障现场在两个屏幕尺寸重放为 37 行。

## 构建与校验

独立 `out/run69-build` 构建源内核，沿用既有 feeds、用户目录工具链和输入文件。
大临时快照使用局部 `uninitialized` 属性后立即显式清零，避免 freestanding 对象被编译器
自动初始化引入 `_bzero`；其他内核自动初始化选项保持启用。实际 ARM64 对象确认无
`_bzero/_memcpy/_memset/stack_chk/chkstk` 导入及 FP/SIMD 指令，完整内核链接通过。
按同一构建配方在临时路径复编，包含新头文件的对象与最终已链接对象逐字节一致。

22 条主机检查命令通过，包括异常时零用户读取、同 PID/IRQ 前置条件、首次记录保留、
abort 回退、FP 边界、锁争用、环覆盖、panic 冻结，以及原显示、退出与启动策略回归。
实际 framebuffer 字形解码验证正常面板和 panic 在 1216×2640、960×1920 均可读且不截断。
主机 stand-in 与合成屏幕不是实机运行证明。

预链接报告核对最终源内核 SHA，26 个原始组件可执行段哈希与 Run 68 一致。
独立镜像回读确认 Run 36 Shim/UEFI/DTB/signature 正确，且相对 Run 68 仅 FAT 内的
kernel 改变；参数、配置、ADT、原始 trust、RAM Data 种子保持一致，owned window 仍为 512 MiB。
固定 RELEASE DarwinBoot 的实际 ARM64 ADT parser、FAT/APFS 只读检查均通过。
五项预链接资格仍为 false，Run 69 尚待实机；当前采集不改变 launchd/watchdogd、
异常/退出处理、签名、根盘校验、jetsam 或物理 Data 持久化策略。

准确命令和检查报告在 `out/run69-analysis/`，源码集成证据同时包含 renderer C 与新头文件哈希。
`patches/run69/` 保留针对 Run 68 归档的可重放设备增量、源码归档和清单；没有新增 controller 补丁。
Apple 二进制、缓存符号、磁盘镜像和 owner 私钥均不进入源码归档。
最终预链接曾因候选文件已存在而拒绝覆盖，旧候选移到
`out/run69-stale-before-final-20261027-1934/` 后重新生成；当前发布哈希来自最终源码内核。

```text
UniXNU-fairlady-run69-ui-fault-boot.img
75,857,920 bytes
SHA256 65862e3a15cae16bc9458a6f9263e57c53e3643cf9e78821f6ea6d61c353fb84
source kernel c79eb1fba817489fc1f78bff7203a66976bd96f5aba181d86a76b24da0caa7ed
prelinked     48b69c609ace0b61bcfe7e356869b520479da86d7c17d5376f8a2987f5e20bd3
```

## 临时启动与下一份现场

在父目录执行，仅临时启动：

```sh
fastboot boot UniXNU-fairlady-run69-ui-fault-boot.img
```

确认 RUN69 后，SB/BB 面板出现时拍完整屏幕即可；不必抄数字，也不必重复拍很多时刻。
若两组现场先后出现，最终包含两组的整屏最有帮助。下一步用匹配的原始 20H392
映射和 UUID 符号定位实际断点/abort 路径，再选择有证据支持的源码兼容修复。

## Run 69 实机补记与 Run 70 勘误

发布后用户反馈停在 UniXNU 顶部绿色标记，未见 XNU 诊断首行。
绿色来自 DarwinBoot 退出 boot services 后的交接，早于关闭 MMU 及分支到内核；
它本身不代表已经进入用户态，也不能定位到具体故障指令。

离线检查最终 Run 69 内核，发现新 `ui_fault_claims` 为 4 字节对齐，编译器却把两个
32 位清零合并成 `str xzr, [x9]`。链接 PC 为 `0xfffffff00b861f34`，目标为
`0xfffffff00b9c687c`，在 MMU 关闭的 Device 访问条件下不满足 8 字节自然对齐。
这发生在首次绘屏前；早期异常又会重入相同初始化，能解释停留在绿色交接画面的症状。
此前的主机 C 测试、源码复编一致性、链接及封装检查均未覆盖这一要求。

新增实际 ARM64 指令执行检查后，Run 68 通过；Run 69 在此访问检出对齐错误，绘屏写入为零。
[Run 70](run70-entry-alignment.md) 用源码对齐声明修正，源内核及最终预链接内核均通过相同检查。
该检查由模拟器内存 hook 强制访问对齐，不是实机 ESR 抓取；本机恢复启动仍需验证。
保留 Run 69 原镜像、对象及归档供复现，后续临时测试使用 Run 70。
