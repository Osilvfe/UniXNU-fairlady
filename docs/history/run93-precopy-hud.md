# Run93：首帧之前的完整 HUD 与真实 RPC 返回值

## Run92 实机回执（2026-10-29 17:39–17:40）

本轮依据 Downloads 中四张原图，均可确认 `RUN92 / 21H461` 标识：

| 照片 | alive（十六进制） | DISPLAY open | 方法跟踪 | 旧 ABI17 行 |
| --- | --- | --- | --- | --- |
| `17-39-34-312.jpg` | `23` | `0/0 rc=NA` | `M=0/0 s=0 p=0 rc=NA` | `rpc=0 sel=0 rc=ffffffff` |
| `17-40-05-973.jpg` | `41` | `4/4 rc=0` | `M=12/12 s=8 p=4 rc=0` | `rpc=12 sel=8 rc=0` |
| `17-40-13-180.jpg` | `48` | `4/4 rc=0` | `M=18/18 s=50 p=4 rc=e00002c7` | `rpc=18 sel=50 rc=0` |
| `17-40-44-822.jpg` | `67` | `5/5 rc=0` | `M=18/18 s=50 p=4 rc=e00002c7` | `rpc=18 sel=50 rc=0` |

后两图的客户端名分别为 MobileGestalt / PerfPowerServices 的截断显示。`V=0/0 v=0`，
copy 字段受到反光遮挡，不记录猜测的完整数值。BB/SB 的名字退出计数为 X=0 E=0，
未见 panic；不能由此判定它们已经正常启动。MCM n 到达 4096 是原观测的有界上限，
不能据固定计数证明死锁。`[XNU] bsd_init: calling bsd_utaskbootstrap` 是保留的最后 stage，
已有后续用户态客户端调用，不能把它当作仍卡在该内核调用的证据。

这四张图没有证明首帧提交、Data 初始化完成、LS seeding 完成或非空白 UI。
`pages` 从 `9af2` 降至 `344a`，仅记录内存可用页下降，不凭单一数字断定 OOM。

## 已确认的两处观测错误

1. Run92 的 `scanout_overlay()` 要求 `scanout_owned=1`；只有真正准备 scanout 才进入这个状态。
   未提交首帧时只有旧普通面板，完整的 Data/LS/UI/ACT 面板根本不会出现。
   让用户等待 HUD，实际上让诊断依赖尚未达成的显示里程碑，这是上一轮测试指引的遗漏。
2. IOUserClient 的三个 `native_legacy_rpc_observed()` 位于 `callExternalMethod()` 之前。
   旧 `ABI17 rc=0` 是过滤阶段的结果，不是设备方法结果；与同图实际方法跟踪的
   `e00002c7` 并不矛盾，不能当作 selector 50 成功。

`0xe00002c7` 是 `kIOReturnUnsupported`，但本轮未证明 selector 50 是阻塞图形启动的必需调用。
不因此添加成功替身或恢复旧 iOS16 转换器；下一步先取到此前被隐藏的服务/Data 状态。

## 源码改动

- 隔离 Run92 控制台源码，新增默认关闭的 `XNU_FAIRLADY_EARLY_HUD`，仅 Run93 编译时设为1。
  完整 14 行 HUD 可在首帧前绘制，不设置 scanout_owned，不增加复制/retirement 计数。
- 普通面板不再同时绘制旧 DISPLAY/ABI/MCM 行，避免与紧凑 HUD 相互覆盖；保留顶部版本/存活计数。
  root 事件仍真实记录并在 panic 回放，不让旧固定 ROOT 行覆盖 HUD。
- 原有 copy/overlay 原子门、无变化不重画、复制后重画、panic/fault 优先级不变。
- 在真实源码的三个调用路径中将 RPC 观察移至 `callExternalMethod()` 之后，记录最终 ret；
  过滤失败也原样记录，不改变方法是否执行、返回值、权限或任何用户态/显示后端行为。
