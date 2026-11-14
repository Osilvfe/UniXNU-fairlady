# Run95：先扩展内存与 RAM Data

## 本轮决定

按用户要求先排除过小资源配置：owned RAM 申请由 512 MiB 增至 **4 GiB**，独立 RAM Data
文件系统由 32 MiB 增至 **1 GiB**。保留 Run94 长时采样、FS/ACT age、真实 I/O 首错及独立
UUID 绑定 VFS 空间查询，不再加新的 seeding 探针或绕过服务。仍未证明旧容量就是 LS 等待根因。

构建时仅为待测候选；随后23:00–23:06十一图已确认真实交接/内核均4096 MiB及1 GiB可写Data，
但尚无首帧。实测记录见文末；不把设备标称16 GB或Android DT区域当作UEFI分配成功的依据。

## 实现与安全边界

1. ADT `/chosen/darwinboot-memory-size` 请求 0x100000000；不填充虚假 dram-base/dram-size。
   固定 DarwinBoot 扫描真实 EfiConventionalMemory，连接物理相邻描述符，按内核基址余数对齐，
   经 `AllocatePages(AllocateAddress, EfiLoaderCode, 1048576, ...)` 成功才交接；两个 boot_args
   memory size 都来自获分配窗口。不修改 UEFI 内存保留表，不将 Android 高地址 RAM 强标为空闲。
   找不到窗口会显示 `NO WINDOW` 并拒绝启动；没有偷偷降回 512 MiB 或使用未拥有物理 RAM。
2. 使用原 mkapfs/apfsck 建全新 1 GiB APFS。Data/container UUID 沿用同版 Run92 隔离身份，
   仍不打开旧物理 overlay；同版 205 项初始 var 内容与权限初始化代码不变。
3. 使用已有上游 `packed_ramdisk.py` 的 DBRDISK1 零页打包，原始 1 GiB 完整 SHA 与重建 SHA 相同。
   编码仅 73,840 字节，ADT 将唯一 RAMDisk 槽改为 PackedRAMDisk；固定固件已有验证/保留编码分支。
   既有 RamBlock 对 ≤2 GiB 逻辑盘采用 4 KiB 按需页与零洞，1 GiB 页指针表约 2 MiB；
   写入真正消耗 owned RAM，分配失败仍如实返回错误。不是承诺无 RAM 成本的虚拟可用空间。
4. 4 GiB 是系统总 owned RAM，包含内核、用户态和 Data 的实际驻留页，不是再额外分配 1 GiB。
   `W=OFF` 表示物理持久写入关闭，不代表 RAM Data 不可写；重启仍丢失全部临时 Data。
5. 只重编控制台更新 RUN95 与 `alive=... RAM=.../...M p=...`；左右分别取实际 boot_args
   与内核 mem_size，不硬编码目标 4096。保留 14 行 HUD、绘制门、panic 优先级和不变行抑制。
   UiProcessProbe、LsdStorageProbe、RamBlock、文件系统及所有其他内核对象原样复用。

BootShim/UEFI FD/DTB/签名尾保持 Run36 字节，FAT 仍 180 MiB；trust、启动参数、身份及同版根盘
与 Run94 相同。仍 cpus=1；不同时加入 SMP，避免内存与 CPU 两组变量混淆。
不修改 Apple 用户态、不跳过 seeding、不造数据库或成功返回，不关闭 jetsam/签名/根认证/Sandbox。
无 SEP、无密码/数据加密保护；预链接五项运行资格仍为 false。

## 离线验收

- 固定 PE SHA `74d7ff2781bdfd051adeed13512315233619e9ba0d0ac1d898497ac5124535ed`；
  相应构建 FD 与 Run36 完全一致。Unicorn 执行该 PE 的实际 ARM64 解析器、packed 格式校验、
  分配指令段及 boot_args 写入段，不仅检查源码或字符串。模拟 UEFI 服务验证相邻区可连接、
  间隙/保留类型/不足空间不能误用，AllocatePages 拒绝后不能进入成功分支；两个内存字段均 4 GiB。
  这不是手机当前内存图或真实 AllocatePages 成功证据，也不是整个 UEFI 启动流程仿真。
