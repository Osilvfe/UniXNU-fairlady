# Run 90：专用 unixnu 窗口的真实持久 Data

## 授权与产出

用户于 2026-10-29 明确允许写入 `unixnu` 分区。本轮将 Run 89 已实测全零的窗口
接入上游持久 overlay，保留运行后产生的文件和数据库，避免每次重启丢失全部初始化成果。
这不是已证明的 LaunchServices 根因修复，也不会跳过 seeding 或伪造服务成功。

```text
UniXNU-fairlady-run90-persistent-data-boot.img
76,881,920 bytes
SHA256 d50d02159d988f6bb9a6052940ca63483024fcbb2d315c9e52ec3ddf98b52fac
source kernel db196494d8f5c47bb80db7f80b304146a78d761c30e94827c5de1f9a0378c677
prelinked     91bdba7a6449c1419195193ae69e89d0f033239901fb150bcab8a37c8d3a8770
```

仅用户手动临时启动，不 flash、不由代理自动操作手机：

```sh
cd /home/osilvfe/Documents/dev/UEFI
fastboot boot UniXNU-fairlady-run90-persistent-data-boot.img
```

**与 RAM-only 版不同，启动本镜像会实际写入以下专用窗口。Data 没有密码/加密保护。**
不会改 Android userdata、GPT、根镜像或 boot 分区；日志/export 写入保持关闭。
只读旧镜像不会载入这些持久变更，不应把回退启动后的空 Data 当作持久数据已被删除。

## 写入边界

| 项目 | 固定值 |
| --- | --- |
| 目标 | LUN 0，GPT 名为 unixnu 的专用分区；拒绝 userdata 回退 |
| 分区首/末 4K LBA | `0x666db00` / `0x766daff`，64 GiB |
| 根镜像长度 | `8380219392` 字节，另保留 4 MiB guard |
| 分区尾部保留区 | 1024 MiB，`0x40000` 个 4K 块 |
| 写入窗口首/末 4K LBA | `0x762bafe` / `0x762daff` |
| 窗口大小 | `0x2002` 个 4K 块，33562624 字节 |
| 相对分区字节偏移 | `0xfbdffe000` |
| 逻辑 Data 容量 | 32 MiB；并没有使用整个 64 GiB 分区作为 Data |

除分区/窗口计算之外，本轮还固定上述实机 LBA；布局、根盘长度、reserve 或窗口大小改变
就拒绝开启写入，不能靠更换 boot arg 扩展范围。迁移分区或扩大 Data 需要另行设计。

## 源码路径与拒绝策略

默认关闭的 `XNU_FAIRLADY_PERSIST_DATA` 在本轮四个重编译对象中显式启用。
NativeUfs 先只开有界读窗口。RamBlock 验证已有 header、seed、bitmap 和 GPT 后，
才调用新的 enable 入口开启底层同一写窗口。底层还独立核对 LUN、范围和 FUA 标志。
store 只接受模式 2；底层 log 开通被禁用，打包器禁止 log/reset/aks 参数。

沿用上游 `PersistOverlay.h` 的 SHNGDATA v1 格式：header 一块、bitmap 一块、8192 页。
页数据使用 WRITE(10) FUA，新增 bitmap 位在对应数据页写入成功后提交；初始化先写零 bitmap，
同步，再写 header 并同步。失败不转换为易失 RAM 写入，不在 I/O 失败后继续报告保存成功。
实际设备的 FUA/缓存一致性仍需实机验证；主机测试不能证明掉电安全或 4K 原子写。

上游默认会替换不匹配的 header，本轮使用严格包装而不是直接调用自动初始化路径：

- 有效且与同一 seed/页数完全匹配：读取、检查 bitmap 后恢复；不清零现有文件。
- header 无 magic：重新检查整个当前窗口，只有逐字节全零才允许首次初始化。
- 外来内容、坏 CRC、其他 seed/容量、非零保留字节或越界 bitmap：拒绝，不覆盖、不重置。
- 配置、分配、读写、同步或 GPT 检查失败：Data 启动失败并保留原窗口，不能偷偷回退 RAM-only。