- 只重编 BootProgress.o 与 IOUserClient.cpo，完整重链接后预链接相同的28个原始组件。
  其他链接输入逐项验哈希，仍无二进制内核指令 patch 或 Apple 用户态指令 fixup。

## 产物

```text
artifacts/current/run93/UniXNU-fairlady-run93-precopy-hud-boot.img
83,374,080 bytes
SHA256 87e799a62a2281478717e30a25d89d6e08b923f5598249fae9160e18dac713e2
```

继续使用 `artifacts/current/run92/unixnu-root-21H461.img`，SHA256 为
`fd43ee7035ce185ce4215ac93fdc006fd784a54b3b7442e21457c226cbe03093`。
若已刷入该根盘，不必重刷 unixnu；本轮未操作手机。不能搭配旧 20H392 根盘。

正确 Run36 Shim/UEFI/DTB/Android header 模板不变。trust、ADT、启动参数及 RAM seed 与
Run92 逐字节相同，真实 owned memory 仍512 MiB，物理写入关闭、无 SEP、RAM Data 重启丢失。
已有签名策略、真实 Sandbox 和 keystore 边界不变；没有为 selector 50 伪造成功。

## 验证与记录

```sh
python patches/run93/build.py
python patches/run93/test.py
python drivers/BootProgress/Test/early-alignment.py out/current/run93/build/fairlady/kernel/kernel.macho --report out/current/run93/analysis/early-source-alignment.json
python drivers/BootProgress/Test/early-alignment.py out/current/run93/prelink/kernel.prelinked.macho --report out/current/run93/analysis/early-prelink-alignment.json
python patches/run93/verify.py
```

ASan/UBSan 直接执行新控制台源：首帧前 copy=0/ffffffff 时已可读到 Data/LS，owner/gate/复制
计数未被伪造；960/1216/360 三种宽度、14行限界、静默行抑制、复制门、异常与 panic 冻结通过。
旧 panic fixture 的普通面板断言不再适用，保留真实 panic 字体解码和 fault 数据不被修改的断言。
三个实际 dispatch 尾部单测覆盖设备返回 Unsupported、过滤拒绝与成功，均保持真实返回值。
源内核与最终预链接的 MMU-off 实际指令对齐均通过；最终 boot 独立回读，固件链与四项
非内核 FAT 文件和 Run92 一致。发布前验证报告为 `out/current/run93/analysis/`；当时尚未实机验证，
后续十图回执见下节。

预链接五项资格仍为 false，不宣称修复 UI 或完成服务启动。

## 下一张照片

启动进度监测器后即应看到 `HUD copy=…`，不必再等复制或黑屏切换。
请拍完整 14 行，优先保留 `21H461 DATA RAM`、`LS`/`ACT`、`ABI17` 与 UI 进程行。
`ABI17 rc` 这轮才表示方法调用结果；copy=0 仍有 HUD 是预期行为，不是伪造显示进展。

## Run93 实机补记：2026-10-29 18:05–18:07

用户提供十张照片；首轮读取三张后原路径暂时不可用，用户重新放回后已备份并**核对全部十张**。
原图保存在 `out/current/run93/analysis/photos-1805/`，逐图哈希、人工转录和符号化报告为
`out/current/run93/analysis/hardware-20261029-1805.json`。没有用缺失照片推补地址。

全部可见 `RUN93 / 21H461`，完整 HUD 在 copy=0 时已可读，确认提前显示修正有效。
各图均为 `21H461 DATA RAM s=4 e=0 init=205 W=OFF`：同版205项初始 var 已完成，
物理 Data 写入仍关闭。这不等于 LS 数据库建成，也不等于全部 APFS 元数据已等价恢复。

