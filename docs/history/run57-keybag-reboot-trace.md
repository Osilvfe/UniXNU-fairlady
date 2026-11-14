# Run 57：保留 keybag 原始错误与重启请求

## 实机证据与当前边界

Run 56 照片 `2026-10-26-20-40-13-467.jpg` 的真实现场为
`keybagd[11] sc=55`。55 是 `reboot`；八帧经对应 Run 56 内核符号化后为：

```text
0xfffffff00b30cc84 native_vnode_rele_failure+0x50
0xfffffff00b30cb04 vnode_rele_internal+0x324
0xfffffff00b2f67a4 vnode_update_identity+0x2e8
0xfffffff00b30de88 vclean+0x1e4
0xfffffff00b30d390 vnode_reclaim_internal+0x10c
0xfffffff00b30d8d0 vflush+0x268
0xfffffff0056c8e8c 原始 APFS，内部函数名未解析
0xfffffff00b31a558 dounmount+0x180
```

因此上次 panic 发生在重启卸载文件系统的过程中。引用 underflow 是真实错误，
但不能据此断言它是触发启动失败的第一个错误。仅跳过该检查会掩盖重启原因。
本轮不修改 vnode 引用政策，也不禁止原来的 reboot/卸载流程。

**Run 57 是定位版，不是已修复 keybag、Data 或 vnode 生命周期的版本；尚无实机结果。**

## 核对实际 20H392 程序

从现有只读 OS 窗口提取原始 `/usr/libexec/keybagd`，未修改 userspace：

```text
275,504 bytes
SHA256 747271703b7aff98420ed23788a362716025506d8d0ba8c703fb78e5b3ec1b9b
```

`scripts/test-fairlady-keybag-init.py` 校验上述完整 hash 后执行原始 ARM64 指令，
外部服务明确使用合成依赖：

- AppleKeyStore 连接缺失时，原始 selector 14 包装器返回 `0xe00002bc`，
  初始化进入 fatality，原文为 `failed to load system bag`。
- 服务可连接但没有已加载的 system bag（合成 `0xe00002f0`），且磁盘 keybag 不存在时，
  进入不同的 `kb_load` fatality。
- fatality 的真实末尾指令传入 `reboot(0)`。反汇编也显示此前会输出
  `FATAL KEYBAG ERROR: ...`、`REBOOTING INTO RECOVERY MODE.`。
- 此版本识别真正的 `-apfs_shared_datavolume`，并跳过 `load_devicebag`；
  `apfs_shared_datavolume=1` 不等价。该参数没有加入 Run 57。

这些是确定的程序分支行为，不是实机 IOKit/stderr 抓包。
当前 15 组件镜像缺少 AppleKeyStore，且没有可写 Data，前者是强候选，后者也是后续必补项；
仍需保留实际错误来排除不同分支。不能套用上游另一版 iPadOS 的 allow-list 日志。
也没有启用上游 `AppleKeyStoreState` 离线无密钥服务来伪称安全存储已就绪。

## 本轮源码改动

源码补丁保存在 `patches/run57/zzzf-keybag-reboot-observer.patch`，
对应 controller 接线增量在 `patches/run57/controller-keybag-reboot-observer.patch`。
复用已启用的 `XNU_INIT_CACHE_TRACE && XNU_BOOT_PROGRESS` 门控，不改变配置、ADT 或启动参数。

1. 仅在进程名为 `keybagd`、系统调用为 `write`/`write_nocancel` 返回后记录。
   不限于 fd 1/2，因为 fatality 会自行打开 `/dev/console`。
2. 成功时只按真实返回的已接受长度进行额外 `copyin`，每次最多 256 字节，保留长写入的尾部。
   失败、零写入不读取用户缓冲区；返回长度异常、地址加法溢出和 copy 失败均显式记录。
   这是返回之后的有界用户缓冲区快照，不是锁定缓冲区后的原子设备传输证明。
3. framebuffer 仅缓存最后三个非空行，每行最多 95 字符尾部；控制字符规整，
   部分写入可跨调用拼接，跳过字节时丢弃旧的未完成行，避免伪造连续文本。
   普通运行不额外刷屏；panic 时显示 `KEYBAGD WRITES` 和最终 write 状态。
4. `reboot` 经过原始特权/MAC 检查、原始 panic-message copy 后，
   在 `reboot_kernel` 之前保存进程、PID、原始选项与可选 message 前缀。
   不多读非 `RB_PANIC` 的 msg 指针，不改变校验、分配失败、标志位、返回值或关机顺序。
5. panic 中显示 `REBOOT REQUEST`；有这类上下文时让出旧 cache-call 列表空间，
   仍保留 cache/hash 计数、首次 cache 错误、八帧栈和最近两个阶段。
   原有全屏、无 logo、从上向下覆盖、panic 后冻结保持。

新增 `kern_xxx.o` 编译开关，并将 observer 模式 stamp 升为 `1:1:2`，
切换时同时失效 `systemcalls.o`、`kern_xxx.o`，防止复用 bootstrap 的关闭态。
反向移除本轮补丁后，两份 XNU 源文件与 Run 56 逐字节相同。

