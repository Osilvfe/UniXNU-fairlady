# fairlady 文档索引与当前交接

更新到 2026-10-29 Run92 同版配套 boot；最近实测 boot 仍为 Run90。继续工作先读本页，再读相应单轮记录。
本页是现状汇总；各轮发布时的报告保持原样，后续实机结果另行注明。

## 当前状态

- 设备：OnePlus 15T / fairlady，SM8850；不是已成功 USB 启动或进入 UI 的系统。
- 实际根盘：iOS 16.7.16 / 20H392；源码 XNU 10063.141.1 与原始预链接组件来自 iPadOS 17.7.11 / 21H461，不能假定 ABI 全兼容。
- **21H461 用户态与 Run92 配套 boot 已生成，未刷入/实测**：`../out/dual_sys/21H461/unixnu-root-21H461.img`，约 8.74 GiB，配合 `UniXNU-fairlady-run92-21H461-boot.img`。它是 iPadOS，不是 iPhone 恢复包；不能与旧 Run90/20H392 混搭。新 boot 恢复原生17接口、同版初始 var 与独立 RAM Data，正确 UEFI 不变。见 [Run91](run91-matched-userland.md)、[Run92](run92-matched-boot.md)。
- 最近实机证据：Run90 的 `2026-10-29-14-34-47-292.jpg`。用户确认强制重启后，DATA s=2 init=3 g=0/0 p=19cc w=f4a e=0/0，已有 overlay 与 APFS 完成 marker 均恢复；不等于任意断电安全或 LS 数据库已提交。显示仍为 B:0，未见非空白 UI。
- **原始 Apple APFS 可写 RAM Data 持续工作**：`stage=4 status=0 RO=0 ready=1 writes=0x7c failures=0 dirs=0x20`。原始 keybagd 仍输出 ephemeral 跳过初始化，Run 59 已越过 tzinit/status=2 的旧停止点；未直接采到 tzinit 的退出状态。
- 历史实机 panic：**Run 62 已越过 watchdog 服务发现/open，但 PMU discovery 仍 BRK**。`service=1 open=3 check=0 close=2 reject=0`，PC 归一到 `0x10000b82c`。同图 RAM Data 为 stage=4、status=0、RO=0、ready=1、writes=0x71、failures=0、dirs=0x20；不是当前停止点。
- Run 63 已试启动，用户文字反馈超过 100 秒仍在 exec，认为同步绘屏拖慢进度；没有新的 panic/PC 证据，不能据此判定服务已正常退出。整数 PMU 属性与 22 行 panic 方案见 [Run 63](run63-pmu-compact.md)。
- Run 64 已试启动，用户文字反馈到 `11a` 仍只有存活计数、无新信息；若为顶部计数则约 282 秒。尚无新 panic/PC 或服务健康证据。静默 exec 行为见 [Run 64](run64-quiet-exec.md)。
- Run 65 已试启动：用户文字反馈 `DISPLAY stage=10 clients=1 ... status=ffffffff` 持续不变。backend 已启动并进入一次客户端请求；尚未确认打开返回或首帧。`ffffffff` 是 transfer 初始值，不是已证实的复制错误。见 [Run 65](run65-gop-display.md)。
- Run 66 已实测：`17-29-55-066.jpg` 确认 `open=1/1 rc=0`、`IOMFB_FDR_[89] t=0 F=1/0`、`M=0/0 ... V=0/0 v=0`。打开者为 FDR 辅助程序前缀，不能当成合成器；copy 字段有反光。没有打开内部卡死的证据，但旧调用观测仍有盲区。见 [Run 66](run66-display-trace.md)。
- Run 67 已实测：SB 名字对应的 PID 为 `210→213→246`，后期 BB PID=244；尚不能证明是 crash/重启，因为 fork 会继承名字。`LD p=211` 是采样误选，不能当成 PID 1 更换。BB 的 `s=9` 为 WAIT|UNINT，不是终止；原始 cache 对照显示采样点位于 dyld ObjC 修正代码。没有首帧或退出原因证据。见 [Run 67](run67-ui-state.md)。
- **Run 68 已实测**：首次 SpringBoard 名字退出为 PID 25、`st=5 ns=2 c=5`（SIGTRAP）；首次 backboardd 名字退出为 PID 56、`st=6 ns=2 c=6`（SIGABRT），同 PID 曾采到 PPID=1。末图 BB/SB 的 X/E 分别为 14/14、26/26，XP 为 184/0；计数是十进制。首次失败属于 SIGNAL，后续原因未逐条保留。LD 已正确取 PID 1，尚无首帧证据。见 [Run 68 实机补记](run68-ui-exit.md#run-68-实机补记2026-10-27)。
- **Run 69 已反馈早期停滞**：用户看到 UniXNU 顶部绿色交接标记，未见 XNU 首行。实际链接指令中，新增 `ui_fault_claims` 在仅 4 字节对齐的地址上被合并为 8 字节清零，MMU 关闭路径存在对齐错误；异常处理重入初始化时也会再次命中。此前主机测试未覆盖这条物理入口路径。见 [Run 69 补记](run69-ui-fault.md#run-69-实机补记与-run-70-勘误)。
- **Run 70 已实测越过入口回归**：SB PID 25 在 FrontBoardServices 的 `-[FBSDisplayMonitor _initWithBookendObserver:transformer:]+0x488` 执行 BRK，原指令、ESR、PC 和本次 slide 匹配；该块引用 `failed to find the main CADisplay`。BB PID 56 经 libc++abi/ObjC terminate → abort → pthread_kill 退出，异常类型和 reason 仍未捕获。本图 open=0/0、RPC=0，尚无首帧。见 [Run 70 补记](run70-entry-alignment.md#run-70-实机补记2026-10-27-2135)。
- **Run 71 已实测**：原始 CF 崩溃注释确认 NSURL 的 nil 路径异常，采集正常工作；尚不能仅据此区分资源、容器或其他路径来源。构建与采集边界见 [Run 71](run71-bb-reason.md)。
- **Run 72 已实测**：固定抛出栈采集有效，确认系统容器缓存路径为空；主程序调用点为原始 `0x10001d854`。见 [Run 72 补记](run72-throw-origin.md#run-72-实机补记)。
- **Run 73 已实测**：两个与原盘一致的服务目录没有解除本次异常，保留为基础初始化，不再宣称其为根因；CM X=0/E=0 无法判断服务健康。见 [Run 73 补记](run73-service-homes.md#实机补记)。
- **Run 74 已实测**：捕获原始容器错误 `51=XPC_INVALID_REPLY`，原库分支对应连接失效；不是 errno 或目录缺失证据。CM PID 64 只证实执行过 SVC，未证实服务就绪。BB 仍是系统容器路径异常，SB 仍缺 main CADisplay。见 [Run 74 实机补记](run74-container-error.md#run-74-实机补记2026-10-28)。
- **Run 75 已实测**：CM PID 64、UM PID 83 均为 UID 0，主线程在同一正常 CFRunLoop/mach_msg2 收消息等待；不证明服务就绪或相互死锁。CS 未出现，容器错误 51 未解除。见 [Run 75 实机补记](run75-service-state.md#run-75-实机补记2026-10-28)。
- **Run 76 已实测**：CM 的普通 userListener 对象非空、永久错误监听为空，UUID/槽读取成功；三线程中没有取得符合条件的 C1/C2，不能当作无后台线程。错误 51 未解除，尚无 XPC/首帧成功证据。见 [Run 76 补记](run76-container-workers.md#run-76-实机补记2026-10-28)。
- **Run 77 已实测**：正确软件身份保留，但原错误 51 与归一化调用点仍在，不能将身份遗漏当作唯一根因；没有 UI 首帧证据。见 [Run 77 补记](run77-ios-identity.md#run-77-实机补记2026-10-28)。
- **Run 78 已实测**：原用户态运行且没有初始化失败 panic，启用的 197 项初始化已返回成功；原错误 51 未解除。保留真实原始 initial-var 与 POSIX 修正，不再将目录作为猜测主线。见 [Run 78 补记](run78-initial-var.md#run-78-实机补记2026-10-28)。
- **Run 79 已实测**：原版 lookup 错误 159、cancel=3、peer=0、send port=0 已取得；服务名不是 `.system`。软件身份与 initial-var 不能解除缺失 Sandbox 检查接口。尚无 UI 首帧。见 [Run 79 补记](run79-xpc-reason.md#run-79-实机补记2026-10-28-1348)。
- **Run 80 已实测**：已越过必需 Sandbox 注册校验，BB 实际打开显示；旧 159/51 样本未再捕获，但不能宣称所有容器请求成功。新停止点为 watchdog open 和 SB 的 MKB 事件服务匹配；显示方法已有 BadArgument，未改写成功。见 [Run 80 补记](run80-sandbox-policy.md#run-80-实机补记2026-10-28-14431444)。
- **Run 81 已实测**：约 39→93 秒两图无 panic、BB/SB 名字退出或首错；显示方法增长至 3040 次，最后 selector 5/74 仍 BadArgument，无首帧证据。不能据此宣称完整 watchdog/MKB 功能通过。见 [Run 81 补记](run81-native-services.md#run-81-实机补记2026-10-28-15281529)。
- **Run 82 已实测**：后图 `ABI5 n=2560 map=0 reject=2560`，首拒绝 `byte=0 value=869965bf`；较早 `n=0` 不是后来的停止点。基础转换确实阻挡了有时间戳的提交，未伪造成功。见 [Run 82 补记](run82-display-wire.md#run-82-实机补记2026-10-28-1634)。
- **Run 83 已反馈黑屏**：最后可见 `ABI5 n=0`、`ABI74 n=x`，不把旧面板计数或黑屏直接当作转换/复制通过。七个原位时间戳源码映射仍保留。见 [Run 83 补记](run83-display-timestamps.md#run-83-实机补记黑屏文字回执)。
- **Run 84 已实测**：三次 ABI 转换均未被拒绝，最近返回 0；copy/retirement 均有三次观察，最近 source sample 为 `B:0`。仍无非空白 UI 首帧，下一步检查提交方而不是扩大 wire 字段。见 [Run 84 补记](run84-scanout-hud.md#run-84-实机补记2026-10-28-1748)。
- **Run 85 已实测**：未捕获 BB/SB 名字退出；SB 主线程及 BB/RB 候选工作线程等待 LaunchServices 的 `getServerStoreBlockingWithCompletionHandler:`，原调用指令与 selector 已核对。RB 主线程是 CFRunLoop 消息等待；BB 主线程 TH_RUN 的零 PC 是未采寄存器，不是异常。尚未证明持续死锁、数据库损坏或 RBS handshake 失败。见 [Run 85 实机补记](run85-ui-waits.md#run-85-实机补记2026-10-28-1822)。
- **Run 86 已实测**：四页已齐。lsd PID 97/UID 501 主线程的安装进度初始化等待、LW1 的 `_LSDatabaseGetSeedingGroup`→dispatch_group_wait(-1) 已按原指令核对；pass 20→23，sc 1949→1964，cap 固定 512，无 LS EXIT。尚未采到 seeding 执行线程及最终依赖失败原因，也未证明闭环死锁。见 [Run 86 实机补记](run86-lsd-diagnostic.md#run-86-实机补记2026-10-28-1953)。
- **Run 87 已实测**：视频给出同一 `ACT #3` 的完整四页。lsd 实际线程正在通过 InstalledContentLibrary/MIFilesystemScanner 枚举 `/Applications` 并注册内置内容，成功打开 Coverage Details.app；sc 954→1953、live 5→12、hard=0，观察区间并非无执行者的 seeding group 闭环死锁。后续 MCMeta.plist ENOENT 是 ManagedConfiguration 存在性探测，不能当根因。IN 始终 absent，尚未到 MobileInstallation 同步阶段；Run 78 已重建同版原始 initial-var，但 RAM Data 不保留运行后生成的 LS 数据库，因此每次启动仍可能重做冷扫描。完成时间与非空白 UI 仍未证实。见 [Run 87 实机补记](run87-seeding-activity.md#实机补记2026-10-28-2150)。
- 已核对上游 Pong 的 services33–35，以及用户指出的一加 13T 第 39 次完整记录：两者都有实机 UI 证据，但系统版本、内存和服务策略不同，不能将其补丁或成功原因直接套到本机。对照表见 [Run 85 上游记录](run85-ui-waits.md#上游记录与本机差异)。
- **Run 88 已实测**：STORE RO s=2 g=0/0 h=1 z=1，窗口 LBA 0x762bafe、0x2002 块的布局、首尾读取及前后 GPT CRC 通过。源码仍关闭物理写入/同步；未证明整个窗口为空、FUA 或持久恢复。lsd 正在打开 MobileSMS 文件，copy/retire=3/3、最新 sample=B:0，尚未证明 seeding 完成。见 [Run 88 实机补记](run88-store-readonly.md#实机补记2026-10-29-1222)。
- **Run 89 已实测**：STORE RO s=2 done=2002/2002 nz=0 g=0/0 bad=none，33562624 字节候选窗口全部观察为零，前后 GPT CRC 通过；物理写入仍关闭。lsd 正在打开 LegacyPoster.appex，copy/retire=5/5、最新 sample=B:0，尚未证明 seeding 完成或出现非空白 UI。见 [Run 89 实机补记](run89-store-fullscan.md#实机补记2026-10-29-1300)。
- **Run90 首次写入与一次强制重启恢复已实测**：14:26 s=3 init=2，14:34 s=2 init=3，均 g=0/0 e=0/0。专用 unixnu 限定窗口保持不变，逻辑 Data 仍为 32 MiB；没有正常重启路径。存储验收闭环不等于显示突破，应回到 LS 数据库完成和 UI 服务关键路径。见 [Run90 强制重启补记](run90-persistent-data.md#实机补记2026-10-29-1434强制重启后恢复)。
- 无 SEP、无密码/加密保护、不改签名或根盘校验、不使用 keystore 状态替身；Run90 的限定窗口持久化已有一次强制重启恢复证据，但不宣称任意断电一致性或 LS 数据库完成。Run92 同版对照改用独立 RAM Data，不访问旧 overlay。
- 预链接五项资格仍为 false；硬件已观察到的进展不等于全面资格通过。不能宣称修好 launchd、进入桌面或具备日常使用条件。

已核对本机原始 mount：确有读取 `/chosen/boot-manifest-hash` 失败的分支，
而 Run 54 ADT 未提供属性、源码发布开关为 0。Run 55 复用上游双卷认证后的发布实现。
Run 57 已定位到 `keybagd` 的原始 system bag 失败；不能只修次生 vnode panic 后让设备无提示重启。
Run 58 已确认真实 Apple APFS 挂载、RAM 写入及 ephemeral 分支；后续 userspace 仍需逐步验证。
原始 20H392 程序的两条失败路径及 `-apfs_shared_datavolume` 行为已做受控指令测试；
该参数会跳过初始化加载，不等于补齐 SEP 或密钥；Run 58 在用户确认的临时环境中显式使用。
没有抓到本机 mount stderr；原始指令离线测试和上游不同系统的实测不能冒充本机抓包。

## 当前镜像与不变项

已实测的回归组合仍是 Run90＋20H392；Run92 是新的未实测同版候选，必须配 Run91 的 21H461 根盘。
Run92 boot SHA256 为 `2065f5baa77eef9a074d57b5037b55146c38c8a6c439de0b38652dc9d7f6bda5`。
其 Data 仅驻 RAM，不访问旧 overlay；刷写新根盘仍可能擦除整个 unixnu，切换前先确认备份/恢复方案。
新用户态 SHA256 为 `fd43ee7035ce185ce4215ac93fdc006fd784a54b3b7442e21457c226cbe03093`，
不能用 `fastboot boot` 启动，也不能先刷入后继续使用旧 UUID/trust/Data 的 Run90。

镜像在父目录 `/home/osilvfe/Documents/dev/UEFI/`：

```text
UniXNU-fairlady-run90-persistent-data-boot.img
76,881,920 bytes
SHA256 d50d02159d988f6bb9a6052940ca63483024fcbb2d315c9e52ec3ddf98b52fac
```

仅允许用户手动 `fastboot boot` 临时测试；不 flash、代理不自动操作手机，保留旧镜像。
Run90 启动后会写专用 unixnu 的限定窗口，不写根镜像/GPT/Android userdata。相对 Run89 仅 kernel 与 persist=1→2 改变，reserve 仍为 1024；seed、ADT、原 initial-var 输入、native 服务、真实 Sandbox/AppleMatch、显示对象、trust 和正确固件链不变。首次 `s=3 init=2` 与强制重启后 `s=2 init=3` 均已实测，但还没有非空白 UI。
正常日志不额外刷屏；panic 优先保留首错、PC/FP 与当前状态，keybag 只在有重启请求时显示，异常长文本有行数预算。

| 固定输入 | SHA256 / 约束 |
| --- | --- |
| Run 36 外层基线 | `8fc78049de1adce2b145ebfee318ce1839fb237b708216a40de38f82f89f03ea` |
| BootShim | `d5f4fee511a81b3c69c232734119ad3484651dcdda94b224f337dbb3bd7505e8` |
| UEFI FD | `a3d0dc3512330a134948cc1d69ad0fa30bc1acbdd804c0994901f03b31e1047b` |
| 原厂 DTB | `253694054ecc829efbf918552f3264f5da06fa991e41572ff0f5b8464400870b` |
| 原始 20H392 双 trust 模块 bundle | `eb1475f643f45a974ebd40596f6e2b1cdf40205d2ca3c6094d774886099399c3` |
| 原始 boot signature | 与 Run 36 逐字节相同 |
| 真实 owned window | 512 MiB；禁止伪报 `mem_size` 或禁用 jetsam |

继续保留全屏、无 logo、从上向下覆盖、panic 后冻结；不恢复逐条 syscall 刷屏。
保留 `native-ufs-root=1`；不恢复会主动 panic 的 `native-ufs-probe=12` 或 spam 开关。
Run 37/38 及标记 UNSAFE 的历史镜像禁止启动。不要用 Run 39 的旧内核 patch 方案替代当前源码构建。

## 生效与停用路径

| 项目 | 当前状态与出处 |
| --- | --- |
| 原生 4K/16K 签名 hash cache、PAN、架构 timer | 使用上游源码补丁；不对新内核运行绝对偏移 patcher |
| trust-cache runtime | 启用；[Run 46](run46-trust-cache-runtime.md)修复未初始化锁 |
| owner-init exec policy | 配置仍启用；[Run 47](run47-owner-init-exec-policy.md)。纠正原始 trust 输入后未再观察到 override，不将其记为已删除 |
| 双卷 UUID 参数化 | 保留 [Run 48 源码补丁](../../patches/archive/run48/zzzc-owner-volume-identities.patch)，不能用 sheng 的硬编码 UUID |
| owner cache carrier | **关闭**；早期假设未解决问题，不重新启用 |
| 只读联合根 | 启用上游 `XNU_OWNER_UNION_SYSTEMOS`，替代 carrier；[Run 50](run50-source-union-root.md) |
| 缓存观察 | [Run 49](run49-init-cache-trace.md)、Run 50 源码记录首错和目录结果；Run 53 清理旧调试噪声 |
| trust 输入 | [Run 51](run51-original-system-trust.md)纠正为匹配磁盘的原始 20H392 模块；不加入自制 hash，不改元数据 |
| UFS media probe | [Run 52](run52-no-media-panic.md)移除 probe=12；根启动未关闭 |
| owned memory / 日志 | [Run 53](run53-owned512-clean-log.md)：512 MiB 已实测；精简日志保留 |
| registered-port RPC | [Run 54](run54-ios16-mach-ports.md)：设备显式启用 iOS 16 旧数组 ABI，实机已越过原失败；默认关闭，不是双协议自动识别 |
| owner boot-manifest | [Run 55](run55-owner-boot-manifest.md)：启用上游实现；实机已越过 mount/status=66，但未采集运行时 digest 读回；不伪装 Apple personalization |
| vnode failure trace | [Run 56](run56-vnode-ref-trace.md)：已实测定位 keybagd/reboot 的卸载清理栈；不调整引用计数、不放行 VBAD、不屏蔽 panic |
| keybag / reboot observer | [Run 57](run57-keybag-reboot-trace.md)：目标进程 write 返回后的有界快照，授权 reboot 清理前记录原选项；仍不是服务/Data/vnode 修复 |
| 临时 Data / 软件 AES | [Run 58](run58-ephemeral-data.md)：原始 APFS 可写挂载、31 目录和 RAM 写入已实测；显式 persist=0，不提供硬件密钥 |
| 原始时区目录 | [Run 59](run59-timezone-parent.md)：0755 root:root 空目录补齐；实机 dirs=32 且越过旧停止点，未直接采到 tzinit 退出状态 |
| watchdogd / 绘屏开销 | [Run 60](run60-watchdog-trace.md)：现有断点 hook 的只读有界快照、字符屏障合并；Run 61 已实测命中 watchdogd 断点 |
| watchdogd / XNU 异常路径 | [Run 61](run61-ux-exception-trace.md)：固定版本、退出与 UX hook 已实测，PC/FP/原程序确认缺少 `IOWatchdog` 服务 |
| watchdogd / 源码兼容接口 | [Run 62](run62-watchdog-compat.md)：独立服务、仅用户态匹配别名、selector 0 关闭监控、仅 RAM 的启动阶段记录；实机已打开，PMU 匹配仍失败 |
| PMU 类型 / 单屏 panic | [Run 63](run63-pmu-compact.md)：OSNumber(1) 替换错误布尔值，补类型负控，当前现场重放 22 行；已试启动，后续停止点尚无新证据 |
| exec 绘屏开销 | [Run 64](run64-quiet-exec.md)：进程阶段只记录 RAM；实机只有计数，无新服务状态证据 |
| GOP / CPU 显示 | [Run 65](run65-gop-display.md)：实机 stage=10、client 请求=1；首帧未证实。Run 66 增加默认关闭、设备显式启用的源码调用观察，GPU 仍关闭 |
| 显示客户端 / UI 等待 | [Run 67](run67-ui-state.md)：Run 66 已证实 FDR 辅助程序打开成功，未观察到合成器提交；补过滤结果、ID 识别及隔离进程快照，不绕过等待或权限 |
| UI 退出原因 / 采样身份 | [Run 68](run68-ui-exit.md)：修正 PID 1 选择、显示父 PID，独立保留 BB/SB/XP 首次非零退出信息；不凭 PID 变化或内存下降断言 crash/jetsam |
| UI 故障 PC / 用户栈 | [Run 69](run69-ui-fault.md)：Run 68 已捕获首次 SIGNAL 退出，增加原始异常记录与同 PID 退出时的有界读取；固定 SB/BB 面板，保留异常和退出策略 |
| MMU 关闭时的初始化对齐 | [Run 70](run70-entry-alignment.md)：修正 Run 69 清零合并产生的未对齐 8 字节写入，检查最终 ARM64 物理入口；原有主机测试不足以证明早期入口可用 |
| backboardd 异常原因文本 | [Run 71](run71-bb-reason.md)：按准确 cache UUID 门控，普通退出时只读三个固定 v5 崩溃注释的 message/message2；不扫描堆，不改变原异常或签名策略 |
| 必需 Sandbox 策略 | [Run 80](run80-sandbox-policy.md)：已越过真实注册校验，BB 打开显示；Run 81 只对自有 watchdog 服务定向授权，不全局放行 |
| MKB 事件服务匹配 | [Run 81](run81-native-services.md)：仅匹配/普通通知入口，所有 state/crypto 用户客户端拒绝；实机未再捕获旧断点，不代表完整事件/状态功能 |
| iOS 16 显示 wire | [Run 82](run82-display-wire.md)基础转换实测拒绝时间戳；[Run 83](run83-display-timestamps.md)补七个原位槽，但黑屏未证实复制；[Run 84](run84-scanout-hud.md)补交接后 HUD，其他未知字段仍拒绝 |
| sheng 启动服务策略 | Run 58 增加独立门控，fairlady 关闭；不因 Data 启用而导入其禁用 watchdogd/服务策略 |
| 持久 Data | [Run90](run90-persistent-data.md)：专用窗口首次写入与一次强制重启恢复已实测；正常卸载路径、任意断电安全、LS 数据库提交及 UI 仍未证实 |

## 构建现场与保留项

设备目录为 `/home/osilvfe/Documents/dev/UEFI/UniXNU-fairlady`。
使用 `python out/linux-controller/unixnu`，不要用固定旧 pin 的设备 `./unixnu`。
controller HEAD 为 `eb4405b194dc9af57341a121f36fbf5ba6393b64`，**带必要的未提交修改**。
此前已 fetch 主仓库 `../UniXNU` 的 `origin/main` 到 `40d21cc65171c3a24faa130a2a8e899f85790485`，未将其自动替换为当前 controller。sheng 参考固定在 `08cde20edc3254ed6f7df8d0f5384fb887786e8f`；新 13T 与框架 fork 参考见 Run 75，Pong 最新参考与版本边界见 Run 79。

以下路径都相对设备目录，除注明 `../` 者外：

| 路径 | 用途与保留要求 |
| --- | --- |
| `out/linux-controller/` | controller、NativeUfs/CPU/平台修改、补丁接线；不能仅按 HEAD 重克隆替代 |
| `out/linux-toolchain/` | 用户目录专用 Clang、MIG、IIG、ld 等；不安装系统目录 |
| `out/run54-build/`、`out/run55-build/`、`out/run56-build/` | feeds、实际打补丁源码、外部头文件、编译记录、owner archive、日志与源内核 |
| `out/run41-prelink/kernel.prelinked.macho` | 已用的 PMGR 参考输入 |
| `out/ipsw/21H461/kernelcache.decompressed` | 原始组件与 PMGR ABI 输入 |
| `out/run51-analysis/20H392-original-system.bundle` | 必须显式传给打包器的原始 trust bundle；同时保留原始 IM4P 和官方 Manifest 核验材料 |
| `../out/dual_sys/unixnu-root-full.img`、同名 `.json` | 真实 OS/SystemOS 根盘及卷窗口，不是 FAT 启动 payload |
| `../out/dual_sys/21H461/unixnu-root-21H461.img`、同名 `.json` | 独立的同版用户态候选；未刷入，需配套新 boot 与隔离 Data，不可替代旧镜像后继续用 Run90 |
| `out/run91-analysis/`、`scripts/*fairlady-matched-userland.py` | 原始 BuildManifest/Restore、trust bundle、全量回读报告与可重复用户态构建/测试 |
| `patches/run92/`、`out/run92-analysis/`、`out/run92-image/boot.json` | 同版配套 boot、原生17接口、独立 RAM Data；源码/容器/主机回归报告，尚未实测 |
| `out/linux-build/fairlady/owner-policy/keys/` | 现有开发 owner key；私钥应安全保管，不提交、不公开 |
| `out/run54-{prelink,image,analysis}/`、`out/run55-{prelink,image,analysis}/` | 预链接、打包及独立容器核验报告；花括号是多目录简写 |
| `out/run56-{prelink,image,analysis}/` | 当前定位版对应内核与核验记录；新栈只能用该轮内核符号化 |
| `patches/run54/` | 可见目录中已保留本轮 XNU 源码补丁与 controller 接线增量，不依赖聊天记录 |
| `patches/run56/` | vnode 错误现场源码补丁与构建开关接线增量 |
| `out/run57-{build,prelink,image,analysis}/`、`patches/run57/` | 当前 keybag/reboot 定位版、原始程序分支测试、构建/容器报告、源码与接线增量 |
| `out/run58-{build,prelink,image,analysis,data}/`、`patches/run58/` | 最近实测的 RAM Data 版、种子与身份报告、原始挂载/目录/ABI 测试、源码接线；还需保留用户目录的 apfsprogs 工具包 |
| `out/run59-{build,prelink,image,analysis}/`、`patches/run59/` | 历史时区目录修正版；旧 Run 59 照片须用对应内核符号化，继续保留同一 Data 种子 |
| `out/run60-{build,prelink,image,analysis}/`、`patches/run60/` | watchdogd 断点定位版、当前使用的原始用户态程序与反汇编；源码全量差异针对设备 HEAD，不是新增 XNU 补丁 |
| `out/run61-{build,prelink,image,analysis}/`、`patches/run61/` | 最近实测的 Run 61；23:42 照片对应此轮内核，固定版本及异常 hook 位于 controller 源码补丁 |
| `out/run62-{build,prelink,image,analysis}/`、`patches/run62/`、`drivers/WatchdogCompat/` | 最近实测的源码兼容版；旧主机测试漏查 PMU value 类型，须结合 Run 63 勘误阅读；保留实际内核/对象以分析旧照片 |
| `out/run63-{build,prelink,image,analysis}/`、`patches/run63/` | 已试启动的整数 PMU/精简显示版；含类型负控、实际 framebuffer 解码与预览、独立镜像回读、源码增量和源码归档 |
| `out/run64-{build,prelink,image,analysis}/`、`patches/run64/` | 已试启动的 exec 静默版；保留原始构建记录、静默/冻结测试、实际对象反汇编、独立回读及源码归档 |
| `out/run65-{build,prelink,image,analysis}/`、`out/run65-display-reference/`、`patches/run65/` | GOP CPU 显示版及其构建 ABI 输入；实机已到 stage=10；保留原产物和归档 |
| `out/run66-{build,prelink,image,analysis}/`、`patches/run66/` | 客户端源码定位版；实机已确认打开成功；保留 17 条主机回归、原产物和源码归档 |
| `out/run67-{build,prelink,image,analysis}/`、`patches/run67/` | 已实测 UI 状态版；18 条主机检查、引用/锁/阻塞负控、实际 guards、原始组件哈希与 UEFI 拼接回读 |
| `out/run68-{build,prelink,image,analysis}/`、`patches/run68/` | 已实测退出原因版；原始缓存映射与匹配 UUID 的解压符号用于后续 PC 分析，Apple 数据不进入源码归档 |
| `out/run69-{build,prelink,image,analysis}/`、`patches/run69/` | 已反馈绿色交接处停滞的故障定位版；保留其原始对象与源码归档，供重现对齐错误及作为 Run 70 未改组件的链接输入 |
| `out/run70-{build,prelink,image,analysis}/`、`patches/run70/` | 已实测入口对齐修正版；21:35 照片使用其实际内核、故障记录和本次 cache slide 分析 |
| `out/run71-{build,prelink,image,analysis}/`、`patches/run71/` | 当前待测 BB 原因定位版；Run 70 照片与原始程序核对、版本门控只读诊断、24 条主机检查、早期入口及固定屏幕预算、源码归档 |

`out/` 被 Git 忽略，且当前 `docs/`、部分补丁/脚本仍未被 Git 跟踪。
**文件已落盘不等于已提交或已备份。** 本次不擅自提交、建分支或上传文件。
已有工作区可继续构建，但目前没有“全新 checkout 无额外现场输入即可一键复现”的承诺。
构建树中的设备组件是指向当前工作区的符号链接，不是单轮源码快照；分析旧照片须核对历史源码清单及实际编译产物，不能直接信任旧树里的组件路径。
清理任何 `out/` 前需另行保存带修改的 controller/组件、源码、原始输入及构建记录；
初轮 `out/linux-build` 的 manifest 不能冒充后续各轮全量快照。

## 阅读顺序与记录

当前入口：[Run92：同版配套 boot](run92-matched-boot.md) → [Run91：匹配用户态候选](run91-matched-userland.md) → [Run90：真实持久 Data](run90-persistent-data.md) → [Run89：完整窗口只读扫描](run89-store-fullscan.md) → [Run87：seeding 实际调用线程与安装服务采集](run87-seeding-activity.md)。

1. [Run 71：backboardd 异常原因](run71-bb-reason.md) → [Run 70：早期入口对齐修正](run70-entry-alignment.md) → [Run 69：UI 故障 PC 与用户栈](run69-ui-fault.md) → [Run 68：退出原因与实机信号](run68-ui-exit.md) → [Run 67：UI 进程与方法过滤](run67-ui-state.md) → [Run 66：客户端打开与提交定位](run66-display-trace.md) → [Run 65：GOP CPU 显示](run65-gop-display.md) → [Run 64：exec 阶段仅记录 RAM](run64-quiet-exec.md) → [Run 63：整数 PMU 匹配与单屏 panic](run63-pmu-compact.md) → [Run 62：最新实机结果与旧测试勘误](run62-watchdog-compat.md) → [Run 61：实机 PC/栈与根因](run61-ux-exception-trace.md) → [Run 60：watchdogd 断点定位](run60-watchdog-trace.md) → [Run 59：时区目录修复](run59-timezone-parent.md) → [Run 58：可写 RAM Data](run58-ephemeral-data.md)。
2. [Run 54：ABI 修复、最近实机结果与构建入口](run54-ios16-mach-ports.md)；[Run 53：真实内存与日志清理](run53-owned512-clean-log.md)。
3. [Run 51：原始信任输入纠正](run51-original-system-trust.md) → [Run 52：主动 probe panic](run52-no-media-panic.md)。
4. [Run 49：源码 observer](run49-init-cache-trace.md) → [Run 50：只读联合根](run50-source-union-root.md)。
5. [Linux 工具链与首轮历史构建](linux-source-build.md)、[Run 40 源码预链接](run40-source-prelink.md)。
6. 历史回归根因：[Run 36 签名](launchd-cache-signature-run36.md)、[Run 37 撤回审计](run37-regression.md)、[Run 38 拼接审计](run38-boot-chain-audit.md)。

本页与单轮文档有冲突时，先查实际文件、哈希和带日期的实机证据，不沿用历史“下一步”命令盲目回退。
