# Run 68：保留 UI 首次退出原因，修正 PID 1 采样

## 五张照片提供的证据

用户无需挑选字段；连续整屏照片已经足够用于本轮对照。
照片原路径、SHA256 和时序见 `out/run68-analysis/run67-hardware-observations.json`。

| 照片时刻 | alive（十六进制） | pages（十六进制） | pass | BB | SB | LD 名字命中 |
| --- | --- | --- | --- | --- | --- | --- |
| 18:13:00 | 3c | 89c5 | 12 | absent | absent | 1 |
| 18:14:15 | 85 | 3f7c | 27 | absent | 210 | 211 |
| 18:14:18 | 88 | 3a21 | 28 | absent | 213 | 1 |
| 18:15:04 | b8 | 35a7 | 38 | 244 | 246 | 1 |
| 18:15:08 | b8 | 35a7 | 38 | 244 | 246 | 1 |

- `LD=211` 暴露采样缺陷：fork 子进程在 exec 前继承 launchd 名字，不能称为 PID 1 更换。
- SB 的 PID 变化值得追查，但其他目标也存在继承名字的可能，不能据此宣布崩溃循环。
- 当前 thread.h 中 WAIT=1、RUN=4、UNINT=8、TERMINATE=0x10。BB 的 `s=9` 是等待，
  不是终止；SB 的 `s=4 pc=0` 是 runnable 时不采寄存器，不代表程序从未执行。
- 顶部 UC 保留最近历史 open；FD 在完整采样中 absent 不会清掉这条历史记录。
- pages 降至 0x35a7，接近已有 critical 计数，值得关注；还没有 jetsam 或退出状态证据。
  alive 是计数，不是精确墙钟；末两张相隔四秒、字段相同不能单独证明死锁。
- DISPLAY stage=10、open 成功仍不等于合成器提交。copy 字段有遮挡，不补抄为零或失败。

按照片的 shared-cache slide `0x2b4a4000`，用真实 20H392 cache 映射和匹配 UUID 的
local symbols 对照，BB PC `0x1cfadfcb0` 归一到 `0x1a463bcb0`，位于 dyld
`PrebuiltLoader::applyObjCFixups` 的 block 附近，当前指令为 `ldrsw`。
这是线程等待时的保存 PC，不是捕获到的异常，不能据此修改 dyld 或绕过 ObjC fixups。
LD 的 PC 对应 syscall 368 的 svc 返回点，kernel continuation 为 `_workq_unpark_continue`；
这是所选 workqueue 线程的等待，不能代表 PID 1 的所有线程。
local-only 符号表对 LD 给出的较远最近符号不是当前函数名，不拿它归因。

原提取的 `.symbols` 是空占位，ResourceFork 中是 decmpfs type 14（LZBITMAP），不是 LZFSE。
只在分析目录用 `sgan81/apfs-fuse@66b86bd525e8cb90f9012543be89b1f092b75cf3` 的解码器
解压，逐块核对长度、总长 592101376 和符号 UUID；没有改写原缓存或把符号文件装入镜像。
结果见 `out/run68-analysis/run67-user-pcs.json`；Apple 数据不进入源码归档。

## 源码改动与屏幕

1. `UiProcessProbe.c` 的 LD 只接受 `proc_pid()==1`；所有角色显示 `p=PID/PPID`。
   其他角色仍按名字取第一个实例，父 PID 用于帮助区分 fork 子进程，不伪装成完整任务身份验证。
   原有引用、try-lock、独立 worker 和用户页读取边界不变。
2. 复用已有 `kern_exit.c → boot_progress_exit` hook，不叠加新的退出拦截或改动错误处理。
   在 RAM 分别记录 `backboardd`、`SpringBoard`、`xpcproxy` 的退出次数、最近事件和首次
   非零 status/ns/code 事件。正常退出和其他 daemon 不会覆盖已保留的首次非零事件。
3. 固定 UI 区新增三行 BB/SB/XP，不恢复每 exec/exit 绘屏；仍由低频 poll 只重绘变化行。
   正常固定区域共 18 行；小屏不足 28 行时不启用扩展区。
   panic 包含这三行，实际现场重放为 33 行，在 1216×2640 和 960×1920 均未截断。

新增行示例（仅说明格式，不是实机结果）：

```text
SB X=2 E=2 first=210 st=9 ns=1 c=2
```

