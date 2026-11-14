# Run 89：候选持久 Data 窗口完整只读扫描

## 依据与产出

Run 88 照片已实测 `s=2 g=0/0 h=1 z=1`，但只读取候选窗口首尾块。
用户要求直接构建下一步镜像。本轮检查窗口全部 `0x2002` 个 4 KiB 块，
记录非零块数量和首个非零块位置，提供持久化接线前的实际内容依据。
本轮仍为只读检查版，Data 在 RAM 中运行，不缩短或跳过 LaunchServices 初始化。

```text
UniXNU-fairlady-run89-store-fullscan-boot.img
76,881,920 bytes
SHA256 3bfb179f8e0a4c9b53bba5116b06207701143bac8510bc120672866ec9534faa
source kernel abaa8a4c41861c07d24daf3f95ef181e28c88ee9efe2285a1e94f6f3119e6204
prelinked     2667607a6bb4353d04f9d865d8b4a22a4ddfd8b2df66c46f4ceda4b5ec8fba4c
```

仅用户手动临时启动：

```sh
cd /home/osilvfe/Documents/dev/UEFI
fastboot boot UniXNU-fairlady-run89-store-fullscan-boot.img
```

## 工作方式

新增默认关闭的 `XNU_FAIRLADY_STORE_SCAN`，本轮 UFS/console 显式开启，
要求已有只读 `XNU_FAIRLADY_STORE_PROBE` 配置。仍使用 Run 88 的源码 patch，
强制 store 模式只接受 1，禁止底层 store/log/export 写入及同步，模式 2 也拒绝。

`fairlady_store_probe_run` 只复制布局参数并启动独立工作线程，不在根卷发布前等待扫描。
RootLayout 对象随后可安全释放；重复调用不会重复调度。分配或启动线程失败保留状态并释放上下文。
工作线程申请 128 KiB 缓冲区，每批最多读取 32 块，批次间 `IOSleep(1)` 让出 CPU。
全窗共 257 次窗口读取，最后一批为两块，总量 33562624 字节。

扫描采用 60 秒时间预算，每次批量读取前检查；到期停止，保留部分进度，不自动重试。
单次 I/O、锁等待和线程调度仍可能使实际经过时间超过预算，不是严格实时上限。
扫描前后继续调用原 GPT CRC 校验。只有全窗读取完成且两次 GPT 检查通过才发布 `s=2`。

窗口仍由实际 GPT 选出的专用 unixnu、64 GiB 分区、当前根镜像长度、4 MiB guard 和
1 GiB 尾部保留区计算。没有把上次照片的绝对 LBA 硬编码为读写地址。
沿用本机当前布局时，窗口为 LBA `0x762bafe` 至 `0x762daff`。
扫描只统计已有内容，不加载 overlay、不修改 APFS、不输出任何块的内容。

原子计数允许 HUD 在扫描中读取进度，终态通过 release/acquire 发布。
扫描线程不调用绘屏；原控制台仍仅周期性绘制变化行，保持十四行总预算及原首错/panic 优先级。
不宣称当前单核实现已经获得 SMP 资格。

## 回执

请拍完整第五行，预期全零完成结果为：

```text
STORE RO s=2 done=2002/2002 nz=0 g=0/0 bad=none W=0
```

| 字段 | 含义 |
| --- | --- |
| `s=0/1` | 尚未运行 / 已调度或扫描中 |
| `s=2` | 全窗读取完成，前后 GPT 检查均通过；不要求内容为零 |
| `s=3/4/5/6` | 分配或配置错误 / 布局拒绝 / 扫描前 GPT 失败 / 窗口开通失败 |
| `s=7/8/9/10` | 读取失败 / 时间预算耗尽 / 扫描后 GPT 失败 / 线程启动失败 |
| `done=x/2002` | 成功检查的块数 / 总块数，十六进制；必须结合 s 判断是否完成 |
| `nz` | 已发现的非零块数，十六进制 |
| `bad` | 首个非零块相对窗口起点的块号，十六进制；none 表示尚未发现 |
| `g=0/0` | 扫描前后 GPT CRC 检查通过，255 表示尚未执行该次检查 |
| `W=0` | 此构建的物理写入仍被源码关闭，不是硬件写入计数 |

