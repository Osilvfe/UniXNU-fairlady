# Run 88：fairlady 持久 Data 窗口只读预检

## 本轮目的与范围

2026-10-29 构建。按用户同意的上游路线，先验证专用 `unixnu` 分区尾部存储窗口，
给后续 Data 持久化准备实机依据。本轮保持现有 RAM Data 和 20H392 用户态，
不提供跨重启保存，也不宣称已经解决 LaunchServices 扫描耗时。

Run 87 已采到 lsd 枚举/注册内置应用的实际调用栈；这证明当时存在执行进度。
尚不能仅凭这段栈和 syscall 计数排除其它线程死锁、循环扫描或后续依赖失败，
也不能证明主要耗时全部来自首次 seeding。此前“不是死锁”“尚未到 MobileInstallation”
应分别理解为“未建立闭环死锁证据”“当前样本未观察到后续同步”。
Run 78 已重建原始 initial-var，不再重复添加初始目录或普通文件。

## 源码与只读约束

- `patches/run88/read-only-store.patch` 作用于隔离的 NativeUfs 源码副本。
  新默认关闭开关 `XNU_FAIRLADY_STORE_PROBE` 仅在本轮 UFS/console 编译时启用。
  RootLayout 增加是否选中专用 `unixnu` 条目的记录，原根卷选择和认证路径保留。
- `drivers/StoreProbe/` 用实际 GPT 布局计算窗口，要求专用 `unixnu`、64 GiB 分区、
  当前根镜像总长 8380219392 字节、1024 MiB 尾部保留区及至少 4 MiB 根镜像隔离带。
  未满足条件则记录拒绝状态，继续原启动流程。
- 复用上游 `native_ufs_store_open/read/gpt_check`。当前 Data 为 8192 个 4 KiB 页，
  上游 overlay 格式要求一块头、一块 bitmap 和 8192 块内容，共 `0x2002` 块。
  窗口终点在 1024 MiB 保留区之前，逻辑尺寸约 32 MiB 加 8 KiB。
- GPT header/entries 在读取前后核对 CRC。只读取窗口第一块和最后一块，各 4096 字节；
  分类首块为全零、SHNGDATA magic 或其它内容，同时保留首块 CRC。不会恢复 overlay 页到 Data。
  两个块的内容不能代表整个窗口为空，也不能证明整个窗口没有需要保留的数据。
- 编译启用时 `storeMode` 只接受 1，日志模式固定关闭；底层 `hostWrite4k` 和
  `hostSyncCache` 直接拒绝。传入模式 2 也不能打开写入。已有原始存储 ABI 绑定不改。
  镜像参数为 `sheng-data-persist=1 sheng-log-reserve=1024`，不启用 log/reset/keystore 模式。

检查在 UFS 根布局读取完成后、根窗口发布前执行一次，使用一个 4 KiB 临时堆缓冲区。
正常完成后的结果不再变动，渲染器通过 release/acquire 读取已发布状态，
不在 IRQ 锁内进行存储访问。拒绝不强行 panic；运输层自身的超时隔离和原错误行为保留。
当前 raw RAM seed 不走稀疏 overlay 加载分支，用户态仍在原 RAM Data 上运行。

## 屏幕回执

固定十四行 HUD 的第五行用 `STORE RO` 替换旧 DBERR，LS/IN 与 ACT 分页保持。
原 SB/BB 首错优先级和 panic 冻结保留。通常预期：

```text
STORE RO s=2 g=0/0 h=1 z=1 L=... n=2002 W=0
```

| 字段 | 含义 |
| --- | --- |
| `s=0/1` | 尚未运行 / 正在运行 |
| `s=2` | 布局、窗口开通、两个块读取、前后 GPT 检查均通过 |
| `s=3/4` | 模式/保留区/内存配置拒绝，或专用分区/尺寸/隔离范围拒绝 |
| `s=5/6` | 第一次 GPT 检查失败，或上游开通窗口失败/地址不符 |
| `s=7/8/9` | 首块读取失败、末块读取失败、第二次 GPT 检查失败 |
| `g=0/0` | 两次原 GPT CRC 校验通过；255 表示尚未检查 |
| `h=1/2/3` | 首块全零 / 有 SHNGDATA magic / 其它内容；2 不等于完整 header 有效 |
| `z=1` | 窗口末块全零 |
| `L` / `n` | 绝对起始 4096 字节 LBA / 块数，均为十六进制 |
| `W=0` | 本构建写入入口被源码关闭；不是新增硬件写入计数 |

请拍清完整 `STORE RO` 行及其上下计数。无需再为本轮收集 ACT 四页。
`h/z` 不符合上例时原样记录；不会清除这些内容或自动切换写入模式。

## 已完成验证

- 实际 inspector 的 ASan/UBSan：范围与溢出、模式/保留区拒绝、专用分区检查、
  分配/open/read 失败、前后 GPT 变化、地址不符、首块三分类和最多两块读取。