`X` 为该名字的总退出数；`E` 为携带非零 status/ns/code 的事件数。
有 E 时显示首次此类事件，后续 PID/原因变化不会刷掉它；没有 E 时显示最近正常退出。
`st` 是原始 wait status，十六进制；不能不解码就当成普通 exit code。
`ns` 是十进制的原始 OS reason namespace，`c` 是十六进制原始 reason code：
例如 ns=1 为 JETSAM、2 为 SIGNAL、6 为 DYLD、9 为 EXEC，但必须结合实际 st/c 判断。
`X=0` 只代表未捕获该名字的退出；不代表从未启动、没有 exec 失败或不存在其他名字的错误。
记录按退出时名字分类，也可能包含继承名字的子进程，不能把计数直接称为服务重启次数。
采集沿用 BootProgress 当前单 CPU/IRQ 保护约束；未声明多 CPU 资格。

没有修改 Apple 原程序、退出/异常策略、launchd/watchdogd 配置、签名或根盘校验。
没有增加 RAM 宣称值、禁用 jetsam、启用 GPU 或伪造显示成功。仍是有针对性的定位版，
不宣称修复首帧；需要下一次临时启动取得真实退出原因后再做根因修复。

## 构建、验证、保留

独立 `out/run68-build` 源码构建，没有覆盖 Run 67 产物。
20 条主机检查命令通过，新增首次非零退出保留、无关进程噪声、正常退出、SIGKILL/原始
wait status、64 位 reason、不绘屏/不读用户地址、panic 冻结和 LD 子进程负控。
主机 API stand-in 不冒充实机；真实 ARM64/iOS17 编译及完整内核链接通过。

封装独立回读、FAT/APFS 只读检查、固定 RELEASE loader 的实际 ARM64 ADT parser、
原生 4K 签名特征检查通过。与 Run 67 相比只有 FAT 的 kernel 改变；args、ADT、配置、
trust、RAM Data 种子、Run 36 Shim/UEFI/DTB/signature 均不变，owned window 仍为 512 MiB。
26 个原始预链接组件可执行段哈希不变；五项预链接资格仍为 false。
检查报告、准确 prelink/pack 命令、源内核均在 `out/run68-*`；源码增量和哈希归档在
`patches/run68/`。未安装系统目录工具，也未操作设备分区。

```text
UniXNU-fairlady-run68-ui-exit-boot.img
75,857,920 bytes
SHA256 8192e38ebd62b4a61ff4c98c2e02cf93229acbf170f178c07c84a1dec93e2964
source kernel e9b9714b7db4964fd45979b9d9fd55976514cfb1466b8e6fd9ab0a8b8303d0e9
prelinked     0e5de5b1e014613c1688a4f1de669378d0604fcedc1c240bb71c617b5dabdd3c
```

仅临时启动，不 flash：

```sh
fastboot boot UniXNU-fairlady-run68-ui-exit-boot.img
```

确认 RUN68 后拍整屏，最好包含新增 BB/SB/XP 三行。有变化再拍即可，不必逐个抄数字，
也不必等到 panic；短视频同样可用。下一步据真实退出原因选择内存、dyld 或服务依赖方向，
而不是再次凭复制计数为零猜测失败。

## Run 68 实机补记（2026-10-27）

用户提供的 21 张照片覆盖 18:42:39 至 18:45:19，确认 RUN68。
全部退出计数区域已目视核对；原路径、SHA256、时序和逐张计数保存在
`out/run69-analysis/run68-hardware-observations.json`，OCR 只作辅助。

- 首次 SpringBoard 名字退出：PID 25，`st=5 ns=2 c=5`，即 SIGNAL/SIGTRAP。
- 首次 backboardd 名字退出：PID 56，`st=6 ns=2 c=6`，即 SIGNAL/SIGABRT；
  同 PID 在进程采样中曾显示父 PID 1。
- 末图 BB 为 `X=14 E=14`，SB 为 `X=26 E=26`；计数为十进制。
  首次失败属于 SIGNAL，Run 68 没有保留每次后续原因，不能排除后续内存压力或 jetsam。
- XP 为 `X=184 E=0`，显示的最近状态为零；不能把这些退出计数称为崩溃循环。
- LD 已取到 PID 1。DISPLAY 仍为 stage 10，历史成功打开者为 `IOMFB_FDR_[89]`，
  RPC=0；没有合成器提交或首帧证据。该次启动末图 shared-cache slide 为 `0x490f0000`。

这组照片把下一步收敛到真实 SIGNAL 现场；仅有退出状态仍不足以确定触发断点或 abort
的函数。[Run 69](run69-ui-fault.md) 增加故障 PC/回溯采集，并记录最新上游的相关经验及其限制。
名字仍可能由 fork 继承，计数不直接等于服务重启次数；没有修改用户态程序来绕过错误。
