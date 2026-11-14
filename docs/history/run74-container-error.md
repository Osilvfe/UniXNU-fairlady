# Run 74：捕获原始容器错误码

## Run 73 结果与上游核查

照片 `2026-10-27-23-38-12-312.jpg` 的 BB 主程序基址为 `0x100823000`，
shared-cache slide 为 `0x356a8000`；归一化后，12 项首次抛出地址与 Run 72 完全相同。
SB 仍是原 `0x19b968ca8` 的 main-CADisplay 断言，BB 仍在系统容器 `libraryPath/cachesPath` 取到空路径。
**Run 73 补建两个服务家目录，没有解除本次异常。** 两个目录与原盘一致，作为基础初始化保留，
不再将其当作容器失败的已证实根因。`CM X=0 E=0` 仅说明没采到名字退出，不能说明 daemon 在运行。
原始字段、照片哈希与比较结果在 `out/run74-analysis/run73-observation.json`。

本轮重新 fetch 主仓库和 sheng：主仓库 `origin/main` 仍为
`0fc0fc1f9ddd0fbd4787738afef38667df5e0a95`，sheng 仍为
`08cde20edc3254ed6f7df8d0f5384fb887786e8f`。
检查现有补丁、Data 初始化和设备记录，没有找到可直接适用于本机 20H392 此异常的修复。
没有替换带必要修改的 controller，也没有套用其他版本的用户态偏移。

## 本轮只读探针

不继续猜目录，也不绕过 NSURL 的异常。新增 `ContainerCallTrace.h`，在已有
`syscall_trace` 的普通 EL0 SVC 入口，通过独立且默认关闭的
`XNU_FAIRLADY_CONTAINER_PROBE` 开关调用只读观察函数。
本轮记录的源码构建配方明确给 `sleh.o` 加 `-DXNU_FAIRLADY_CONTAINER_PROBE=1`；
通用完整构建默认不启用这个临时诊断开关。

只对首次 backboardd 名字对应的 PID 有界检查栈，每次最多 32 帧、最多 4096 次。
要求 IRQ 开启、64 位状态、对齐、单调栈链和 1 MiB 栈窗口；不持探针发布锁做 copyin。
只在原始 BaseBoard 容器失败路径的返回地址范围内，核对其调用者返回地址，再读
当前仍有效的错误局部变量。原函数 `0x18dd9e990` 的 SP/FP 指令证明局部变量位于 `FP-0x48`。
接受记录前还必须逐字节匹配原 20H392 cache UUID；不扫描堆、不读取任意指针链。
第一份有效错误通过 release/acquire 发布并保留；失败、超预算或未命中均不改变原 syscall。
BRK/abort 捕获路径不新增用户读取，用户寄存器、签名、根盘和退出策略不改。

这个办法依赖失败路径仍在栈上时发生一次 SVC，**不保证每次都命中**。
不能把诊断未捕获当作容器请求成功。已有主机测试使用 VFS/用户内存替身，亦不是实机结果。

两个原始容器 daemon 名字的 SVC 入口只记录 PID 和 trap 编号，不读取其用户内存。
既有 CM 行显示下列两种情况之一，不加行、不逐 syscall 绘屏：

- `MCM p=... error=... at=... CM p=...`：抓到原库容器错误码；它不是 POSIX errno。
- `MCM n=... m=... r=... CM p=... t=... X=.../...`：尚未取得错误；n 为尝试数，m 为候选命中数，r 为诊断读取错误。

`CM p` 非零也只证明采到该名字进程的一次 SVC，不等于 XPC 服务就绪。
原 BB 首次抛出栈和 SB 记录保留；仅拍完整面板即可，无须抄字段。

## 构建与产物

复用哈希固定的 Run 73 `kern_exec.o`，保留 34 个目录；仅源码重编控制台和 `sleh.o`，完整重链接。
源码补丁保存在 `patches/run74/zzzk-fairlady-container-svc.patch`，controller 保存同一默认关闭补丁。
配方、原始指令函数哈希、输入/输出哈希保存在 `out/run74-analysis/`。
针对性检查通过：入口探针的 IRQ/PID/UUID/预算/帧界限、首次保留、无绘屏与 panic 冻结，
原抛出栈、名字退出、实际 framebuffer 布局、源与最终预链接实际 ARM64 物理入口对齐、封装回读。
相对 Run 73 仅 FAT 内 kernel 改变；正确 Run 36 Shim/UEFI/DTB/signature、启动参数、ADT、
原始 trust、RAM Data 种子及 512 MiB owned window 不变。尚未实机验证，不声称修复容器或进入 UI。

```text
UniXNU-fairlady-run74-container-error-boot.img
75,857,920 bytes
SHA256 95ce1da641dbb0a3530b71179ce4d08bd6b7c24c1bf629e6c09384b81b43c707
source kernel 7dc9195c5ebb626872050a6062461ac48ac47aa37164dcd3b91cf6cbfecf48ef
prelinked     9f308d9c2de383e81d8f2a2cc289eef70f5c2f523fb1e32a8e5576828cc7313c
```

父目录临时启动，不 flash：

```sh
fastboot boot UniXNU-fairlady-run74-container-error-boot.img
```

## Run 74 实机补记：2026-10-28

照片 `2026-10-28-09-53-44-909.jpg`（SHA256
`d04b9ea4a37a1702eb922d8aff29b2eee34fca778d129e4c0096e07d9062d966`）拍到：

```text
MCM p=56 error=51 at=19f676a08 CM p=64
```

本轮探针确实命中；`51` 为十进制原始容器错误码，不是 errno。
固定 20H392 cache 的错误名表 `0x1d9bedb90 + 51*8` 指向 `XPC_INVALID_REPLY`。
原库 `0x1c4c3ccbc` 比较回复对象与 GOT `0x1daca13b0`，相等则跳至
`0x1c4c3cd64` 写入 `0x33`。该 GOT 解码到 `0x1dab5f3a0`，
其节点确认为 libxpc 的 `__xpc_error_connection_invalid_node`。
这将当前客户端错误定位到连接失效，而不是猜测缺少目录或 entitlement；
**仍未确定服务端为何未建立可用连接**。

本图 cache slide 为 `0x118d8000`，捕获返回地址归一化为 `0x18dd9ea08`，
与原 BaseBoard 错误路径一致。BB PID 56 的主程序基址为 `0x100a60000`，
首次抛出栈仍是系统容器 `libraryPath/cachesPath` 返回空路径后的 NSURL 异常；
SB PID 25 仍停在归一化 `0x19b968ca8` 的 main-CADisplay 断言。
`CM p=64` 只确认 daemon 名字进程执行过 SVC，不能证明 XPC 服务就绪。
画面中复制字段被镜头遮挡，不补猜其数值，也不声称已有 UI 首帧。

可复核原对象、指令及照片字段：`out/run75-analysis/check-container-error.py`；
结果为同目录 `run74-observation.json` 和 `original-container-error-disassembly.txt`。
下一轮改观察服务端，见 [Run 75](run75-service-state.md)。
