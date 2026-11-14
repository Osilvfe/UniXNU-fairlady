# Run 62：源码 watchdog 接口与启动阶段记录

## 后续实机结果与勘误（2026-10-27）

照片 `2026-10-27-14-36-48-733.jpg` 明确显示 `/ RUN62`，兼容服务已发布，
`service=1 open=3 check=0 close=2 reject=0`。原始 watchdogd 已越过服务发现及 type=1 open，
但仍在 PMU discovery 执行 BRK，**尚未进入 selector 0，也没有正常退出**。
首个断点 PC `0x10036d82c` 减去 slide `0x362000` 为 `0x10000b82c`；
FP `0x10036bbb0`、`0x100369498` 同样归一到 PMU helper 的调用链。

下文发布时将匹配字典写成 `IOPMUPrimary=true` 是错误的。Run 63 重新解码原程序的
chained fixups：字典 value 的 isa 绑定到 `_OBJC_CLASS_$_NSConstantIntegerNumber`，
编码为 `i`，值为整数 `1`，不是 CFBoolean。Run 62 源码却发布 OSBoolean(true)，
而 XNU 的 IOPropertyMatch 不将 OSNumber 与 OSBoolean 视作相等。
旧主机替身只检查了字典 key，没有检查 value 类型，又直接返回 PMU 服务存在，
因此之前的 exit(0) 报告不能证明真实匹配可用。Run 63 补上类型解码、实际 XNU
相等比较函数测试及旧布尔值负控；后续见 [Run 63](run63-pmu-compact.md)。

同图 RAM Data 为 `stage=4 status=0 RO=0 ready=1 writes=0x71 failures=0 dirs=0x20`，
owned memory 仍为 512 MiB。以下正文是 Run 62 发布时的构建记录，待测措辞不代表当前状态。

## 实机根因与上游状态

Run 61 照片 `2026-10-26-23-42-40-576.jpg` 已确认实际镜像版本，两个 watchdogd 进程的
不同 slide 都归一到 `0x10000b1d8`。原始 20H392 程序在那里因找不到 `IOWatchdog` 服务执行
`__os_crash` 和 BRK #1。原始调用链、PC 与 FP 证据见 [Run 61](run61-ux-exception-trace.md)。

本轮已 fetch 上游，`origin/main=ae687009348296e97e49ce6e925795044f363ce6`。
上游组件目录没有现成的 watchdog 兼容组件；cheeseburger 记录仍停在 SIGTRAP 待定位。
上游的关闭 watchdogd 策略不适用于当前源码接口修复路线。

## 源码行为

新增 `drivers/WatchdogCompat/NativeWatchdogCompat.cpp` 和独立 archive builder。
fairlady 显式启用 `CONFIG_XNU_NATIVE_WATCHDOG_COMPAT=y`；其他配置默认关闭。
IOResources/IOBSD personality 使用独立 IOMatchCategory，发布 `NativeWatchdogCompat`。

原始 AppleARMWatchdogTimer 作为 APFS 依赖仍在预链接闭包中，已有 `IOWatchdog` 元类。
因此源码类保持独立名称，仅在 XNU 的用户态匹配入口
`IOTaskRegistryCompatibilityMatching` 将 `IOWatchdog` 查询转换为 `NativeWatchdogCompat`。
最终 `IOService.cpp` 与 Run 61 逐字节相同，内核里的服务查询不经过该别名。

兼容接口有如下边界：

- `IOServiceOpen` 只接受管理员、type=1；其余请求拒绝。
- selector 0 接受零 scalar 输入、一个 scalar 输出和空 struct，返回 success、output=0。
- 其他 selector 和非法参数均拒绝；不实现 checkin、panic、重新启用监控或硬件测试。
- 属性明确记录 `HardwareWatchdogAvailable=false`、`HardwarePMUAvailable=false`、
  `UserspaceMonitoringEnabled=false`，没有 MMIO、计时器或硬件寄存器访问。

完整执行原程序又发现一项必要依赖：main 在 selector 0 前先查询
`IOService + IOPropertyMatch{IOPMUPrimary=true}`，原生关闭分支还写入
`IOPMUBootStage=0xff`。缺失这个记录接口会在 `0x10000b82c` 再次 BRK。
早期离线测试将这两个内部函数作为 stub，覆盖范围不够，本轮已纠正。

兼容服务提供这个**启动阶段记录接口**：`IOPMUPrimary=true` 表示该 ABI 的匹配属性，
不代表具备物理 PMU。`setProperties` 仅接受管理员提交的单个 OSNumber 属性
`IOPMUBootStage=0xff`，记录仅留在 IORegistry/RAM。其他键、类型、值、批量属性和
PMU 操作拒绝。当前没有硬件 watchdog 保护或 PMU 功能，也没有持久化启动阶段存储。

原始 watchdogd、launchd、签名与关键进程失败策略保持原样。原程序按返回值选择
`userspace monitoring disabled`，更新启动阶段、sleep(2)、exit(0)。这个调用链已在主机上
执行原始指令验证；实机行为仍待测试。

## 回归与实际构建核验