## 构建与验证

使用独立 `out/run57-build`、相同 controller/XNU revision 与用户目录工具链。
从 Run 56 复制原始 feeds、下载缓存和既有外部头文件，没有复制旧 object。
第一次 bootstrap 留下编译记录，预期链接失败并要求 owner archive；
以原双卷窗口和原开发 owner key 重建 archive 后，最终源码 kernel 构建退出码 0。
未写手机分区，未写系统工具目录，旧镜像与历史源码保留。

本次重新 fetch 上游，`origin/main` 仍为 `ae687009348296e97e49ce6e925795044f363ce6`；
没有将不同环境的 shared-Data/无密钥状态样例当成当前故障的通用修复。

验证通过：

- 实际 observer 源码 C/ASan/UBSan 测试，四种 trace/progress 组合；
  accepted/partial/failed/zero write、非目标进程、超长返回、地址溢出、copy 失败、
  原始 reboot 特权/MAC 拒绝、分配失败及 message-copy 失败场景。
  内核依赖为显式主机 stub，不冒充实机执行。
- 实际 framebuffer renderer 的 1216×2640 完整 panic、keybag 输出和 reboot 上下文，
  无裁切；覆盖环形历史、分段行、长行、字节缺口、控制字符、panic 后冻结与初始化复位。
- 原始 panic/with-options/with-data、vnode failure hook、cache observer 回归。
  registered-port adapters/MIG、只读联合根及失败矩阵、owner manifest 正控和 12 个拒绝场景通过。
  4 项 ADT、13 项配置、12 项 kernel feature、7 项 trust/打包测试通过。
- 实际两个 object 的编译记录均为 trace=1、progress=1。
  最终 ARM64 指令确实调用 `boot_progress_keybag_write`、`boot_progress_reboot`，
  后者之后仍调用原始 `reboot_kernel`。
- 原 15 个 Apple 预链接组件、30,259 个 bindings；原生非空可执行段在预链接后逐字节保持。
- 独立解析实际 Android v4/gzip、提取全部 FAT 文件。相对 Run 56，只有 `kernel.macho` 改变。
  Run 36 Shim、正确 fairlady RELEASE UEFI FD、原厂 DTB、boot signature 全部逐字节相同。
  原始 20H392 trust、512 MiB ADT、无 probe=12/无 spam 的参数不变，FAT32 只读检查通过。
- 固定 DarwinBoot 的真实 ARM64 ADT parser 接受当前树并拒绝三个异常窗口；
  不冒充 UEFI allocator 实机验证。

记录：`out/run57-analysis/{keybag-init,trace-inputs,container-validation,firmware-parser}.json`，
`reboot.instructions`、`syscall.instructions`、`tests.log`，以及 `out/run57-image/boot.json`。
预链接五项资格仍为 false，本轮 `hardware_tested=false`、`root_cause_fixed=false`。

## 产物与反馈

```text
source kernel SHA256
55bdd802115bf328bdf1e735777e73b7e43cd4e2309efad11ad166afea9256fc

prelinked kernel SHA256
34cdf555a31db4f59c0b53bdafaa18d4968bb56e0cc5cc0298dd360fc860a4c8

UniXNU-fairlady-run57-keybag-reboot-trace-boot.img
80,654,336 bytes
SHA256 7d5f2c1a2b0141d037ada5f404c062c3b8d752a16adf9e75066138efa1aaeed3
```

镜像位于父目录。只由用户手动临时启动，不 flash：

```sh
fastboot boot UniXNU-fairlady-run57-keybag-reboot-trace-boot.img
```

优先拍全 `REBOOT REQUEST`、`KEYBAGD WRITES`（尤其 `FATAL KEYBAG ERROR`）和原始 panic。
仍可能出现相同 vnode panic；本轮目的是保留被它掩盖的前置错误，不宣称启动又越过一步。
如果没有输出或 copy 失败，也请保留 write 状态。若自然重启，说明原始关机路径继续执行，
不能把它当成启动成功。下一步按真实错误完善服务/Data 输入，再单独处理 vnode parent 生命周期。

## 后续实机结果：已采到真正的前置错误

照片 `2026-10-26-21-26-17-680.jpg` 确认：

```text
REBOOT REQUEST keybagd[11] opt=0x0
write sc=397 fd=3 C=0 ret=30 captured=30 copy=0
MKB_INIT: Rebooting...
FATAL KEYBAG ERROR: failed to load system bag
REBOOTING INTO RECOVERY MODE.
```

随后仍在相同卸载/parent-release 栈触发 vnode panic。由此确认重启前已有 keybag 初始化错误，
不是仅凭 stat 日志猜测。该错误与当前缺失完整 keystore 环境及原始程序的受控分支结果吻合；
照片并未直接采集 selector 14 的返回码，不把离线的 `0xe00002bc` 写成实机返回值。
用户明确允许先推进无 SEP、仅 RAM 写入的环境。下一轮见 [Run 58](run58-ephemeral-data.md)。
