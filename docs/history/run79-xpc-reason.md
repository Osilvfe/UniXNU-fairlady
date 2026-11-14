# Run 79：直接捕获原始 XPC 连接失效原因

## 证据与上游核查

[Run 78 两张实机照片](run78-initial-var.md#run-78-实机补记2026-10-28)仍有容器错误 51。
身份与同版 initial-var 修正保留，但都没有解除此错误。
补图后台栈属于磁盘回收任务，不能当作 lookup 失败点或死锁证据。

本轮解压同版 cache 的 `.42.dyldlinkedit`，使公开 export 查询真正可用。
原错误对象 export 与实际 GOT 核对确认，51 对应 `XPC_ERROR_CONNECTION_INVALID`，
不是 errno、目录缺失或通用超时返回。输入与解压报告在 `out/run79-analysis/`；
解压后 334,102,528 字节，SHA256
`28f6ec279c37bbe57303395835cab2d054c1a305c33890b425817eff92f04059`。
Apple cache 和符号数据不加入源码包。

官方主仓 `origin/main` 已 fetch 到 `40d21cc65171c3a24faa130a2a8e899f85790485`，
相对前次 `120067c` 为设备文档更新，没有新增可直接替换的 XNU 功能补丁。
另只读检查新列出的 Pong 仓库
`ffdad781cb16b42a1fb5c984f77998253b821d8c`：其最新主线已迁移 Darwin24/22H374，
也记录过容器 XPC 52、AMFI 请求 ABI 与用户态容器身份适配。
这些不是本机 20H392 错误 51 的已证实修复，不直接套用其版本地址、用户态改写、
开发权限放宽或服务调整。其 `container-path` patch 针对无容器环境变量时的返回契约，
也不能冒充本次原始 XPC 连接失效的修复。

## 源码采集

新增 `drivers/BootProgress/ContainerXpcTrace.h`，复用 Run 74 已显式开启的
`syscall_trace` 源码 hook，不增加用户态指令改写或断点。
只观察第一个 backboardd PID，维持原来的最多 4096 次 SVC、每次 32 帧预算。
若 MCM 错误先出现，不再立即停止所有观察，仍在原预算内尝试捕获连接原因。

仅识别准确原版调用返回地址，并从该活动函数真正保存的父寄存器槽取值：

| src | 原调用返回地址（未加 slide） | 指针与 status 来源 |
| --- | --- | --- |
| 1 | `0x1c4c3cc88` | MCM 同步请求调用 libxpc，子函数 FP-8 保存父 x19，即原连接；status 未知 |
| 2 | `0x1d1bef2bc` | libxpc init 调用 cancel，FP-8 为父 x19 连接，FP-16 为父 x20 原始初始化错误 |
| 3 | `0x1d1bf0008` | libxpc sent-event 调用 cancel，FP-16 为父 x20 连接，FP-8 为父 x19 原始发送错误 |

帧须 16 字节对齐，在当前 SP 以上 1 MiB 内且留有保存槽空间。
先核对准确 cache UUID，再验证用户地址范围、连接类型与 kind，
经原版 dispatch label 字段取得服务名，只接受
`com.apple.containermanagerd` 或 `.system`。
原连接 `+0x58` 的 cancellation 记录包含 code 与 reason 文本指针，
文本最多 192 字节，过滤控制字符，截断明确显示 `~`。
还保留 state、receive/send port name、target UID、peer PID 与 flags。

不持有 proc/task/thread 锁，不分配内存，不在 IRQ 关闭或 panic 路径读用户内存。
不扫描堆，不遍历对象图，不在后续 SVC 重用旧指针；每次都重新从活动调用帧取得对象。
只保留第一个已取得文本的取消记录，后续不会由其他连接覆盖。
这是有界、尽力而为的只读诊断，不向服务注入消息，不改变任何返回值。

## 屏幕与字段

正常面板仍为十二行：CM 三行、XPC 六行、BB/SB/MCM 三行。
XPC 替换原 C1/C2 泛化采样，不添加每事件绘屏；原后台采样对象仍复用，
本轮没有将其从链接中删除。BB/SB 首错仍保留在 RAM，panic 时恢复。

- `XPC ... src=`：实际服务名和上表采集来源。
- `state/uid/peer/ports`：该次快照；UID 可为原 API 的无目标哨兵值，peer=0 不自动等于服务未启动。
- `cancel/status/flags/r`：原取消分类、来源相关状态、flags、读取/文本错误。
  src=1 的 `status=NA`，不能将其解释为 lookup 成功；src=2 也须结合 reason 区分 lookup 或端口初始化。
- 后三行 `>`：原版失效原因文本；不是本项目推测或替代错误。
- `pending`：预算内尚未捕获，m 为命中活动帧数、r 为读取错误，不能当作连接正常。

单次错误取证不保证覆盖所有服务，也不能证明主 CADisplay 或首帧已成功。
本轮没有再猜目录，也没有关闭 launchd/watchdogd、签名、根验证、异常或 jetsam。

## 构建与验证

只重编控制台，复用准确 Run 78 initial-var 的 `kern_exec.o`、Run 74 `sleh.o`、
Run 78 显示 archive 与其余平台对象，再完整链接、预链接和打包。
本轮复用对象在链接前后均核对哈希；构建脚本和精确命令在 `patches/run79/` 与
`out/run79-analysis/`。不是对新内核运行绝对地址二进制 patch。

```sh
python patches/run79/check-cache-abi.py
python patches/run79/build-source.py
python patches/run79/build-image.py
python patches/run79/verify-container.py
```

构建拒绝覆盖已有源内核/预链接，依赖前轮保留的工具链、对象、编译记录和原始输入。
这些不是不带现场输入的一键完整重建入口。

已通过：十项实际控制台代码 ASan/UBSan 回归、新活动帧/连接类型/服务名/UUID/地址/
文本边界负控；原版调用保存槽和错误 export 静态核对；源内核与最终预链接的
MMU 关闭物理入口对齐执行检查；独立 Android/FAT 回读。
相对 Run 78 仅 FAT 的 kernel 改变，Run 36 Shim/UEFI/DTB/signature、iPhone10,3/D22 ADT、
启动参数、原始 20H392 trust、32 MiB 初始 Data 种子均不变。
真实 owned RAM 仍为 512 MiB，Data 仍无 SEP/密码加密、重启丢失，不写手机分区。

## 产物与实测要求

```text
UniXNU-fairlady-run79-xpc-reason-boot.img
76,230,656 bytes
SHA256 2ea55428083d9358972bab3b5589e7b2020cae6b3304262999a15fa1d60d8b05
source kernel 5941d523c1e4d85eed578c4f226dec6ca150fce7d61fae8658f76840dcf4d265
prelinked     aa25947560ecbcadf47ee054e0ee88768f21b3fefaa6d19366187ad60679482f
```

父目录执行临时启动，禁止 flash：

```sh
fastboot boot UniXNU-fairlady-run79-xpc-reason-boot.img
```

约 30 秒拍包含 XPC、cancel 和三行原因文本的完整面板即可，不必继续长时间空等。
若始终 pending，也拍一次完整面板；若出现真实新 panic，优先拍 panic。
本轮是针对性根因取证版，**尚未实测，不宣称已修复 XPC 或进入 UI**。

## Run 79 实机补记（2026-10-28 13:48）

`2026-10-28-13-48-31-406.jpg` 确认活动帧采集成功，读取错误为 `r=0/0`：

```text
XPC com.apple.containermanagerd src=1
state=4 uid=4294967294 peer=0 ports=2d03/0
cancel=3 status=NA flags=101 r=0/0
failed at lookup with error 159 - Sandbox restriction
MCM p=56 error=51 at=19f576a08 CM p=64
```

cache slide=`0x117d8000`，原 MCM 调用点仍归一为 `0x18dd9ea08`。
UID 是无目标的 `-2` 哨兵，不是进程 UID；src=1 没有单独取得 status，
但原失效文本明确给出 lookup 错误 159。不能将它直接解释成某条真实 Sandbox 规则拒绝：
当前预链接并没有包含 Sandbox，缺失检查接口同样会使 launchd 按拒绝处理。
CM 对象存在与主线程等待仍不代表客户端建连成功，尚无 UI 首帧。

下一轮补齐真实 Sandbox 装载，并用源码检查其注册，见 [Run 80](run80-sandbox-policy.md)。