| 照片末尾 | alive（hex） | pass | LS sc / live / hard | 实际 RPC：次数 / selector / rc |
| --- | --- | --- | --- | --- |
| `18-05-44-618` | `5` | 1 | 0 / 0 / 0 | 0 / 0 / ffffffff |
| `18-06-06-723` | `1a` | 5 | 0 / 0 / 0 | 0 / 0 / ffffffff |
| `18-06-10-650` | `1e` | 6 | 0 / 0 / 0 | 0 / 0 / ffffffff |
| `18-06-14-761` | `22` | 7 | 36 / 0 / 0 | 0 / 0 / ffffffff |
| `18-06-26-270` | `2d` | 9 | 599 / 1 / 0 | 11 / 74 / e00002c7 |
| `18-06-36-480` | `37` | 11 | 843 / 3 / 0 | 12 / 8 / 0 |
| `18-06-51-863` | `46` | 15 | 1059 / 5 / 0 | 18 / 50 / e00002c7 |
| `18-07-02-597` | `50` | 17 | 1065 / 7 / 0 | 18 / 50 / e00002c7 |
| `18-07-13-245` | `5b` | 19 | 1065 / 7 / 0 | 18 / 50 / e00002c7 |
| `18-07-21-974` | `63` | 21 | 1096 / 9 / 0 | 18 / 50 / e00002c7 |

所有图 `copy=0/ffffffff retire=0 sample=?:0 n=0`；没有 transfer、source sample 或非空白首帧证据。
`ffffffff` 仍是尚无复制结果，不是本轮复制失败码。selector8真实返回0，74/50真实返回 Unsupported，
但仅凭这个面板尚不能把某个可选查询定为 UI 阻塞根因，更不能用成功替身修复。

### 同版栈与实际执行活动

使用原始21H461 SystemOS 中的 main cache 与 `.symbols`，核对 main UUID
`590d839a82d230f1a17d0cc053420f73`、配套 symbols UUID
`a1a859a2479c31998a34f4afbd808cf5`；两者所有原始 CodeDirectory 16K 代码页哈希均匹配
（29＋41777页）。沿用照片中的 PID95/slide=`0x1302c000`，返回地址减4后查表，
未套用旧20H392地址。报告标明是最近局部符号，未验证所有函数边界；大偏移不当作精确函数身份。

- ACT #1 的 b4/b12 分别经过 CoreFoundation bundle/localization 路径和 LS persistent-store
  初始化/清理路径，ENOENT 是 `CoreServices.framework/en.lproj/ms.lproj`。
- ACT #2 b12 直接落在 `MIFilesystemScanner _scanAppsDirectory:withError:` 与
  `MIFileManager enumerateURLsForItemsInDirectoryAtURL:ignoreSymlinks:withBlock:`。
  ACTPATH 为 `ClarityCamera.app/SystemExtensions` 返回 ENOENT；同图更新的 FS 是
  `open_nocancel /Applications/ClarityCamera.app e=0 r=4`。后者成功打开实际应用目录，
  二者不是同一操作，不能把 ACT 的旧错误套到新 FS 上。
- ACT #3 b4/b12 包括 ManagedConfiguration 读取设置、LS application restrictions 接收设置通知；
  ACT #4 b4 包括 `needsCheckIn`、`effectiveBoolValueForSetting:outAsk:`、`isFeatureAllowed`。
  `MCMeta.plist` 的 ENOENT 仍是策略元数据探测，未见应创建空 plist 的依据。
- LS 主线程两张 b4 重复落在 `[_LSInstallProgressService beginListening]` 初始化 block / dispatch once。
  XNU 的 syscall375 已对照源码确认为 `kevent_id`。缺少这两次完整 b0，不从一个中段栈
  宣称已证明永久 seeding-group 死锁或精确等待对象。
- 候选 LW3 b12 有真实 MCM/MI bundle-container 调用；LW5 b4 有
  `CFPREFERENCES_IS_WAITING_FOR_USER_CFPREFSD` 和偏好读取路径。这表明还存在容器/偏好服务等待，
  不是已经证明 cfprefsd 缺失、崩溃或永久不回应。不同 pass 的 LW 是不同线程样本，不拼接。

