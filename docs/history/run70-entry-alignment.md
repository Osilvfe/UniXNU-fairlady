# Run 70：修正 MMU 关闭时的初始化对齐

## 用户反馈与实际指令

Run 69 实机文字反馈：停在 UniXNU 屏幕顶部绿色方块处，未出现 XNU 首行。
绿色标记由 DarwinBoot `DarwinEnter` 在退出 boot services 后绘制，随后才做缓存维护、
关闭 MMU 及分支到内核。其余屏幕保留加载器内容，不能据此认定 USB、Data 或 UI 阶段阻塞。

本轮定位到 Run 69 新增诊断代码中的确定性缺陷：

```text
early_boot_progress_init
linked PC       fffffff00b861f34
instruction     str xzr, [x9]
ui_fault_claims  fffffff00b9c687c
```

数组只有 4 字节对齐，两个 32 位清零被编译器合并成一次 8 字节写入。
MMU 关闭时的 Device 访问要求自然对齐，此地址不满足；调用发生在 `boot_progress_bind`
和首次 framebuffer 写入前。早期异常路径 `early_boot_progress_fatal` 又调用同一初始化，
也会再次经过此指令。该缺陷与所报画面吻合；本轮没有取得实机 ESR，不能把离线报告冒充实机寄存器。

Run 69 的主机测试通过并未覆盖这条路径：主机允许这样的访问，且主机编译产生的指令
不同；逐字节复编只证明源码和对象一致，也不保证 MMU 关闭时可执行。此次补足实际入口检查。

## 源码修正与回归

`UserFaultTrace.h` 将 `ui_fault_claims` 独立声明并显式指定 `aligned(8)`，保障编译器合并
清零时仍满足访问宽度。最终符号地址为 `0xfffffff00b9c6880`，实际 `str xzr` 写入已对齐。
除此之外只更新 RUN70 标记及相应屏幕断言，保留 Run 69 的用户故障采集和固定 SB/BB 面板。

新增 `drivers/BootProgress/Test/early-alignment.py`：解析实际 Mach-O 段及符号，把链接后
指令装载到物理地址，从 `_early_boot_progress_entry` 执行到 `_start_first_cpu`；
使用真实 4 KiB 早期栈、合成 boot_args/帧缓冲，通过内存 hook 强制数据访问自然对齐。
不调用主机版本的初始化，不把最终虚拟地址直接当作物理地址执行。

| 实际输入 | 结果 | framebuffer 写入 |
| --- | --- | --- |
| Run 68 源内核 | 完成入口初始化 | 774576 |
| Run 69 源内核 | 检出 PC `0xfffffff00b861f34` 的 8 字节未对齐写入 | 0 |
| Run 70 源内核 | 完成入口初始化 | 774576 |
| Run 70 最终预链接内核 | 完成入口初始化 | 774576 |

报告分别在 `out/run70-analysis/{run68,run69,run70,prelink}-entry-alignment.json`。
这是执行实际指令并强制对齐的离线测试，未模拟整台 SM8850 或声称实机已恢复。
22 条原有主机回归也全部通过，包括故障快照边界、首次保留、panic 冻结和两个尺寸的屏幕布局。

## 源码编译与完整重链接

本轮只改 BootProgress，复用 Run 69 已构建且内容不变的其他 XNU/平台对象与 archives。
`out/run70-analysis/build-source.py` 根据保存的实际编译和链接配方，先在临时目录重链接
原始输入，逐字节复现 Run 69 源内核，验证配方、输入和顺序正确；随后从当前源码重新编译
BootProgress C 与 Entry.S，生成独立 archive，替换这一项输入并完整重链接 Run 70 内核。
原 Run 69 对象、archive 和内核保持原字节，复用输入的前后哈希记录在 `reused-link-inputs.json`。