- 实际 1 GiB APFS seed 通过 apfsck、UUID、完整逻辑 SHA 和编码重建比对；实际 SparseDisk.h
  的 ASan/UBSan 测试覆盖导入、超过旧 32 MiB 范围、末尾真实写读、零洞不驻留、ENOMEM 与越界。
  继续执行上游 4000 次差分 I/O 测试；其旧 >2 GiB 无效用例改为当前格式的 >1 TiB 无效值，
  只在宿主测试副本改动，不修改既有驱动或扩大实际测试盘。
- Run94 诊断/14 行 HUD/panic/真实 RPC 返回/阻塞后端隔离回归通过。新增 RAM 行测试从像素解码，
  分别验证 4096/3584 与 4096/4096，证明两侧取值独立且不是固定目标值。
- 源内核和最终 prelink 的 MMU-off 实际指令对齐通过。独立解开最终 Android 镜像、gzip、DTB、
  FAT 与签名尾；只允许内核、Data 与 ADT 的内存请求/槽类型变化，trust/config 与 Run94 一致。
  旧默认 Run92 ADT 逐字节复现；iPad 身份、root UUID、物理 compatible 等其余 ADT 属性未改。
- 冻结源码和全部复用链接输入哈希核对；Run94 非控制台对象复用，预链接同样 28 个原始组件。

构建/测试/回读入口见 `patches/run95/README.md`，报告与冻结源位于 `out/current/run95/`。
源内核 SHA：`a38fa41fd776887aeea93b24001d0b8ac21fe25538b7dc82546080ec046fe16f`。
预链接 SHA：`c07bdc8a6cb020ee4ae3deec2b0c137858653a9e43adf40cd0644c2105458d6e`。

## 产物与屏幕验收

```text
artifacts/current/run95/UniXNU-fairlady-run95-expanded-memory-boot.img
90,169,344 bytes
SHA256 a4a35c39232e70f17ac62db6ed6e2c5c7b45469e4d3f4cb1ee19022f0956bcfa
```

继续使用 `artifacts/current/run92/unixnu-root-21H461.img`，SHA256
`fd43ee7035ce185ce4215ac93fdc006fd784a54b3b7442e21457c226cbe03093`。
已安装该根盘时无需重刷 unixnu。未操作手机；只有用户手动临时启动：

```sh
fastboot boot artifacts/current/run95/UniXNU-fairlady-run95-expanded-memory-boot.img
```

优先拍完整屏幕，验收顺序：

1. 顶部 `RUN95 / 21H461` 和 `RAM=4096/4096M`。若右侧不是 4096，不能说内核已用到 4 GiB。
   若在 UEFI 就报 `NO WINDOW`，直接拍完整错误，不必继续等 HUD；不要使用旧 512 MiB 启动结果替代。
2. `DATA RAM s=4 e=0 init=205 W=OFF` 和 `VAR ... a=.../...K ro=0`。
   total 应约 1,048,576 KiB，实际可用略少且随写入降低；`space=NA` 表示尚无可信查询结果。
   VAR 线程约 30 秒查询一次，不用从 seed 编码大小 73 KiB 推断实际文件系统容量。
3. 在以上扩容已确认后再看 `IOERR`、`LS live/FSage`、`ACT age` 与 copy/retire/sample 是否变化。
   不凭调用次数或读秒认定 seeding 已完成；出现 panic/EXIT/首帧/空间错误时拍照，不再盲等几十分钟。

Run94 从未实机验收；保留其 boot/冻结源作直接前驱输入，不新增另一份“成功基准”。

## 实测：2026-10-29 23:00–23:06，十一图

原始照片已备份到 `out/current/run95/analysis/photos-2300/`，不移动或修改 Downloads 原件。
人工转录在 `patches/run95/hardware-20261029-2300.json`；使用此次PID97、slide=`0x06704000`，
重新核验同版main/symbols的UUID、原始16 KiB代码页摘要后符号化，不能沿用Run93的slide。

### 扩容成功，当前不是Data满或已观察到的lsd写入失败

