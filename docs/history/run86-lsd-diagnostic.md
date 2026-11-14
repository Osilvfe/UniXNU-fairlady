# Run 86：lsd 数据库与依赖只读采集

## 依据与边界

Run 85 实机照片 `2026-10-28-18-22-24-365.jpg` 已确认 SpringBoard 主线程及 BB/RB
候选工作线程在原版 LaunchServices 的 `getServerStoreBlockingWithCompletionHandler:` 等待。
这不是 lsd 服务端已经崩溃、数据库损坏、正在成功 reseed 或版本差异导致本次等待的证明。
用户要求本轮输出新镜像、采集数据库初始化与服务依赖，不先修改服务行为。

本轮保留 20H392 用户态、21H461 原始组件及全部已有参数/ADT/种子，未换根盘、未重置数据库、
未创建数据库占位、未设置 LS_DATABASE_DIR、未放宽目录权限、未停用任务、未伪造 XPC 或 keystore 状态。
完整版本统一仍是单独主线；这轮用于保留更换版本前的实际等待原因。

## 源码采集

`XNU_FAIRLADY_LSD_TRACE` 默认关闭，本轮在 BSD syscall、console、process probe 三处显式开启。

- 源码补丁只在正常 BSD 返回和 continuation 返回的原始返回值处理之后调用观察函数。
  仅匹配当前名字为 `lsd` 的 64 位进程；ERESTART/EJUSTRETURN、其它进程和 32 位路径不采集。
  不修改参数、寄存器、返回值、carry、原审计/过滤/限流逻辑。
- 仅观察有限 path-taking syscall：open/openat、防护 open、stat/access、mkdir、unlink、rename
  及相应已列出的变体；最多 512 次，每次最多读取 192 字节用户路径，限额后只增加 dropped。
  路径读取在原 syscall 返回之后、控制台 IRQ 临界区之外；可能缺页等待，不是零开销或不可阻塞探针。
- 识别 LaunchServices、`.csstore`、com.apple.lsd、sqlite 路径，保留最近匹配记录、首次匹配错误；
  如尚无匹配错误，显示首次其它文件系统错误。保留原 syscall 编号、BSD error、返回值和路径复制错误。
  ENOENT/EEXIST 等也原样保留，不能把第一条错误自动当成根因。
- 用户路径是返回后的有界非原子快照，不等于 vnode 最终解析路径；相对路径没有展开目录 fd，
  rename 只记录第一个路径。不会观察所有 read/write/fsync 或断言数据库已持久化；没有记录也不证明没有 I/O。
- 退出 hook 单独保留 lsd 名字退出累计数、非零退出信息数及首次失败 PID/status/namespace/code。
  后续重试不覆盖首个失败；名字仍可能由 fork 继承，不能将其全部当成已 exec 的服务实例。

## 等待栈与显示

HUD 固定十四行：

1. 原 copy/retire/source sample。
2. 原 ABI5 结果。
3. `LS sc/cap/drop/cp/pass/pg/w`；如果已有名字退出，改为 `LS EXIT` 首次失败与累计计数。
4. `DB` 最近匹配路径操作；没有匹配记录时明确显示 not captured。
5. `DBERR` 首次匹配错误，或 `FSERR` 首次其它路径错误。
6. 后九行分别显示 LS（lsd）、CM（containermanagerd）、SB（SpringBoard）的 PID/PPID/UID、
   image/cache slide、主线程状态和回溯、一个候选工作线程的状态和回溯。

`sc` 为选中 path-taking syscall 观察数，`cap` 为已占用采集预算，`drop` 为预算耗尽后的次数，
`cp` 为用户路径读取错误次数；各记录 `e` 是十进制 BSD error、`r` 为十六进制原返回值，
记录内 `cp` 是那一次复制错误，非零或截断时不能将路径当成完整路径。
长记录保留前部参数和路径尾部，中间用 `...` 标记；完整有界记录留在 RAM，未落盘。

独立 worker 每五秒采样；每个进程最多检查前 16 个线程表项，每个选中线程最多读 16 对 FP 链。
每四次发布后轮换候选工作线程搜索起点，不只反复取第一个 worker；候选可能仍是普通等待线程。
`pg=0/1/2/3` 分别显示 b0–3、b4–7、b8–11、b12–15，每次发布换一页，约二十秒一轮。
页面位置不代表有效帧数，必须看 `n` 与读取错误；超出有效回溯的槽保持 0。
CM 只选普通 containermanagerd，不覆盖所有潜在依赖；BB/RB 的 Run 85 原始结果保留用于对照。

