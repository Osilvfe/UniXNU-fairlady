# Run 49 cache syscall 源码诊断

Run 48 实机仍以 namespace 6 / subcode 1 报告 `no dyld cache`，UFS reads 为
`0x145`、failures 为零。截图确认 launchd 的 MAC override 和进程签名检查完成，
但没有给出 cache 的打开、签名注册和 shared-region 映射结果。此前关于 carrier 的
推断尚未得到这次实机证据支持。

## 诊断范围

`CONFIG_XNU_INIT_CACHE_TRACE=y` 启用
`patches/run49/zzzd-init-cache-trace.patch`。它在 ARM64 `unix_syscall()` 完成
`arm_prepare_syscall_return()` 之后观察 PID 1 的实际用户返回状态：

- `ret` 直接来自保存的 `x0`，保留完整 64 位；`C` 来自 `PSR64_CF`。
- `sc` 为十进制 syscall 编号，`ret` 和 `path-copy` 为十六进制。
- 记录 open/openat（含 nocancel 和 dprotected 变体）以及路径 stat/access。
- 含 `dyld` 的成功打开结果会跟踪 fd 0–127，并记录其 read/pread、fstat、mmap、fcntl 和 close。
- `fcntl(F_ADDFILESIGS_RETURN=97)`、`shared_region_check_np=294` 和
  `shared_region_map_and_slide_2_np=536` 独立记录，不依赖最近的 fd。
- 匿名 mmap、已成功关闭的 fd 和越界 fd 不参与文件跟踪。

记录调用不写用户保存状态和 syscall 参数，不替换返回值。路径用 `copyinstr()` 有界读取；
若读取失败，`path-copy` 只描述观察器自身的复制错误，原 syscall 的 `C/ret` 仍单独保留。

`BootProgress.c` 只在内存中保留最后 8 条调用，panic 时才显示；正常启动不逐条刷屏。
新屏幕包括：

```text
RUN49 CACHE (hex) syscalls=...
16K blocks=... ready=...
carrier accept=... reject=...
CACHE CALLS (syscall decimal; C=1 errno; oldest first)
```

`16K blocks` / `ready` 是现有 native-4K 验签实现的全局计数，包含此前的 executable
准备工作，不能单独当成完整 shared cache 已通过的证明。carrier 两项直接读取上游
`native_owner_cache_carrier_accepts/rejects`。有 cache 记录时，普通阶段回放显示最后
4 条，为 8 条 cache 记录留出屏幕空间。

本次保留 Run 48 的双卷、owner policy 和 carrier 配置，调整范围为源码诊断与显示。
镜像仍是尚未实机验证的实验候选，五项 prelink 资格标志保持 `false`。

## 主机验证与产物

- 使用 XNU 的实际 ARM64 compile record 单独编译 `systemcalls.o` 成功，正式内核链接成功。
- 实际已应用的 observer 经过 C/ASan/UBSan 测试，覆盖 fd 0、openat、签名 errno/carry、
  64 位 mmap 返回、close、fd 边界、复制失败与参数保持。
- 实际 framebuffer renderer 和 panic entry 测试通过；1216×2640 的长路径/长 panic
  场景未发生文字裁切，环形记录在 panic 后冻结。
- 源码与预链接内核均通过原生 4K 验签实现检查。
- FAT32 检查通过，共 8 个文件；独立提取的 kernel 与预链接输入逐字节一致。
- 固定 Shim、UEFI FD、DTB、其他 FAT 文件以及启动参数均通过与 Run 48 的逐项比对。

```text
源码内核 SHA256
fb41b9c5c7c4b5ab1b52e8584b0dbee8602240e576c9d11489721c5af37579dc

预链接内核 SHA256
c500d549cf9a253720163c452eee06c5031f4d029a5a3e2d0cbff3ae9434c808

UniXNU-fairlady-run49-init-cache-trace-boot.img
80592896 bytes
SHA256 623e12c7a9ffdb64fd81dde26032a6be113a3197d1c698aee0c0addfbf65ae63
```

从 UEFI 工作目录临时启动：

```sh
fastboot boot UniXNU-fairlady-run49-init-cache-trace-boot.img
```

照片应包含 `RUN49 CACHE` 与 `CACHE CALLS`。优先根据实际返回值定位：
`sc=92/406 cmd=97 C=1 ret=55` 表示签名注册 EBADEXEC，
`sc=536 C=1 ret=1` 表示映射 EPERM，打开路径时 `C=1 ret=2` 表示 ENOENT。
首次 `sc=294 C=1 ret=c` 可以表示当前尚无 shared region，不应单独视作最终失败根因。

## 实机结果

照片 `2026-10-26-15-36-21-645.jpg`（SHA256
`ba4e28c027165306ee552eb396fe12f90ce2bb5e6acf3aa5185a869005ed10f0`）确认：

- `exec process signature accepted`，仍为 namespace 6 / subcode 1、`no dyld cache`。
- UFS reads `0x145`、failures `0`；PID 1 共完成 `0x39` 次 syscall。
- `16K blocks=0 ready=0`，carrier accept/reject 均为零。
- 最后八条是 launchd 的 stat/open，以及 `libSystem.B.dylib` 的 ENOENT、`/usr/lib`
  和 `/dev/console` 的成功 open。它们没有保留最早的缓存目录调用。

因此本次没有进入 cache 的完整 16K hash 预检或 carrier 判断，不能归因于载体拒绝，
也不能仅凭最后八条断言此前从未打开缓存目录。Run 50 保留独立的目录发现结果和首个
cache I/O、签名注册或映射错误，防止被后续普通路径探测覆盖。