本批没有同一 ACT 的完整四页（b0/b8 缺失）。但 sc/live/ACT generation 均增长，
已经足够证明观察区间内 lsd 有真实扫描与设置处理执行者，不能把主线程等待称为整个进程已停死。
pass17–19短暂停在1065，随后增至1096，也不能只用中间静止画面判断永久阻塞。

IN 始终 absent，仅说明五秒探针未采到对应名字，不证明 installd 是根因。
当前编译的 role 面板只选择 LS/IN，**不选择 BB/SB/RB**；不能用此面板推断三者已启动或不存在。
`b=` 来自 dyld image-array 第一项，未锁定为主可执行文件；PID95不变时它的变化不是重启证据。
末图 pages=`3427`，较早期减少，但无 panic/退出/OOM 现场，不据此关闭 jetsam或虚报内存。

### 分析复跑与下一步

7z 可直接抽取 main，但 `.symbols` 是 ZBM-rsrc，原生7z不支持直接解码。保留其 ResourceFork/
decmpfs sidecar，使用只驻宿主的 `valentinogrande/zbitmap`，revision
`c44cdc8a6719f5e6576f854ff93e2e8d2477650e`，11项单测＋1项文档测试通过后解码。
解码结果685817856字节，SHA256
`1126abcd7cbb76957c489ed5a1e2b7bd278b1758bb5b0ff26c32d220480f0b37`；随后独立核对上面的
原始代码页哈希及符号 UUID。它不进入 boot/root，也未改 Apple 用户态或第三方解码源码。
只抽 main/symbols，不恢复重复的完整 SystemOS 解包树。

```sh
python patches/run93/analyze-hardware.py
```

此外已验证错误 UUID 与改动的 main 代码页均被拒绝，分析脚本语法检查通过。
可复跑人工转录留在 `patches/run93/hardware-20261029-1805.json`；截图未提供的栈页不补猜。

用户已在这组照片后重启，稍后补测。下一次**先复用 Run93 和同一21H461根盘**，
在同一次启动运行数分钟后拍最新完整 HUD，确认 LS 是否继续推进、出现 HARD/EXIT 或 copy。
新启动需重新读取 PID/cache slide，不能沿用本次栈值。若长期不变，优先核对完整等待栈与
容器/用户 cfprefsd 的真实依赖，而非再加全屏日志、跳过 seeding 或创建空数据库。
本轮只做离线分析与记录，没有重编新 boot、重复下载用户态或操作手机。

## 长时补测：2026-10-29 18:41–18:50

四张原图及随后补发的一张均已备份并核对，目录为
`out/current/run93/analysis/photos-1841/`。18:48原图仅旋转后辅助阅读，报告哈希仍取原 JPG。
这次是**另一轮启动**，PID98、cache slide=`0x04dd0000`；不能复用上一组 PID95 的 slide。

| 照片 | alive（hex / 约秒） | pass | sc / drop / live | ACT generation / 捕获pass |
| --- | --- | --- | --- | --- |
| 18:41:04 | b1 / 177 | 37 | 3658 / 3124 / 22 | 7 / 34 |
| 18:43:14 | 130 / 304 | 63 | 5029 / 4476 / 41 | 13 / 60 |
| 18:46:27 | 1ea / 490 | 101 | 6321 / 5748 / 61 | 21 / 99 |
| 18:48:22 | 25a / 602 | 124 | 8581 / 8005 / 64 | 23 / 111 |
| 18:50:09 | 2c2 / 706 | 146 | 46944 / 46368 / 64 | 23 / 111 |

五图均 `copy=0/ffffffff retire=0 sample=?:0 n=0`，RPC18/selector50/Unsupported，
Data初始化205项成功，hard=0、IN absent，无可见 panic/LS EXIT。约12分钟仍无首帧证据。

### 已确认仍有扫描执行者，也已取得明确 seeding waiter

对同版原始 main/symbols 重新验证代码页、UUID，并使用新 slide 符号化：