完整链接器重放需要原构建环境：plain arm64 iOS 17、`RC_ProjectSourceVersion=10063.141.1`；
链接器还会把输出 basename 纳入 UUID，所以基线临时输出使用原始
`mach.development.bcm2837.unstripped.noctf` 名称。没有修改 UUID 或其他内核字节来让比较通过。
Run 70 源码内核与新对象位于 `out/run70-build/fairlady/`；准确命令、环境与日志在分析目录。

实际对象无 `_memset/_memcpy/_bzero/stack_chk/chkstk` 导入及 FP/SIMD 指令。
预链接继续使用原始 26 个 Apple 组件，其可执行段哈希与 Run 69 一致，五项资格仍为 false。
独立回读确认正确的 Run 36 Shim/UEFI/DTB/signature；相对 Run 69 仅 FAT 中 kernel 改变。
args、配置、ADT、原始 trust、RAM Data 种子、512 MiB owned window 均不变。
源内核/预链接的原生签名特征、实际 RELEASE DarwinBoot ADT parser、FAT/APFS 只读检查通过。

源码增量和归档保存在 `patches/run70/`，与 Run 69 归档精确重放核对。
完整内核、原始二进制、磁盘镜像和 owner 私钥不进入源码归档；复现完整链接仍需保留 Run 69 构建现场。
没有改变退出/异常策略、launchd/watchdogd、签名、根盘校验或 Data 持久化策略。

## 交付与临时测试

```text
UniXNU-fairlady-run70-entry-align-boot.img
75,857,920 bytes
SHA256 e915534d7b600a0406ebc0b9e1219b484b53c2aa5eee27dec616f9a14f883214
source kernel d8a6d38d69510fe1f8b190f382917b172c2f5c13b3a7d5882f654e53a49b2c3c
prelinked     7a273bf6d4f0a08b1a7cbd8071a2c6bd6f56a3e75143c44ad781519112a7a5ac
```

在父目录临时启动：

```sh
fastboot boot UniXNU-fairlady-run70-entry-align-boot.img
```

先确认出现 RUN70 和 XNU 阶段信息；之后等待 SB/BB 固定故障面板，拍完整屏幕即可。
本轮修正早期回归，UI 首帧仍取决于后续故障现场和相应源码修复。

## Run 70 实机补记（2026-10-27 21:35）

`2026-10-27-21-35-00-502.jpg` 已确认 RUN70，XNU 和固定 SB/BB 面板均可见，
证明此次启动越过了 Run 69 的早期停滞。照片 SHA256 为
`4a01764bd5139747102bab4f5f05e73690bc14eef8f40ddf16e983741d2c589d`。

SB PID 25：PC/LR `0x1aa3d0ca8`，`ESR=f2000000 insn=d4200000 e0/0/0`。
按该次 slide `0xea68000` 归一为 `0x19b968ca8`，命中
`-[FBSDisplayMonitor _initWithBookendObserver:transformer:]+0x488`；实际原始指令一致，
同一断点块引用 `failed to find the main CADisplay`。该文本来自原始指令引用核对，
不是本机 runtime stderr 抓取。栈包括 FBDisplayManager 初始化与 SpringBoard framework。

BB PID 56：SIGABRT，PC `0x1d107f198`，回退 ESR=0。
归一 PC 之前为 `mov x16,#0x148; svc #0x80`，是 pthread_kill syscall 328 的返回点，
不是较远 local-only 最近符号 `_memcpy`。栈确认 `_abort_message`、demangling terminate
handler 和 ObjC terminate 路径；实际异常类型及 reason 尚未知。
本图 `alive=1f pages=b614`、DISPLAY stage 10、open=0/0、RPC=0，不能用这一时刻的零值
宣称整个启动从未打开客户端。退出计数为 BB 1/1、SB 2/2、XP 36/0。

匹配 UUID 的符号、原指令、完整照片字段及限制保存在
`out/run71-analysis/run70-user-faults.json`。[Run 71](run71-bb-reason.md) 增加有界原始崩溃注释读取，
以取得 BB 更早的异常原因，保留签名、显示发现和异常策略。
