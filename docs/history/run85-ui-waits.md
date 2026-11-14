# Run 85：空白提交后的 UI 服务等待

## 实机依据与本轮目标

Run 84 照片 `2026-10-28-17-48-58-317.jpg` 显示：

```text
HUD copy=3/0 retire=3 sample=B:0 n=3
ABI5 n=3 map=3 reject=0 rc=0
```

三次匹配请求均完成转换，最新返回成功，复制和原完成路径均已有观察。
最近采样为后端明确的 blank 请求；累计 `n=3` 不证明三次全是 blank。
不能把 HUD 当作用户态 UI，更不能凭此宣布首帧成功。

原三行 HUD 隐藏了已有 BB/SB 首错与退出记录；原过程采样仍只针对 CM/C1/C2，
既不能排除 UI 服务退出，也看不到其当前等待。先补齐这一盲区，不继续猜测 wire 字段。

## 源码变更

- `XNU_FAIRLADY_UI_ROLE_PROBE` 默认关闭，本轮只在 probe 与 console 编译中显式开启。
- SB、BB、RB（runningboardd）各自拥有两个不重叠槽：主线程和最多一个候选工作线程。
  不把旧 CM 工作线程的槽位直接改名，避免跨进程覆盖。
- 复用独立五秒 worker；`proc_lock` 下取得主线程引用，task try-lock 下引用 map 和线程，
  退出进程枚举后才读取用户 map。各引用均释放，不 suspend/resume、不改用户寄存器。
- 每个 task 最多检查 16 个线程表项，每个选中线程最多读取 12 对 FP 链。
  首个等待且非 parked-workqueue trap 的工作线程只是候选，不能称作渲染线程。
  名字仍可能经 fork 继承，需结合 PID/PPID、image、slide 与原程序符号判断。
- HUD 第 1 行保留 copy/retire/sample，第 2 行保留 ABI5；第 3 行为 BB/SB 的 `X/E/st`，
  分别表示名字退出累计数、非零退出信息数、首次失败原始 wait status（十六进制）。
  `st=0` 也可能伴随 namespace/code 非零，`E` 才是完整失败判定，不将其都当正常退出。
- 没有首错时，其余九行分别显示三个角色的主线程状态、最后四个主线程回溯地址、
  一个候选工作线程及其最后三个回溯地址。`M` 是所取的首个 BSD 线程，不保证是合成器。
  `s=状态/已采到调度状态`，只在 WAIT 且非 RUN 时读保存寄存器；`n` 为取得的回溯数，
  `e=主映像读取错误/回溯读取错误`。`b数字` 是回溯起始下标；主行 `b=地址` 才是主映像基址。
  地址保留原值，符号化时使用各角色的 shared-cache slide；不把零地址解释为正常等待。
- 已有首错时，九行切为原八行 SB/BB 首错与 dropped 计数，异常原因不因 scanout 消失。
  失败复制仍归还控制台，真实 panic 仍接管并冻结。

固定区域 x=12、y=168，最多 80 列 × 12 行，高 336 像素，完整重绘最多 322560 次
对齐像素写入（1216×2640 的约 10.05%）。空闲仅重绘文本变化行；内容全部不变时零像素写入、
零 framebuffer barrier。成功复制后强制重绘以免真实 scanout 擦掉缓存文字。
相较 Run 84 区域变大，但不再每秒重画整块；没有新增源表面扫描、逐 syscall 绘制或全屏清除。
仍只适用于当前 `cpus=1` 诊断，不宣称 SMP 安全、零开销或长期生产覆盖层。

## 上游记录与本机差异

### Pong：确有 RunningBoard 握手阻塞与修复回执