- ACT7 b12 有 `MILaunchServicesDatabaseGatherer performGatherWithError:` 及
  `LSServer_LSEnumerateAndRegisterAllBundles` 的 block，路径是 Messages 插件的
  `embedded.mobileprovision` 返回 ENOENT。与最新 FS 成功打开插件目录不是同一操作。
- ACT13 b12 是 `MIFilesystemScanner performScanWithError:` / `_scanAppsDirectory:` / 目录枚举，
  成功打开 `/Applications/Screen Time.app/Screen Time`；ACT21 b8仍是应用目录扫描，
  成功打开 NewDeviceSetupUIService 的可执行文件。
- ACT23 b4/b12 是 `MIBundle _validateWithError:` / `infoPlistSubset` / CFBundle 与应用扫描，
  `open_nocancel /Applications/Setup.app e=0 r=4`，不是 Setup 启动失败。
- 18:48 LS b0 的 dispatch_sync 等待直接落在
  `-[_LSInstallProgressService performJournalRecovery]+0x54`；其他照片的 LS b4仍是
  beginListening 初始化 block。它不是仅凭 kevent_id 就可判为正常空闲的主循环。
- **18:48 同一张图的 LW2 b0 已明确给出：**

```text
__dispatch_group_wait_slow +0x30
___LAUNCH_SERVICES_CLIENTS_ARE_WAITING_FOR_THE_DATABASE_TO_FINISH_SEEDING__ +0x1c
-[LSDatabaseBlockingFetchClient getServerStoreBlockingWithCompletionHandler:] +0x58
___NSXPCCONNECTION_IS_CALLING_OUT_TO_EXPORTED_OBJECT_S1__ +0x8
```

因此本次不再只是猜测 LS 等待对象：有客户端处理线程明确等待数据库 seeding 完成。
但实际扫描执行者同时存在，不能由 waiter 推导闭环死锁；也不能由应用路径换了几个名字
推算百分比或保证剩余启动时间。不同 pass 的主线程/worker页仍是独立快照，不拼成一次原子栈。

### 修正长时观测的解读

Run93 沿用 `LSD_LIVE_LIMIT=64`。达到512个 warm＋64个 live样本后，普通路径读取及 ACT
捕获停止；`sc` 与 `drop` 仍在每次选中的 lsd syscall 返回后计数，有限的 hard-error通道另行保留。
因此最后两张 `FS=/Applications/Setup.app`、`ACT #23 at=111` **是旧样本，不是实时路径**。
末图显示pass146，ACT已旧35个pass（worker约5秒一次）；不能声称卡在Setup.app。
每图 `sc=512+drop+live` 均独立核对一致。

602→706秒期间 sc 增加38363：可以确认 lsd 继续产生选中调用，不是整个进程完全停止。
但没有同期新路径/实际调用栈，无法区分有用的后续扫描与重试循环，不能据调用量暴增
宣称 seeding 已越过或图形很快会出现。hard=0仅覆盖选中路径 syscall，不覆盖所有 write/
ftruncate/fsync；仍不能据它排除32 MiB Data空间、提交或其他I/O问题。pages有回升也有下降，
未取得OOM或jetsam现场，不把可用页变化当作内存根因。

本次长时补测已经达到目的：**不应继续只让用户拍同一个过期路径，或无期限等待计数变化。**
下一次源码诊断应保留有界内存/低频采样，在长时阶段仍周期取得新执行者及存储结果，
并明确显示样本年龄/预算耗尽；随后区分冷扫描耗时、重试与真实提交失败。
不扩大扫描绘屏、跳过 seeding、伪造数据库完成、创建空 plist或把 Unsupported改成成功。
这不证明显示驱动已合格，也不证明 LS 是首帧之前唯一剩余障碍。

本次未重编boot、未改手机或根盘。新增五图人工转录及复跑命令：

```sh
python patches/run93/analyze-hardware.py --input patches/run93/hardware-20261029-1841.json
```

结果为 `out/current/run93/analysis/hardware-20261029-1841.json`；默认旧十图分析回归及语法检查通过。