Run58 的原始 raw/dense RAM seed 不具备上游 sparse attach 条件；单改 persist=2 不会生效。
本轮为原始 dense seed 增加只读适配，将真实变更页交给相同 directDiskIO/overlay 路径，
不修改 RAM 基底；原始 SHA256 仍为
`f88c589516222aa19e44d6a7fae3b3b761d5640fd1b405886b721a68dd82842f`。
不扩大种子或逻辑容量，也不假增内存。
attach 之前只允许基底读取，写入拒绝；因为尚无任何已接受写入，此阶段空同步为 no-op，
避免破坏 APFS 的只读卷发现。attach 失败或后续存储失败后不再允许任何 Data I/O。

## 首次初始化与已有 Data

Data 挂载和设备/类型/可写校验之后，检查
`/private/var/db/.fairlady-initial-var-v1`：必须是同一 Data 上 root:wheel、0600 的普通文件，
版本、长度及固定 initial-var 摘要记录逐字节一致。

缺少 marker 时运行原 197 项 initial-var 与补充目录，完整 VFS_SYNC 后创建并 fsync/readback
marker，最后再次 VFS_SYNC。中断后的已有文件/链接只允许原始内容及元数据完全匹配时重试，
不会覆盖不匹配的文件。中断留下的坏文件或 marker 会拒绝启动，不提供自动清空捷径。

已有有效 marker 时跳过这两项一次性初始化，保留用户态合法修改的 preferences、数据库与权限；
本次 `initial_var_entries` 不伪报为 197。marker 不代表 LS seeding 完成，也不代表用户态服务就绪。

## 紧凑 HUD 与两次启动验收

第五行改为：

```text
DATA s=3 init=2 g=0/0 p=... w=... e=0/0
```

| 字段 | 含义 |
| --- | --- |
| `s=3` / `s=2` | 本次 overlay 首次初始化 / 恢复已有 overlay |
| `s=4` / `s=5` | attach 拒绝或失败 / 后续存储 I/O 失败，不能当成功 |
| `init=1/2/3/4` | var 初始化中 / 首次完成 / marker 验证后跳过 / 失败 |
| `g=0/0` | attach 前后 GPT CRC 相同；255 表示尚未检查 |
| `p` | 当前 overlay 有内容的页数，十六进制 |
| `w` | 本次已完成的逻辑变更页计数，十六进制；不是累计文件数或容量 |
| `e=a/b` | overlay 错误次数（十六进制）/var 初始化 errno（十进制） |

正常运行仍使用十四行预算，只画变化行，首错/panic 优先；不增加逐文件刷屏。
`s=3 init=2 e=0/0` 证明本次初始化路径成功返回，不证明已跨重启保存。
第一次启动可以继续观察 LS 活动；正常重启后手动启动同一个镜像，预期
`s=2 init=3 g=0/0 e=0/0`。这才补齐正常重启恢复的实机证据，仍不等于异常断电安全。
如 `s=4/5`、`init=4` 或 panic，请保留照片，不改 reset、seed 或 reserve 参数。

## 构建、检查与限制

构建脚本和三份可重放源码 patch 在 `patches/run90/`；报告在 `out/run90-analysis/`。
只重编译 UFS、RamBlock、kern_exec、console，复用其余历史对象并完整重链接/预链接。
独立 Android/FAT 回读相对 Run89 仅 kernel 和 persist 参数从 1 到 2 改变。
正确 Run36 Shim/UEFI/DTB/signature、ADT、原 trust、32 MiB seed、显示与原服务保持不变。
原存储 190-slot 虚表及共享绑定不变，未引入早期 console runtime helper。

验证覆盖严格 header/全零检查、拒绝覆盖、dense seed 不可变、4000 次随机 I/O 及全卷恢复对照，
真实 var 初始化/marker/retry、真实 UFS 两阶段开通与命令 CDB/FUA/范围/超时拒绝，
原 initial-var、根解析、console/HUD 与源内核/最终 prelink 的物理入口对齐回归。
实际 ARM64 入口验证未开通窗口时写入/同步/log/export/enable 均拒绝且不调用运输层。

发布时尚未实机验证持久写入或恢复，不宣称 seeding 完成、出现非空白首帧或进入桌面。
Data 只有 32 MiB，仍可能遇到 ENOSPC；如果出现，应保留证据后设计容量迁移，不能直接更换
seed/hash 绕过保护。无 SEP/加密能力没有变化；用户态 20H392 与内核/原组件 21H461
的版本差异及预链接五项资格 false 也继续保留。