`pass` 是已发布快照数，不是秒数。`w=状态:目标槽` 有助识别 probe 自身是否停在枚举/读取：
0 空闲、1 枚举、2 取 proc 线程、3 采调度状态、4 读 map、5 启动失败；槽 0/1 为 LS，
2/3 为 CM，4/5 为 SB。采样 worker 阻塞时，HUD 不等待它，但旧快照也不能当成当前新状态。

同样保留已有 SB/BB 首错切换、copy gate、失败归还控制台、真实 panic 接管和冻结。
原 GOP、Fairlady adapter、wire bridge、bindings 四个 archive 成员与 Run 85 逐字节不变。
本轮没有扩大显示 ABI，也没有增加 IOSurface 源扫描或逐 syscall 绘屏。

固定区域 x=12、y=168，最多 80 列 × 14 行，高 392 像素；整块重绘最多 376320 次
对齐像素写入，约为 1216×2640 的 11.72%。空闲只绘变化行，完全未变化时零像素写入；
真实复制后才强制重画。仍限 `cpus=1`，不宣称 SMP 安全或零扰动。

## Run 86 实机补记：2026-10-28 19:53

用户提供 `19-53-26-416`、`19-53-29-381`、`19-53-37-183`、`19-53-39-372` 四张照片。
仅这批派生视图顺时针旋转 90 度，原 JPEG 未改；不对后续照片预设旋转。
转正图片保存在 `out/run86-analysis/photos-1953/`。

| 照片时间 | pass/pg | sc/cap/drop | copy/retire | 最新样本 |
| --- | --- | --- | --- | --- |
| 19:53:26 | 20/0 | 1949/512/1437 | 4/4 | B:0，累计 n=4 |
| 19:53:29 | 21/1 | 1959/512/1447 | 4/4 | B:0，累计 n=4 |
| 19:53:37 | 22/2 | 1963/512/1451 | 7/7 | B:0，累计 n=7 |
| 19:53:39 | 23/3 | 1964/512/1452 | 8/8 | B:0，累计 n=8 |

ABI5 的 n/map 同步为 4→8，reject 均为 0、最近 rc=0；仍无非空白用户态首帧。
各图 `cp=0 w=0:5`，没有 LS EXIT。pass 增长说明采样 worker 持续发布；sc 增长说明仍有
选中 lsd 路径 syscall 返回，不等于数据库 seeding 成功，也不能称整个 lsd 都不运行。

**确定的新等待点：数据库 seeding group 尚未解除等待。**
按本次 shared-cache slide `0x38cd4000`、原始 20H392 cache UUID
`8f970452c9e33e88b114feb1864bc9e0` 符号化：

- LS 为 PID 97/PPID 1、UID 501，主映像 `0x100652000`。四图主线程 pc 均为
  `kevent_id+8`，`t=375` 是原 BSD kevent_id 编号，不是错误。
  回溯经过 dispatch 同步队列等待、`+[_LSInstallProgressService beginListening]` 的 once block、
  `_LSServerMain`；不是正常 CFRunLoop 空闲栈。
- 候选 LW1 为 `__ulock_wait`→`_dispatch_group_wait_slow`。
  原 CoreServices `0x181d0abe8` 调用 `_LSDatabaseGetSeedingGroup`，保留其对象返回值后，
  `0x181d0abf4` 明确设置 `x1=-1`，`0x181d0abf8` 调用 dispatch_group_wait。
  该调用与主线程 dispatch_sync 的多级原始 stub/解析器均已核对，不只依赖 redacted 近邻符号。
  因此实际等待的是数据库 seeding group 的无限超时完成条件，而不是用 RESEEDING 包装函数名推测。
- SpringBoard PID 25/UID 501 主线程仍在原同步 XPC→`_LSCopyServerStore`→LSContext 请求链。
- CM PID 64/UID 0 主线程在原 CFRunLoop 消息等待；CW0 只表示本次未选到符合条件的工作线程，
  不表示服务没有其它线程或容器服务完全健康。

四页来自不同时间的快照，不拼成单次原子全栈；SB 工作线程 ordinal 也确实随图变化。
LS/LW1 多次采到同一等待位置，支持存在持续初始化阻塞的线索；尚未读取比较 queue/group 对象，
不能声称已经证明线程间闭环死锁，也未抓到 seeding 执行线程及其最终依赖失败原因。
LS 的 `n=9 e=0/3` 是有效回溯九帧、后续返回地址校验失败；页 3 的零槽并不是新异常。

**不能把当前 DBERR 当成当前数据库根因。** 四图可见内容相同：