- 实际最终源内核 ARM64 指令在模拟器执行：模式 0/1/2/99 下 store/log/export 的
  写入与同步入口均返回拒绝，控制流不进入运输层。该测试不证明硬件 FUA 或掉电恢复。
- 隔离源码的 GPT/manifest、window-read、diagnostics、publication 四组原测试通过；
  Linux 测试副本仅修正 uint64_t initializer 类型差异并关闭未使用测试计数器告警。
- 十一项原 console 回归、3/14/14 行 HUD、1216/960/360 宽度、真实字符解码、
  变化行抑制、copy 重绘、首错/退出/panic 优先级通过。十四行绘制预算没有增加。
- 源内核及最终预链接的 MMU-off 物理入口对齐通过；原显示 wire/timestamp/dispatch 检查通过。
- 独立 Android/FAT 回读相对 Run 87 只改变 kernel 与上述两个参数。
  Run 36 Shim/正确 UEFI/DTB/signature、ADT、trust、32 MiB seed 与真实 512 MiB RAM 不变。
  原 28 个预链接组件、display、RamBlock、native 服务及安全对象复用；存储 binding 字节一致。
  当前源码、全部复用链接输入哈希与 source patch reverse-check 通过。

报告与日志在 `out/run88-analysis/`，源码归档为 `source-snapshot.tar.gz`。
仍依赖现有历史对象和用户目录工具链，完整流程见 `patches/run88/README.md`。
手机测试由用户执行，本轮没有自动连接手机或刷写分区。

## 实机补记：2026-10-29 12:22

照片 `2026-10-29-12-22-50-849.jpg` 清晰显示：

```text
STORE RO s=2 g=0/0 h=1 z=1 L=762bafe n=2002 W=0
```

**本轮只读预检已实机通过。** 专用分区/尺寸/根镜像隔离条件通过，窗口第一和最后一块
均已读取，前后 GPT CRC 校验通过。`h=1 z=1` 分别表示首块和末块全零；
不代表中间所有块为空，也没有验证物理写入、FUA 或跨重启恢复。
`W=0` 是已编译的写入关闭标识，不能当成新增实测写入计数器。

按屏幕十六进制地址和本轮固定布局计算，候选窗口 LBA 为
`0x762bafe` 至 `0x762daff`，共 33562624 字节。
依据 64 GiB 分区和 1 GiB 尾部保留区反推，专用分区首末 LBA 为
`0x666db00` / `0x766daff`；这是由已通过的布局公式推导，并非本图另行显示的 GPT 原始转录。
窗口相对分区起点偏移 `0xfbdffe000`，与当前 8380219392 字节根镜像之间
相隔 59231952896 字节，超过本轮要求的 4 MiB guard。

同图 LS sc=1951、cap=512、drop=1433、live=6、hard=0、pass=17、pg=1。
`ACT #3` 在 pass 16 采到 syscall 5（open）成功返回 fd 4，路径为
`/Applications/MobileSMS.app/MobileSMS`，回溯 n=16/0。它表示 lsd 成功打开该文件，
不能当成 MobileSMS 应用已经执行或 seeding 已经完成。
IN 在本次快照中 absent，不能据此断言其从未启动或依赖失败。

显示 copy/retire=3/3，ABI5 n/map=3、reject=0、rc=0，最新 sample=B:0；
当前仍没有非空白用户态首帧证据。不能用不同启动的累计计数比较运行速度。

原照片哈希与逐字段转录在 `out/run88-analysis/hardware-20261029-122250.json`。
本次只更新实机记录，运行时代码、镜像和手机状态均未修改。
下一工程阶段是持久 overlay 接线、首次初始化和重启恢复验证；在允许覆盖候选窗口前，
还需完整检查该窗口现有内容。无需重复构建相同的首尾块预检。

## 镜像

```text
UniXNU-fairlady-run88-store-readonly-boot.img
76,877,824 bytes
SHA256 45e6cbd1bde1e9e35f0344a32c92feac8c717af00d963883de7a2ffb285498d2
source kernel 3fff79a4dae5cfc16796e0bd361f1a8ab4f74690e09102ec1c86d06948d13444
prelinked     cf1d5dda61c29d25a8cabc356e196f6145edad2b2638b0df915753edce6450de
```

```sh
cd /home/osilvfe/Documents/dev/UEFI
fastboot boot UniXNU-fairlady-run88-store-readonly-boot.img
```

即使实机 `s=2`，后续真正持久化仍须另行处理：整个候选窗口已有内容的保留策略、
首次 seed 身份和容量、FUA/恢复验证，以及 Run 78 O_EXCL 初始化与已有持久文件的冲突。
不能把修改一个启动参数当成已完成这些接线。统一 21H461 全系统仍是独立的后续工作。