扫描中各计数是分别读取的进度快照；完整结果以终态 `s=2` 为准。
`s=2 nz=0` 仅证明本次扫描观察到窗口全零；不证明 FUA、掉电一致性或持久恢复。
`nz` 非零时原样保留，不清除内容。无需为本轮专门收集 ACT 四页。

## 检查与保留项

已通过实际扫描代码和实际工作线程入口的 ASan/UBSan：
全零、首块/中间/末尾非零、跨批次非零、first-nonzero 精确位置、257 次读取上限、
首批/中途/末批读取失败、部分扫描、超时、前后 GPT 变化、错误开通地址、模式拒绝，
以及根入口不执行存储 I/O、布局参数副本存活、重复调度门禁、分配/线程失败和资源平衡。

实际 HUD 检查覆盖扫描中/全零完成/非零完成的字符解码及变化行重画，
同时通过原 console 十一项回归、1216/960/360 宽度与 panic 优先级检查。
源内核和最终 prelink 的 MMU-off 物理入口对齐通过。

原显示 wire/timestamp/dispatch 正负对照通过。最终内核实际 ARM64 写入/同步入口
在模式 0/1/2/99 下执行均拒绝，未调用运输层；原 190-slot 存储虚表及绑定字节保持一致。
28 个原预链接组件、真实 Sandbox/AppleMatch、RamBlock、native 服务与显示 archive 复用。
源码及全部复用输入哈希、源 patch reverse-check、默认关闭/显式开启、无早期 helper 引入均通过。

独立 Android/FAT 回读相对 Run 88 仅 kernel 改变。正确 Run 36 Shim/UEFI/DTB/signature、
ADT、参数、原 trust、32 MiB seed、197 项 initial-var 和真实 512 MiB RAM 保留。
发布时尚未实机测试，后续结果见实机补记；没有自动操作手机或设备分区。

构建与检查脚本在 `patches/run89/`，报告在 `out/run89-analysis/`，
改前源码归档在 `out/run88-analysis/source-snapshot-before-run89.tar.gz`，
本轮归档为 `out/run89-analysis/source-snapshot.tar.gz`。
仍需要已保留的历史对象、controller 修改与用户目录工具链。

若全窗检查通过，后续再处理持久 overlay、seed 容量/身份、Run 78 首次初始化与已有文件的冲突，
以及真实写入/FUA/恢复验证。当前镜像不会自动进入写入模式。

## 实机补记：2026-10-29 13:00

照片 `2026-10-29-13-00-04-786.jpg` 显示：

```text
STORE RO s=2 done=2002/2002 nz=0 g=0/0 bad=none W=0
```

**完整窗口只读扫描已实机通过。** 全部 8194 个 4 KiB 块、共 33562624 字节已经读取并
逐字节检查；未观察到非零块，前后 GPT CRC 校验通过。与 Run 88 的首尾抽样相比，
本轮已补齐整个候选窗口内容的证据。照片没有记录扫描耗时，不能从 pass=18 推算扫描持续时间。
当前源码仍禁止物理写入；尚未验证 FUA、跨重启保存或恢复，也未生成持久 LaunchServices 数据库。

同图 copy/retire=5/5，ABI5 n/map=5、reject=0、rc=0、最新样本 B:0。
LS sc=1410、cap=512、drop=893、live=5、hard=0；pass=18、pg=2、worker=0:5。
lsd PID 100/PPID 1、UID 501，在 pass 17 的 `ACT #3` 捕获 syscall 398（open_nocancel）
成功返回 fd 4，路径为 `/Applications/PaperBoard.app/PlugIns/LegacyPoster.appex`，
回溯 16 帧无读取错误。这是打开文件的证据，不表示执行了该扩展，也不证明 seeding 完成。
IN 在本次快照 absent，不能断言整个启动过程中服务从未出现。

本张派生视图逆时针旋转 90 度以便阅读，原 JPEG 未修改；不对未来图片预设旋转方向。
转正图片为 `out/run89-analysis/photo-130004-upright.png`，原图哈希及逐字段转录在
`out/run89-analysis/hardware-20261029-130004.json`。本次仅更新实机记录，运行时代码和镜像不变。

下一阶段可以进行持久 overlay、首次初始化及恢复接线，无需重复只读扫描试验。
真正开启持久写入会改动专用 unixnu 分区的候选尾部窗口，应与当前 RAM-only 授权范围明确区分。