已 fetch 核对 `Chengdong-Yu/UniXNU-pong` 的 main：
`9c232305f414760007e3fd824888600a1832a29d`。记录在
[migration/ipados18/services.md](https://github.com/Chengdong-Yu/UniXNU-pong/blob/9c232305f414760007e3fd824888600a1832a29d/migration/ipados18/services.md)，
services33–35：

1. SpringBoard/backboardd 的原生 RBS handshake 重试阻塞 QuartzCore shared_server_init。
2. 最终定位为缺少 VERSION_1 消息过滤 provider 时，端口查询返回 KERN_NOT_SUPPORTED，
   而该版 libxpc 只接受 KERN_SUCCESS 或 KERN_INVALID_CAPABILITY。
3. services34 在验证两项接收权之后报告缺少可选能力；services35 补录用户确认进入系统界面。

那是 22H374/iPadOS 18。我们使用原始 Sandbox/AppleMatch，不能假设缺少同一 provider；
本机尚无相同等待栈或查询返回值。20H392 cache 确有 `_mach_port_is_connection_for_service`
导出，但仅有导出不证明失败分支被调用。未复制其返回值补丁或假报握手成功。

### 一加 13T：更接近的完整 CPU/GOP 启动记录

用户提供 [设备页](https://unixnu.com/zh/devices/oneplus13t)，页面引用固定设备仓库
`IssacL04/UniXNU-Pagani_SM8750@9a6b057527429159a531f37c3af5b7235806caf1`。
已读取其 [README](https://github.com/IssacL04/UniXNU-Pagani_SM8750/blob/9a6b057527429159a531f37c3af5b7235806caf1/README.md)、
[STAGE6 第 39 次](https://github.com/IssacL04/UniXNU-Pagani_SM8750/blob/9a6b057527429159a531f37c3af5b7235806caf1/STAGE6.md#第-39-次候选补齐进入初始化向导的运行条件)、
board.toml 与 prepare-ram-data.py；本地原文位于 `out/run85-analysis/oneplus13t-*`。

| 项目 | 13T 已实测配置 | fairlady 当前配置与决定 |
| --- | --- | --- |
| 系统与预链接 | 全套 iPadOS 17.7.11 / 21H461 | 实际用户态 20H392，预链接 21H461；版本差异仍是 ABI 风险，不改根盘掩盖它 |
| 界面证据 | 第 39 次用户确认进入系统画面，未证明向导完成或桌面交互 | 只有最新 blank 提交与 HUD，没有非空白 UI |
| 呈现 | 单核、CPU 复制到 GOP，无 GPU 加速 | 相同路线；这支持路线可行，不代表本机已具备全部前置条件 |
| 软件刷新 | work-loop 60 Hz、固定节奏属性 | 当前后端已有定时器与真实原版通知绑定；不能再称为完全遗漏，固定节奏/订阅仍需对应实测 |
| HID | 原始 IOHIDFamily、匹配加载 IOHIDEventDriver、等待 IOHIDResource | 当前 28 组件没有这两项；作为明确配置差异核对，不把触摸缺失直接认作不能出帧 |
| 内存/Data | 真正申请 4 GiB 连续窗口、1 GiB 稀疏 APFS Data | 已确认真实 512 MiB、32 MiB 种子；不伪报容量、不关 jetsam，不复制其硬件地址或分区布局 |
| 兼容处理 | 四处固定 21H461 用户页修复、八项停用任务、有限 keystore 状态 | 不适用于本机 20H392；不照搬偏移、不新增 keystore 状态替身或批量停服务 |

13T 第 39 次是整组修改的成功，原文也没有逐项确定最后阻塞的唯一根因。
有价值的下一步是用本机等待栈对照其 IDS/location/AttentionAwareness 等依赖，核对真实刷新订阅、
HID 匹配与资源压力，而不是按硬件代际推断兼容，或继续盲改已成功的 selector 5。

## Run 85 实机补记：2026-10-28 18:22

照片 `2026-10-28-18-22-24-365.jpg`：copy/retire 仍为 `3/3`，最新样本 `B:0`；
ABI5 `n=3 map=3 reject=0 rc=0`。BB/SB 名字退出计数均为 0，没有本图捕获的 panic 或首错。
这不是服务全部健康或三次样本全为空白的证明。

本次三个角色的 shared-cache slide 均为 `0x16ad0000`，已按原始 20H392 cache UUID
`8f970452c9e33e88b114feb1864bc9e0` 符号化并核对实际调用指令：

| 采样角色 | 实际观察 |
| --- | --- |
| SB 主线程 PID 26/PPID 1 | `mach_msg2_trap`；回溯经过 `_LSContextInitCommon`、`_LSCopyServerStore`、`LAUNCH_SERVICES_WAS_ASKED_TO_PERFORM_BLOCKING_IO_ON_THE_MAIN_QUEUE`、NSXPC 消息发送 |
| BB 候选工作线程 W4，PID 56 | `mach_msg2_trap`；回溯经过同一 LSContext/ServerStore 和 `LAUNCH_SERVICES_IS_RESEEDING_ITS_DATABASE_AND_MAY_BLOCK` 包装函数 |
| RB 主线程 PID 25 | `CFRunLoopRun`/`CFRunLoopRunSpecific` 中的消息等待，未显示 RBS handshake 重试 |
| RB 候选工作线程 W1 | 与 BB 工作线程相同的 LaunchServices server-store 等待 |
| SB 候选工作线程 W1 | `__ulock_wait` 和 dispatch 工作线程底部，当前显示的尾部回溯不足以识别锁的业务归属 |

原始 `_LSCopyServerStore` 两条分支实际调用上述两个包装函数；二者调用的 Objective-C stub
均明确装载 `getServerStoreBlockingWithCompletionHandler:` selector 并转入原版 `objc_msgSend`。
因此这是 LaunchServices 阻塞式服务端 store 请求的实际证据，不只是按近邻符号猜测。
包装函数的 RESEEDING 名字不是服务端数据库状态观测，不能据此宣布数据库损坏、正在成功重建，
或已经证明 lsd 崩溃。单张照片也不能证明持续死锁或等待时长。

BB 主线程的 `M=4/1 pc=0` 表示已采到 TH_RUN 状态；源码只读取非 RUN 的等待线程寄存器，
这里的零 PC 是有意不采集，不是零地址执行异常。`0x41` 是 TH_WAIT|TH_WAIT_REPORT。
RB 的 `e=0/3` 是主映像读取成功、回溯在后续非法返回地址处停止，不是 RB 返回 errno 3。

这张图不支持直接套用 Pong 的 RunningBoard 握手补丁，也没有把版本差异证明为本次等待根因。
若该等待持续，下一步优先检查本机 lsd 的存活、数据库初始化和原始服务请求/依赖，
而非继续调整已经完成的显示 wire 转换。完整版本统一仍是独立的主线建议。

原始转录、地址、callsite 与 selector 核验保存在
`out/run85-analysis/hardware-20261028-182224.json`；可复跑
`python out/run85-analysis/symbolicate-hardware.py`。本次只读分析与文档补记，不修改运行时代码、
不产出新的镜像，也不操作手机或磁盘。

## 构建和检查

```sh
python scripts/test-fairlady-ui-probe.py
python scripts/test-fairlady-ui-roles.py
python patches/run85/build-source.py
python patches/run85/build-image.py
python patches/run85/verify-abi.py
python patches/run85/verify-container.py
python patches/run85/verify-services.py
```

通过的主机检查：

- 实际旧 CM probe 与新三角色 probe 的 ASan/UBSan；独立进程、map/线程引用、不改寄存器、
  16 项上限、12 帧链、失败/争锁、重复名字与卡住 worker 时的快照隔离。
- 实际三行和十二行 HUD 的 ASan/UBSan：1216/960/360 宽度、准确区域与像素预算、
  字形解码、变化行抑制、真实复制后重绘、已有首错/退出可见、copy gate 和 panic 冻结。
- 十一项原控制台回归、原 adapter 观察函数、实际 wire、原 timestamp setter/ingest/store
  与四个原 dispatch 正负对照。源内核及最终预链接的 MMU-off 物理入口对齐执行通过。
- 原 GOP、Fairlady adapter、wire bridge、original bindings 四个 archive 成员与 Run 84 逐字节一致；
  只替换 process probe。没有重复 archive 成员、没有早期运行时 helper imports。
- 独立 Android/FAT 回读只改变 kernel；正确 Run 36 Shim/UEFI/DTB/signature、ADT、参数、
  原 trust、RAM 种子、512 MiB owned RAM、真实 Sandbox/AppleMatch 和 28 组件均保留。
  当前源文件与复用输入哈希均复核，未操作手机。

报告位于 `out/run85-analysis/`。改前源码保存在
`out/run84-analysis/source-snapshot-before-run85.tar.gz`；本轮保留当前源码归档。
仍依赖历史对象与用户目录工具链，不宣称全新 checkout 无额外输入即可重建。

## 镜像与实测请求

```text
UniXNU-fairlady-run85-ui-waits-boot.img
76,877,824 bytes
SHA256 377be030f8856becba5301ea852cb3026c4d372262c700169edd26ad210a2cfb
source kernel e22197da5686e4e3aa467df44d845b2f66123c6bec11fc31242e077212e545d0
prelinked     e55c9cfde376b31b4a321f2db3bb3a05d6589d5dee30ad2da70b8543f9aa47e2
```

仅用户手动临时启动，不 flash：

```sh
cd /home/osilvfe/Documents/dev/UEFI
fastboot boot UniXNU-fairlady-run85-ui-waits-boot.img
```

交接后拍完整十二行；若出现首错，优先拍保留的 PC/回溯/原因。
若仍只有空白且没有变化，约 30–60 秒各拍一张即可，不必无期限空等。
本轮已实测并取得 LaunchServices 等待证据，仍是源码定位版，不宣称已经修复缺少 UI；五项未资格状态仍不变。