十一图均 `RUN95 / 21H461`、`RAM=4096/4096M`、`DATA RAM s=4 e=0 init=205 W=OFF`。
VAR查询实际 `1048576K ro=0 e=0`，不是只改容量声明；首图可用1043160 KiB，末图834812 KiB，
约815.25 MiB仍可用。末图available-pages字段为 `p=c244f`；它是memorystatus指标，不等同总free。
已观察的lsd写入累计3838次、bytes=`0x1e57e7c`、sync25、fail0，无IOERR或可见panic。
这只排除本组样本时段的Data空间耗尽和已捕获fd I/O失败，不代表所有进程/I/O/配额均健康。
Data已用容量远超32 MiB，说明继续使用旧容量不合理；但不能回溯认定Run93每个等待都是空间根因。

| 时间 | alive hex / 约秒 | LS sc / live | pass / FSage | VAR available KiB |
| --- | --- | --- | --- | --- |
| 23:00:46 | 24 / 36 | 677 / 1 | 7 / 0 | 1043160 |
| 23:01:28 | 4b / 75 | 121196 / 9 | 16 / 1 | 1031456 |
| 23:01:38 | 56 / 86 | 130783 / 11 | 18 / 1 | 1031456 |
| 23:01:50 | 61 / 97 | 130824 / 13 | 20 / 1 | 848656 |
| 23:03:43 | ce / 206 | 130824 / 13 | 43 / 24 | 834976 |
| 23:06:14 | 161 / 353 | 130824 / 13 | 73 / 54 | 834812 |

86秒时实际成功打开 `com.apple.LaunchServices-5028-v2.csstore`，返回fd3；installd PID180随后可见。
97至353秒LS选中路径syscall/I/O计数不再增长，主线程为Mach消息接收状态，不能把读秒当扫描。
live只有13，**不是之前live64预算耗尽**；FS/ACT年龄持续增加如实反映没有新捕获。

### LS主线程已到服务RunLoop，不是此前的初始化等待栈

这次LS主线程照片包含可核对的：

```text
__CFRunLoopServiceMachPort +0x98
__CFRunLoopRun +0x4b4
runServerMainRunLoop +0x8
```

与Run93 `beginListening / performJournalRecovery / dispatch_sync` 初始化等待不同。
这里的服务循环等待消息本身可以正常存在，不是死锁证据；也不能仅凭它宣称全部seeding完成，
尤其当前HUD主要覆盖用户态lsd（uid501），并未完整验收所有系统/用户服务和客户端依赖。
各主线程栈页为独立pass，只作为重复状态比较，不拼成同一原子快照。
符号工具是nearest-local-symbol；libsystem_kernel的gettimeofday等大偏移标签不当作精确函数，
上列小偏移服务循环帧才用于本轮结论。

ACT4四页来自同一个generation、同一个捕获pass19，可以复原16帧：
`_LSServerSettingsStore _internalQueue_loadDatabase` → `_LSInProcessSettingsStore database`
→ `userElectionForExtensionKey:` → `userElectionForExtensionKey:reply:` → NSXPC消息处理。
它是一个实际XPC设置查询过程中对 `LaunchServices.SettingsStore.sql` 的 `stat` 返回ENOENT，
不是“LaunchServices主数据库被写坏”的证据，更不是末图353秒仍在执行这个stat。
最后ACT age54约270秒；不得因旧错误行一直显示就创建空sql或伪造数据库成功。

### 下一主线与采集边界

至353秒仍 `copy=0/ffffffff retire=0 sample=?:0 n=0`；selector50返回 `e00002c7` 未变。
现在应保留4 GiB/1 GiB配置，将主线转回SpringBoard/backboardd/显示首帧及其真实服务依赖，
不能继续只让用户拍同一个过期ACT。lsd是否全部完成仍需由真实客户端/服务状态进一步交叉验证。
已有11图足够做这一阶段判断，暂不需要重启、补拍或继续长时间等待；无新镜像/手机操作。

复跑：

```sh
python patches/run93/analyze-hardware.py --input patches/run95/hardware-20261029-2300.json
```

输出 `out/current/run95/analysis/hardware-20261029-2300.json`，保留照片SHA及每帧输入/符号/偏移。
共享工具新增Run95白名单和按轮次分离的输出，默认Run93入口保持兼容；未改已发布boot/root/冻结验收。
