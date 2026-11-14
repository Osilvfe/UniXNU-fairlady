# Run 53：真实 owned window 请求 512 MiB，精简日志

## 当前证据

Run 52 已准备完成 42 个原生 signing-block hash blob，并到达 `.42.dyldlinkedit`。
panic 是内存压力下 jetsam 无可杀进程，available pages=3190；UFS failures=0，
没有记录到 cache I/O、签名注册或映射首错。这不是旧的 EBADEXEC、EPERM 或 UFS 探针停止。

从 Run 52 镜像本体提取的 ADT，`/chosen/darwinboot-memory-size=0x10000000`。
虽然 board.toml 的 dram_size 是 512 MiB，真正控制 loader 分配的 owned_memory_size
仍为 256 MiB。源码内核的预链接映射跨度约 127 MiB，剩余预算还需容纳 VM、驱动、
hash side tables 和文件处理工作区；不能仅凭手机物理 RAM 容量断言 XNU 已能使用它们。

上游也有 native-4K 256 MiB 的同类 jetsam 负控和实际 512 MiB 的完整缓存预检记录。
这些是参考，不替代本机实测，也不证明不存在其他内存峰值或泄漏。

## Run 53 实机回报

`2026-10-26-17-33-54-448.jpg` 同时显示 handoff/kernel=0x20000000，
因此这次手机已观察到实际 512 MiB handoff，不再只有 ADT 请求证据。
ready=0x2b（43 个 blob），available=0x10c25、critical=0x1999，UFS failures=0。
新的退出原因是 namespace 7 / subcode 1：`could not set up inheritance port`。
原始 launchd 已走到主程序中的 `mach_ports_register()` 失败分支；
末尾时区路径 ENOENT 不是该消息的直接来源。后续 ABI 修复见 Run 54。
旧构建报告中的 hardware_tested=false 保持其发布时状态，不冒充 Run 54 的硬件验证。

## 修复范围

`board.toml` 的 owned_memory_size 与 ADT CLI 默认改为 512 MiB。
`make-fairlady-adt.py` 先验证旧 sidecar 能由现有源码逐字节重建，再用相同随机种子、
root UUID、trust-map 和设备信息生成新树。独立解析确认只变更一个属性：

```text
/device-tree/chosen/darwinboot-memory-size
0x10000000 -> 0x20000000
```

不是直接修改 XNU 的 mem_size 或伪报内存。既有 DarwinBoot 的 AllocateWindow 先从
UEFI ConventionalMemory 找到真实连续窗口，AllocatePages 成功后才将同一尺寸写入
boot_args.MemorySize/MemorySizeActual；失败应留在固件并拒绝 handoff。
固定 UEFI FD 不变，不能为了让配置通过而访问未分配 RAM。

同次固件构建的 DarwinBoot PE 组件 SHA256 为
`74d7ff2781bdfd051adeed13512315233619e9ba0d0ac1d898497ac5124535ed`。
`test-fairlady-owned-memory.py` 执行其实际 ARM64 AdtNode 指令：原始 256 MiB 与新
512 MiB 树都被完整接受，三个越界/未对齐负控被拒绝。该测试不调用 UEFI allocator，
因此报告仍为 actual_uefi_allocation_observed=false，需实机确认实际分配。

没有禁用 jetsam，没有修改内存压力阈值、原生 hash 逻辑或签名结果；新旧源码内核的
`cs_native4k_prepare` 实际机器指令逐字节相同，保留上游大文件 IO_NOCACHE 逻辑。

## 日志清理

- 移除 `-enable_kprintf_spam`，保留 `-v` 与必要 UFS 错误诊断。
- 去掉已稳定的 GIC/PPI、MPIDR、SP/FP、MMU 寄存器和重复 panic-handler 输出。
- 保留 panic 原文、caller、阶段回放、真正的异常 ESR/PC/FAR、存储读数和缓存首错。
- 新增实际 boot_args handoff bytes、kernel mem_size、free/wired/available/critical pages。
- 状态标题改为 `INIT CACHE`，不再绑定旧 Run 编号。
- 正常运行仅刷新紧凑心跳和 available pages，不逐个 syscall 刷屏；全屏、无 logo、
  从上向下覆盖不变。panic 后仍冻结日志。

## 构建与验证

独立 `out/run53-build` 从干净 feed 重编源码，不复制旧 object。owner policy、两个
原始 20H392 trust 模块、15 个原始预链接组件与 30,259 个 bindings 保持。

- 真实 framebuffer/panic entry 的 C/ASan/UBSan 测试通过，包含 512 MiB handoff 和页面计数，
  1216×2640 长 panic/长路径没有裁切；实际 ARM64 archive 也成功编译、链接。
- 4 项 ADT、7 项 trust/打包、9 项配置、12 项内核特征测试通过；实际 observer 与联合根
  的正/负控通过。没有调用旧绝对偏移内核 patcher。
- 独立解析实际 Android v4/gzip，Shim、UEFI FD、原厂 DTB、boot signature 不变。
- 独立提取全部 FAT 文件，与 Run 52 相比，仅 kernel、ADT 和 unixnu.toml 内容不同；
  原始 trust bundle 完全相同，启动参数恰好少了 spam 开关。
- FAT32 检查通过；新内核低于 128 MiB 读取上限，独立提取与预链接输入一致。
- 五项 prelink 资格仍为 false，新镜像 hardware_tested=false。

```text
source kernel SHA256
a4300c2188a8ea2f57083bf2a29fcf6264bf94de69335e1aca63aa4ce3a0ef3c

prelinked kernel SHA256
83dbf3fd0e1405532cc01cbe10a335b7087f514d5613c44cd94934efce25ea71

UniXNU-fairlady-run53-owned512-clean-log-boot.img
80654336 bytes
SHA256 aeb2bdacce1f87c16ee1eb53e0e4aa6899d231fe9404fc185f025682e67c426d
```

只临时启动，不写分区：

```sh
fastboot boot UniXNU-fairlady-run53-owned512-clean-log-boot.img
```

请保留 `MEMORY`、`INIT CACHE` 和新 panic/最后阶段。预计 handoff/kernel bytes
应体现 0x20000000；若 loader 拒绝分配，请拍固件错误，不放宽分配检查。
若仍 jetsam，先使用实际页面水位和所处 cache 对象定位，不继续盲目扩大内存或禁用保护。