- 真实驱动源码的主机替身测试覆盖启动失败、权限/type、用户客户端创建失败时的释放、
  selector 输出与拒绝、属性约束和 clientClose；ASan/UBSan/Werror 检查通过。
- 原始 20H392 watchdogd 指令测试执行了连接、PMU 查询、selector 0、关闭分支、
  `IOPMUBootStage=0xff` 和 exit(0)。PMU 缺失负控保留原生 BRK `0x10000b82c`。
  IOKit/CF/Objective-C 外部接口及日志由主机替身提供，不是完整 iOS 运行。
- 从实际打补丁 XNU 提取用户匹配函数，分别以开关 0/1 编译执行；无关匹配和分配失败
  保持原行为。两个开关均经过主机路径验证。
- 最终 `IOUserClient.cpo.json` 与 `KernelConfigTables.cpo.json` 都含
  `XNU_NATIVE_WATCHDOG_COMPAT=1`，实际 IOUserClient 对象包含别名，最终内核含全部诊断符号。
  构建脚本只保留一次 IOUserClient flags 赋值，避免 display 的后续赋值覆盖本开关。
- personality 补丁在重建前先逆序撤回，再顺序应用，解决与 native-aes personality 的
  重叠上下文；最终完整构建退出码为 0，重复构建已通过。
- 现有 console、user-trap、真实 panic 入口、15 项配置、5 项 ADT、12 项内核特征、
  7 项 trust 回归及 owner boot-set 正控/12 个拒绝场景均通过。
- 实际镜像提取的 FAT32 只读检查、APFS seed 的 apfsck 返回 0；正确 RELEASE loader 的
  ARM64 ADT parser 接受 512 MiB window 和 RAMDisk 占位符，拒绝三个非法 window。

新屏幕标题固定为 `/ RUN62`，panic 中显示服务/open/check/close/reject、RAM 启动阶段记录
和单独保留的 watchdogd 退出状态。正常运行不新增逐次接口刷屏；全屏覆盖和 panic 冻结保留。

## 构建现场

使用已有 dirty controller 与用户目录工具链，源码内核在 `out/run62-build` 独立构建。
与之前各轮一样，bootstrap 缺 archive 的预期错误不是最终链接结果；还需为新树构建
匹配实际 OS/SystemOS 的签名 VerifiedRoot archive，保留现有 owner key。
完整现场保留要求见 [交接页](status-through-run92.md)。

现有树继续构建的入口：

```sh
export UNIXNU_DEVICE="$PWD"
export UNIXNU_TOOLCHAIN="$PWD/out/linux-toolchain"
export XNU_PMGR_REFERENCE="$PWD/out/run41-prelink/kernel.prelinked.macho"
export XNU_PMGR_ORIGINAL="$PWD/out/ipsw/21H461/kernelcache.decompressed"
export PATH="$HOME/.local/bin:$PATH"
python out/linux-controller/unixnu kernel --out out/run62-build -j 8
```

预链接命令保存为 `out/run62-analysis/prelink-command.json`，闭包仍为 15 个原始 21H461
组件和 30,259 个 bindings，原始可执行段哈希与 Run 61 一致，AMFI initializer 不变。
五项预链接资格仍全部为 false；不将受控候选标记为已资格内核。

封装继续使用 Run 36 外层基线，512 MiB owned window、原始 20H392 双 trust、Run 58 的
32 MiB APFS RAM Data、ADT 与参数均不变。独立回读确认，与 Run 61 的全部 FAT 文件相比，
仅 `EFI/UniXNU/Payloads/kernel.macho` 改变。正确 fairlady RELEASE UEFI、Shim、原厂 DTB 和
boot signature 逐字节相同。继续保留 `sheng-pmgr=2`、`native-ufs-diagnostics=1`、
`-apfs_shared_datavolume`、`sheng-data-persist=0`；没有恢复 spam 或 probe=12。

## 产物与实测重点

```text
source kernel SHA256
c30ba80855843babd72db1f30e6fd6d462299b08edbdb15afefc748a8b3000a7

prelinked kernel SHA256
2b0c2d0fdece057ea62b5da07675bf23e7b252830d79047a82f70d892b256e01

UniXNU-fairlady-run62-watchdog-compat-boot.img
75,051,008 bytes
SHA256 f9fde7787b4c6c8a4aed64cc2b172a190054729c5ce44568ec271acbd8e09e95
```

在父目录临时启动，保留旧镜像：

```sh
fastboot boot UniXNU-fairlady-run62-watchdog-compat-boot.img
```

本轮尚未实测，不 flash。下一次画面先确认 `/ RUN62`。若发生新的 panic，重点记录
`WATCHDOG COMPAT` 区域与新的 MESSAGE：预期 service/open/check 为非零，bootstage last=0xff，
watchdogd exit status=0；reject 是否为零取决于有无其他客户端请求。主机测试不等于已越过
实机 watchdogd，也不代表已进入 UI。

证据在 `out/run62-analysis/`：`watchdogd-disabled-path.json`、`source-integration.json`、
`container-validation.json`、`firmware-parser.json`、`owner-boot-manifest.json`、
`{source,prelink}-features.json`、`verify-container.py` 与 FAT/APFS 检查日志。
源码及 controller 保存边界见 `patches/run62/README.md`。