改前源码快照：`out/run89-analysis/source-snapshot-before-run90.tar.gz`。
本轮源码归档：`out/run90-analysis/source-snapshot.tar.gz`；保留历史输入和原始根镜像。

## 实机补记：2026-10-29 14:26

照片 `2026-10-29-14-26-20-238.jpg` 清楚显示：

```text
DATA s=3 init=2 g=0/0 p=ce6 w=16f2 e=0/0
```

首次 overlay 初始化与原始 var 初始化/marker 提交已成功返回，attach 前后 GPT CRC 通过。
`p=0xce6` 表示 3302 页当前存在于 overlay；`w=0x16f2` 表示本次逻辑变更页完成计数 5874，
不是独立页数、文件数或剩余容量。已观察到真实 store 写入成功返回，无已记录的 overlay/var 错误。
这补齐了首次实机写入路径的证据，**还没有跨重启恢复或异常断电一致性的证据**。

同图 copy/retire=3/3、ABI5 n/map=3、reject=0、rc=0，最新样本仍为 B:0，未见非空白 UI。
LS PID97/PPID1、UID501，sc=1770、cap=512、drop=1252、live=6、hard=0、pass=15、pg=3。
ACT #2 捕获 pass11 的 sc340，e=0、r=0，路径 `/`；不能从这一帧判断 seeding 已完成。
IN 仅在当前快照 absent，不视为依赖失败证据。照片中没有 panic。

下一步不换镜像、不改 seed/reserve/reset，重启后手动启动同一 Run90，检查
`DATA s=2 init=3 g=0/0 ... e=0/0`。首次启动还可能继续进行冷初始化。
原图未修改或旋转，逐字段记录和原图哈希保存在
`out/run90-analysis/hardware-20261029-142620.json`，证据归档为同名前缀 `.tar.gz`。
本次仅记录实机结果，运行时代码与发布镜像保持不变。

## 实机补记：2026-10-29 14:34，强制重启后恢复

用户说明当前没有正常重启路径，两次测试之间只能强制重启。新照片
`2026-10-29-14-34-47-292.jpg` 显示：

```text
DATA s=2 init=3 g=0/0 p=19cc w=f4a e=0/0
```

这与“完全没有持久化写入”相反：s=2 来自匹配已有 seed/header/bitmap 的恢复路径；
init=3 只在 APFS Data 上读回并逐项验证此前的完成 marker 后出现。
因此本次已观察到**强制重启后 overlay 和文件标记恢复成功**，不是 RAM-only 重建结果。
w 是本次启动的计数，重启后比上一张小并不意味着数据丢失。p 是 overlay 有效页数，
不等于 APFS 已用空间；不能由 p=19cc 推算剩余可写容量。
这不是正常卸载/重启测试，也不证明任意断电的一致性或所有尚未提交的用户态事务都被保存。

同图仍是 copy/retire=3/3、ABI5 n/map=3、reject=0、rc=0、最新 sample=B:0。
没有非空白 UI 证据。LS PID98/PPID1、UID501，sc=766、pass=14、hard=0。
ACT #2 是成功 open_nocancel `/etc/passwd`（sc398、e=0、fd3）；不能据此认定 LS seeding 完成。
FS 的 MCMeta.plist ENOENT 与 Run87 已核对的存在性探测相同，不是持久化失败证据。
IN 在当前快照 absent，也不是已证明的服务依赖失败。

本轮存储验证至此已有首次写入与一次强制重启恢复闭环，应结束反复的存储验收，
回到 UI 服务关键路径。持久 Data 只是保留文件的前置条件，不会自动完成 LS 数据库事务、
解除此前 BB/SB/RB 对 LS server-store 的等待或产生非空白合成画面。
下一项应针对 LS 数据库创建/提交/完成结果以及 APFS 实际可用空间取得直接证据，
而不是继续泛化路径采样、把最新 blank 请求当显示成功，或承诺一个缺乏依据的剩余时长。
目前不能给出可靠 ETA，也不能把此前的 LaunchServices 等待直接认作本图唯一故障。

原图与逐字段记录归档为 `out/run90-analysis/hardware-20261029-143447.tar.gz`，
记录 JSON 同名前缀。仅更新文档与证据，发布镜像及运行时代码未变。