```text
DB    sc=5   e=2 r=2 cp=0 ...Library/Caches/com.apple.LaunchServices.plist
DBERR sc=338 e=2 r=2 cp=0 ...CoreServices/com.apple.LaunchServices.plist
```

这里的 `e=2` 是 ENOENT；路径为 plist，不能直接说 `.csstore` 数据库损坏、权限拒绝或只读卷。
更重要的是 `cap=512` 已耗尽，这两条路径记录已冻结，后续 1437→1452 条选中返回都没有读路径。
这些旧样本既不能代表照片时刻的最新 I/O，也不能排除预算之后出现其它错误。
因此不通过创建空 plist、加大权限或简单扩大所有 syscall 日志来掩盖问题。

下一步应沿 `_LSDatabaseGetSeedingGroup` 的任务创建/完成路径检查真正的 seeding 执行进度及其
安装/注册服务依赖；用匹配版本的原始代码确认具体依赖，再决定采集或源码修复。
目前不能直接指定 installd 为根因，或套用上游 iPadOS 18 的容器路径/RBS 握手处理。
本轮只做照片分析与文档补记，不改运行时代码、不生成新镜像、不操作手机或系统分区。

原图哈希、逐页数值、符号地址及原指令核对保存在
`out/run86-analysis/hardware-20261028-1953.json`；复跑命令：

```sh
python out/run86-analysis/symbolicate-hardware-1953.py
```

## 构建与检查

```sh
python scripts/test-fairlady-lsd-probe.py
python patches/run86/build-source.py
python patches/run86/build-image.py
python patches/run86/verify-container.py
python patches/run86/verify-services.py
python patches/run86/verify-abi.py
```

仅重编 process probe、console 和带默认关闭观察 hook 的 BSD systemcalls 对象，完整链接/预链接/打包。
旧对象、镜像和源代码不覆盖；BSD 修改以独立源码补丁保存，不对内核二进制改指令。

检查已通过：

- 实际 observer ASan/UBSan：进程/中断/参数筛选、不改参数、openat path 槽、真实错误与返回值、
  首错不覆盖、复制失败/截断/控制字符、512 预算及 lsd 首次失败退出保留。
- 实际旧 CM probe、Run 85 三角色 probe、新 LS/CM/SB probe 的 ASan/UBSan：独立槽、引用/锁、
  有界读取、卡住 worker 隔离、候选轮换、四页覆盖与 16 帧上限。
- 三/十二/十四行实际 HUD 的 ASan/UBSan：1216/960/360 宽度、精确像素区域与预算、
  文字解码、变化行抑制、copy 后重画、退出/原首错可见、争用及 panic 冻结。
- 十一项原 console 回归，原 wire、原 timestamp setter/ingest/store 与原 dispatch 正负对照。
  源内核及最终预链接的 MMU-off 物理入口对齐执行通过。
- 独立 Android/FAT 回读只改变 kernel；正确 Run 36 Shim/UEFI/DTB/signature、参数/ADT、
  原 trust、32 MiB RAM 种子、512 MiB owned RAM、真实 Sandbox/AppleMatch、28 组件均保留。
  新 syscall 对象只链接一次，源码 patch reverse-check、默认关闭/显式开启、源文件与复用输入哈希、
  无重复 archive 成员、无早期运行时 helper 检查通过。

报告在 `out/run86-analysis/`。改前快照位于
`out/run85-analysis/source-snapshot-before-run86.tar.gz`；本轮当前源码另行归档。
仍依赖现有历史构建对象及用户目录工具链，不宣称全新 checkout 无额外输入即可重建。

## 镜像与回执

```text
UniXNU-fairlady-run86-lsd-diagnostic-boot.img
76,877,824 bytes
SHA256 bf92e3c6a58fdc49ab733de300f47cba8ced511bfa1b900e7abdc947adf84f7e
source kernel 5a0bb1a3b1ff0e5e4fcf5cb23e7b71d0f5e758c609da6d6cdbd2681760c7e87e
prelinked     c87c27f841ab129dd1916bdfe029cef377cc030b01c072cdf5c3f5fb6caa63d1
```

仅用户手动临时启动，不 flash：

```sh
cd /home/osilvfe/Documents/dev/UEFI
fastboot boot UniXNU-fairlady-run86-lsd-diagnostic-boot.img
```

请拍完整十四行，尽量覆盖 `pg=0/1/2/3` 各一张（约二十秒一轮）；若出现 `LS EXIT` 或 panic，
优先拍该屏。也可提供能读清的二十至三十秒视频。无需无限期空等。
本轮已实测并取得数据库 seeding group 等待证据，仍只是采集版，不宣称修复数据库/服务依赖或已出现 UI；五项未资格状态仍不变。
