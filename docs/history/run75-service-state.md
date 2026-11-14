# Run 75：容器服务端启动状态

## 依据与上游检查

Run 74 实机捕获 `XPC_INVALID_REPLY=51`，原始库分支对应
`XPC_ERROR_CONNECTION_INVALID`；见 [实机补记](run74-container-error.md#run-74-实机补记2026-10-28)。
不再凭同一 NSURL 抛出栈补目录，不修改错误返回、异常或退出策略。

2026-10-28 检查：

- 官方主仓 `origin/main` 更新到 `120067ccc43ebb5e76ec62c9219a48c897052838`；
  新增日志采集文档不等于已有本机用户态日志。UEFI Advanced Logger 只覆盖固件阶段，
  recovery 持久日志方案须先实现保留区写入，本轮不采用手机存储写入。
- sheng 参考仍为 `08cde20edc3254ed6f7df8d0f5384fb887786e8f`。
- 新参考 `IssacL04/UniXNU-Pagani_SM8750` 的
  `e1436a2dd4c231f4c5184b6851a2c1192e56b012` 确认进入系统并支持触摸。
  已读其记录、Data 准备、bootstrap 补丁及 board/feeds/workflow；
  实际主框架是 `IssacL04/UniXNU_Enc3l`，不是直接使用官方 main。
  该主框架另存于 `out/run75-upstream-core`，检查版本
  `c8a9ef3d94d6ffbbd062e1b3c512e8294d943f40`。

13T 使用 21H461、4 GiB 实际窗口、1 GiB 稀疏 Data，复制原盘初始 var 内容，
并含禁用八项服务及特定版本的内存页兼容处理。
未发现能直接解决本机 20H392 容器连接失败的源码补丁。
不能照搬其硬件地址、UUID、内存申请、用户态偏移或服务禁用列表。
本轮不启用假的 keystore、不禁用 watchdogd/launchd，不导入其四项用户态改写。

## 改动与面板

源码修改 `drivers/Display/UiProcessProbe.c` 和 `drivers/BootProgress/BootProgress.c`。
保持原有 12 行固定面板和五秒异步采样，不增加逐事件绘屏。
正常运行时用九行服务状态替换已重复确认的 BB/SB 故障详情：

| 标签 | 原始进程名 | 三行内容 |
| --- | --- | --- |
| CM | containermanagerd | PID/父 PID、UID、状态、主程序基址/cache slide；PC/LR/trap/读取状态；四项返回地址 |
| CS | containermanagerd_system | 同上，和 CM 独立匹配 |
| UM | usermanagerd | 同上 |

最后三行继续保留 BB/SB 首次退出和 Run 74 容器错误。
旧故障快照仍在 RAM 中，panic 时仍显示原故障详情，不清除首错。
不存在的服务显示 `absent pass=... w=...`，并不是“已崩溃”结论。
PID/父 PID、UID、pass、trap、n/e 为十进制；地址、slide 和 `s` 状态为十六进制。
`n` 是本次读到的栈地址数，`e` 是 image/frame 读取错误：
frame 1=地址/对齐越界，2=读取失败，3=返回地址非法，4=帧链不递增。

仅在主线程已等待且非 runnable 时采集用户寄存器，不改寄存器或线程状态。
最多读取四个 16 字节帧，限制用户地址、16 字节对齐、1 MiB 栈窗口和递增帧链。
所有 `vm_map_read_user` 发生在 proc_iterate 回调及 proc/thread/task 锁之外，IRQ 开启，
map/thread 引用成对释放。该快照不是冻结进程；采集后线程可能醒来，不能把每次值当作一致的全进程栈。
这里只观察主线程，不能证明其他工作线程/XPC 服务正常，也不会伪装成抓到了服务端日志。

## 构建与核验

为缩短迭代，只重新编译控制台、Entry.S 和服务探针，替换独立显示归档中的
`UiProcessProbe.o` 后完整链接。复用 Run 74 实际 filelist、`sleh.o` 和 Run 73 `kern_exec.o`，
保留默认关闭、在该 `sleh.o` 配方中启用的容器观察开关及 34 个目录。
沿用 Run 74 已逐字节复现的 Run 69 全链接输入，核对其全部原始输入哈希未变；
没有重跑完整依赖构建或对 Mach-O 做二进制修补。

```sh
python out/run75-analysis/build-source.py
python out/run75-analysis/build-image.py
python out/run75-analysis/verify-container.py
python out/run75-analysis/check-container-error.py
```

已通过：服务探针实际代码 ASan/UBSan（锁、引用、只读、帧预算、非法地址和阻塞隔离）、
container-call、ui-fault、throw-stack、实际 framebuffer 布局与 panic 冻结；
源内核和最终预链接的实际 ARM64 MMU 关闭入口对齐检查。
布局测试覆盖 1216×2640 和 960×1920，panic 为 37 行，不溢出。
控制台实际对象保持无 SIMD、无 memset/memcpy/bzero/stack-check 依赖。

镜像独立回读确认：相对 Run 74 只改变 FAT 中的 kernel，原参数、ADT、20H392 trust、
32 MiB RAM Data 种子及 512 MiB 实际 owned window 逐字节不变；
Run 36 正确 Shim/UEFI/DTB/signature 链保持一致。报告在 `out/run75-analysis/`。

```text
UniXNU-fairlady-run75-service-state-boot.img
75,857,920 bytes
SHA256 0f84c16b7fa76dc4e01ea2d5e9ed9534ef6ee3983d6d9d7a07199be1a1a7375f
source kernel 06c6483acc2da2c5447f3843c17f3c1cbd1094c04503dacb256acd45c87a8914
prelinked     625ae42c72dc5389767bb8ef480ce681ab2636c818fc2759d90fdf7f508cefff
```

## 下次实测

本轮未操作手机，未证明修好容器或进入 UI。父目录执行临时启动：

```sh
fastboot boot UniXNU-fairlady-run75-service-state-boot.img
```

启动约 30 秒后拍完整 CM/CS/UM 面板；若内容仍变化，再隔十秒拍一张即可。
不用等待几分钟或抄写地址。结合准确镜像、主程序基址与 cache slide 区分：
服务未出现、主线程尚在初始化、同步等待或主循环已空闲。
CS absent 也可能是原始 feature flag 选择，必须结合 CM/UM 栈和原始 launch plist 判断。
若主线程已空闲，下一步应查 XPC 服务注册/工作线程，不再用客户端同一抛出栈猜目录。

## Run 75 实机补记：2026-10-28

照片 `2026-10-28-11-48-07-502.jpg`，SHA256
`66919a9490e2807efe43746c98ae91bcfdf6e7eadf33b32cf31422727b9e6010`：

```text
CM p=64/1 u=0 s=1/1 b=100f37000 +=b6b0000
UM p=83/1 u=0 s=1/1 b=100e6e000 +=b6b0000
pc=1cdcc1030 lr=1cdcd2b18 t=-47 n=4 e=0/0
BT 1cdcd2db8 1cdcc1524 19250c148 19250d2e0
CS absent pass=8
MCM p=56 error=51 at=19944ea08 CM p=64
```

CM 和 UM 的主线程拥有同一等待栈，不能据此宣称两个服务互相等待或已可用。
减去本次 cache slide `0xb6b0000`：

- PC 为 `0x1c2611030`，前两条原始指令是 `mov x16, #-47; svc #0x80`；
  与固定 XNU 的 `mach_msg2_trap` 编号相符。
- `0x19250c148` 归一化为 `0x186e5c148`，位于 `__CFRunLoopServiceMachPort`。
- `0x19250d2e0` 归一化为 `0x186e5d2e0`，前一条指令调用上述函数，
  位于 `__CFRunLoopRun`。

因此主线程已在正常的 CFRunLoop 收消息等待，不是本图能够证明的启动死锁；
后台初始化与监听器注册仍可能未完成。CS 未出现，仍不足以判断异常或 feature flag 模式。
BB/SB 首次 SIGNAL 退出和容器错误 51 未解除；本图未证明进入 UI。
底部 bsd_init 字样是历史日志，不能当作当前仍卡在那一条初始化调用。
原始指令、符号与字段核验保存在 `out/run76-analysis/symbolicate.py`、
`run75-observation.json` 和 `original-wait-instructions.txt`。
下一版直接观察后台线程及原版监听对象，见 [Run 76](run76-container-workers.md)。
