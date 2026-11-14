# Run 87：seeding 实际调用线程与安装服务采集

## 实机依据与本轮目标

[Run 86 的四张照片](run86-lsd-diagnostic.md#run-86-实机补记2026-10-28-1953)
确认 lsd 的安装进度初始化正在等数据库 seeding group；尚未采到实际执行 seeding 的线程。
原路径读取预算已耗尽，屏幕上的 ENOENT plist 是早期样本，不能解释后来的阻塞。

原始 CoreServices 的 seeding 路径创建 LSDatabaseBuilder，调用
`createAndSeedLocalDatabase:`、`seedCryptexContentIfNeeded:`；另一完成块调用
`_LSServer_SyncWithMobileInstallation`。因此本轮同时观察 installd，尚不能认定它是根因。

本轮是源码诊断版，尚未实机测试，也未修复 seeding 等待。保留现有 20H392 用户态、
21H461 组件、正确 UEFI、ADT、参数、签名、真实 Sandbox/AppleMatch、512 MiB owned RAM
及 32 MiB RAM Data 种子。没有创建 plist/数据库占位、修改服务权限、跳过 group 等待或伪造 XPC 成功。
用户态与内核的版本统一仍需单独推进；本轮未更换根盘或写入设备分区。

## 源码变化与限额

新增默认关闭的 `XNU_FAIRLADY_LSD_ACTIVITY`，与本轮显式启用的
`XNU_FAIRLADY_UI_ROLE_PROBE`、`XNU_FAIRLADY_LSD_TRACE` 配合使用。

- `LsdTrace.h` 保留前 512 次选中路径 syscall 的采集；其后每次新发布的进程探测快照
  最多取一个 live 样本，累计最多 64 次。另保留最多 16 次指定 hard error 样本，
  包括 warmup 时出现的 EPERM/EIO/EACCES/ENOSPC/EROFS/EDQUOT。
  每次路径读取仍最多 192 字节，总量有界；限额全部耗尽后记录仍可能变旧。
- `LsdActivityTrace.h` 在原 syscall 返回观察点，从实际调用线程的
  `find_user_regs(current_thread())` 读取保存的用户 PC，最多读 16 对 FP 链，记录
  PID、syscall、原错误、cache slide、匹配路径、发布 pass 和 generation。
  不改参数、寄存器或返回值。用户 copyin 在 IRQ 锁外，可能阻塞，不能称零开销。
  非等待 capturing gate 避免并发采集覆盖；普通样本保持四个发布 pass，hard error 可提前替换。
- `UiProcessProbe.c` 的活动配置只采 LS/LW（lsd）及 IN/IW（installd），替换此前 CM/SB 面板。
  独立五秒 worker、引用/map 生命周期、try-lock、前 16 个线程表项和每栈 16 帧限制保留。
  候选 worker 不一定是 seeding 线程；名字可能由 fork 继承。
- installd 名字退出单独保留首个失败 PID/status/namespace/code。

本轮复用 Run 86 的 `systemcalls.o` 及其已验证源码 hook，只重编 console/probe，随后完整链接、
预链接和打包。没有新增二进制指令 patch。当前实现沿用单核假设，不宣称 SMP 资格。

## 十四行 HUD 与采集方法

1. 原 copy/retire 与最新 source sample。
2. 原 ABI5 计数与结果。
3. LS syscall warmup/drop/live/hard、probe pass/page/worker；已捕获退出时显示 LS EXIT。
4. `FS`：最近采到的选中路径操作。
5. `HARD`：首个指定 hard error；没有时沿用 DBERR/FSERR。首错不自动等于根因。
6. LS 主线程身份、状态与 cache slide。
7. LS 主线程分页栈。
8. LW 候选工作线程分页栈。
9. IN 主线程身份、状态与 cache slide。
10. IN 主线程分页栈。
11. IW 候选工作线程分页栈。
12. `ACT #generation p=PID sc=编号 e=错误 n=帧数/读取错误 pc=PC +=slide at=pass`。
13. 同 generation 的 `ACT b0/b4/b8/b12`，每页四个地址。
14. 同 generation 的 `ACTPATH` 路径尾部；如捕获安装服务失败退出，优先显示 IN EXIT。

请拍完整十四行，优先提供同一 `ACT #generation` 的 b0、b4、b8、b12 四页，
或录制清晰的 20–30 秒视频。ACT 页相对其捕获 pass 轮换，不一定与摘要 pg 同相。
不要把不同 generation 的页拼成同一条栈。FS 是最新路径，可能与保持中的 ACT 不同；
ACTPATH 才与该 ACT 匹配。`ACT #0` 尚未捕获时的零地址不是崩溃。
若出现 HARD、IN EXIT、LS EXIT 或 panic，保留完整屏幕。

原 SB/BB 首错仍优先显示。区域仍为 x12/y168、最多 80 列十四行、高 392 像素，
整块重绘上限 376320 次对齐像素写入（1216×2640 的约 11.72%）。
空闲只重画变化行，真实 copy 后才强制重画；没有逐 syscall 绘屏或新增 IOSurface 扫描。

## 已完成验证与现场保留

- 实际 LS/IN probe 与实际 syscall-thread observer 的 ASan/UBSan：筛选、引用/锁、
  512/64/16 限额、hard 首错、四页保持、采集争用、坏/缺失/循环 FP、退出首错、panic/reset。
- 四种实际 HUD 配置（3/12/14/14 行），1216/960/360 宽度，精确绘制边界、字符解码、
  未变化抑制、copy 重画、异常/退出优先级与 panic；原十一项 console 回归通过。
- 原 wire、timestamp setter/ingest/store、dispatch 正负对照通过；源内核与最终 prelink 的
  MMU-off 物理入口对齐通过。
- 独立 Android/FAT 回读确认只改变 kernel；原固件链、trust、种子、内存及 28 组件保留。
  原 GOP、adapter、wire bridge、bindings 对象逐字节相同，archive 无重复成员，
  无早期 memset/memcpy/bzero/stack helper 引入，源码和复用输入哈希一致。

构建与检查入口见 `patches/run87/README.md`；报告在 `out/run87-analysis/`。
改前归档为 `out/run86-analysis/source-snapshot-before-run87.tar.gz`，本轮归档为
`out/run87-analysis/source-snapshot.tar.gz`。仍依赖历史对象和用户目录工具链，
不宣称全新 checkout 即可复现；归档不包含 Apple 原始系统数据或私钥。

## 实机补记：2026-10-28 21:50

用户提供约 37.45 秒视频 `2026-10-28-21-50-20-146.mp4`。从每秒两帧的只读提取中，
筛出同一 `ACT #3` 的 b0/b4/b8/b12 四页；清晰合成图保存在
`out/run87-analysis/video-215020/generation3-pages.jpg`。原视频在帧提取后已不在给定路径，
因此报告只记录派生帧哈希，不虚构原视频哈希。

本次最重要的结论是：**观察区间内 seeding group 并非无执行者的闭环死锁，
lsd 的实际 seeding 工作线程正在运行。**

`ACT #3` 在 pass 15 捕获 PID 97 的 syscall 398（`open_nocancel`），`e=0 r=4`，
路径为 `/Applications/Coverage Details.app`，16 帧全部读取成功。按屏幕 cache slide
`0x203b8000` 和匹配的 20H392 cache UUID 符号化后，完整调用链包含：

```text
open_nocancel → opendir → CFIterateDirectory → CFBundleGetBundleVersionForURL
→ CFBundleCreate → registerSingleMIDict → dispatch_sync
→ LSServer_LSRegisterICLItem → LSServer_LSEnumerateAndRegisterAllBundles
→ ICLWorkspace enumerateBuiltInSystemContent
→ MIFilesystemScanner _scanAppsDirectory
→ MIFileManager enumerateURLsForItemsInDirectory
```

这证明 Run 86 看到的 group waiter 正在等待实际的内置系统内容枚举/注册，而不是已经证明的
永久死锁。视频内 selected syscall 从 954 增至 1953，live 样本从 5 增至 12，
pass 14 增至 21；中间存在明显突发处理，工作并未停住。lsd 未捕获名字退出。

`ACT #4` 在 pass 19 捕获 syscall 338（`stat64`）对
`Library/ConfigurationProfiles/PublicInfo/MCMeta.plist` 返回 ENOENT。已取得的 b4–b11
落在 ManagedConfiguration、CoreServices 的 `isFeatureAllowed` 及 dispatch_sync 路径。
这是配置元数据的存在性探测；`hard=0`，不能据此创建空 plist、放宽权限或判断数据库损坏。

pass 14–21 的 IN 面板始终为 absent，未捕获 installd 名字退出。当前实际栈表明扫描由 lsd
本身通过 InstalledContentLibrary 执行；尚未走到后续 MobileInstallation 同步阶段，
因此这段视频既不证明 installd 缺失是根因，也不证明后续依赖一定可用。

显示侧 copy/retire 从 3 增至 7，ABI5 map 同步增长、reject=0、rc=0；可见样本仍为 B:0，
没有非空白首帧证据。主线程/候选 waiter 与 Run 86 相符，但实际调用线程的新证据优先：
当前主要耗时是没有既存 LaunchServices 数据库时的冷启动扫描。

这里修正“只有目录骨架”的说法：Run 78 已在每次挂载后从同版 20H392 原盘重建
197 项初始 `/private/var`（160 目录、36 文件、一个链接），逻辑内容、POSIX mode/UID/GID
已实机越过初始化；这与一加 13T 上游复制同版原始 `private/var` 的原则相同。
两者都没有预置运行后生成的 LaunchServices 数据库，因此 RAM Data 重启丢失后仍可能重新冷扫描。
本机实现尚未重建原 APFS 的 ACL、xattr、BSD flags、时间戳和物理压缩布局；当前视频没有证据
把这些差异定为扫描缓慢或失败的原因。

视频未覆盖完成点，不能给出总耗时或宣称 seeding 已成功。下一步应先让同一次启动继续运行，
观察 LS syscall 是否最终收敛、IN 是否出现以及 UI 是否产生非空白 sample。若要避免每次重扫，
上游通用路线是让 Data 使用经过设备验证的持久 store，保留首次启动生成的数据库；
另一条更稳妥的回归路线是用 macOS 直接制作包含同版原始 `private/var` 的完整 APFS seed，
用于补齐当前未保留的 APFS 元数据，但它本身仍不会凭空提供已生成的 LS 数据库。

逐帧转录、地址和符号化结果在
`out/run87-analysis/hardware-20261028-215020.json`；复跑：

```sh
python out/run87-analysis/analyze-video-215020.py
```

## 上游方法对照

截至 2026-10-28 检查的 UniXNU 文档和一加 13T 最新记录，没有针对 lsd seeding group、
LaunchServices plist 或 `.csstore` 的返回值绕过，也没有创建空数据库占位。

- 一加 13T 的已验证界面路线使用统一的 21H461 内核/用户态，macOS `hdiutil` 创建 1 GiB
  稀疏 APFS RAM Data，逐项复制同版 OS 的 `private/var`（排除 `staged_system_apps`），
  保留 uid/gid、mode 和符号链接，再打包成 PackedRAMDisk；每次重启恢复同一初始种子。
- 当前上游脚本还清除 MobileGestalt 缓存、创建容器目录并可写 Skip Setup 偏好；这些用于身份、
  容器和 Setup 流程，不是 LaunchServices 冷扫描的专用修复。它也临时停用若干缺少硬件后端的任务，
  本机不应整套照搬。
- UniXNU 通用文档支持把 Data seed 扩展到 3–1024 GiB，并通过设备验证后的 UFS 尾部窗口
  开启持久 store；`sheng-data-persist=1` 只验证窗口，`=2` 才允许写入。
  该能力目前是 sheng 路线，fairlady 需要单独验证范围、FUA、恢复和越界保护后才能启用。
- 本机 Run 78 已恢复更多同版初始条目（197 项、589907 字节），但物理 seed 仅 32 MiB，
  用户态为 20H392、内核和大部分预链接组件为 21H461。上游成功案例的最大结构差异仍是版本统一，
  其次才是 Data 容量、完整 APFS 元数据和持久化。

因此，上游证据支持“正常完成首次 seeding 并保留结果”，不支持跳过 group wait、伪造完成或
用空 plist/数据库消除等待。当前最小验证是继续同一次 Run 87；后续工程路线应在
统一 21H461 全系统与 fairlady 持久 Data 二者中选择，二者都需保留现有签名和根卷校验。

## 镜像

```text
UniXNU-fairlady-run87-seeding-activity-boot.img
76,881,920 bytes
SHA256 acb2efe602c161366dd0e1457d08c12c9f1dead1cda63f731de2099151bc5fa6
source kernel e9e63c7f44506e84dc975787bce80c1a05b5f02111720402e048057c84f7dd34
prelinked     e8e700fef51970e1411ef73de9970d10fc0c338d02d3c28ce581c209d1576356
```

仅用户手动临时启动：

```sh
cd /home/osilvfe/Documents/dev/UEFI
fastboot boot UniXNU-fairlady-run87-seeding-activity-boot.img
```
