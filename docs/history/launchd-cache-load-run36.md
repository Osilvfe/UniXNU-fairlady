# dyld 共享缓存加载诊断：Run 36

## Run 35 实机证据

照片中 SCTLR_EL1 `0x34d4599d` 的 SPAN 已为 1，启动不再停在原 PAN 读权限重试。
现在 dyld 已运行，并通过 namespace 6、subcode 1 的退出负载报告
`/usr/lib/libSystem.B.dylib` 无法加载；尝试结果含 `no such file, no dyld cache`。
PID 1 随之退出，内核触发 `initproc failed to start` panic。

这证明推进到了用户态 dyld 的依赖解析，不代表 launchd 主体已成功执行。
panic 屏末尾的普通 copyio 缺页及成功返回记录不能替代 dyld 缓存失败的具体原因。
系统库主要位于共享缓存，不能因磁盘没有单独的 libSystem 文件就直接复制某个 dylib 修补。

## 本地二进制核对

使用从同一 RootFS 提取的 `/tmp/dyld`：

- `CacheFinder` 在 `0x17b34` 调用 `_simple_getenv` 读取 `DYLD_SHARED_CACHE_DIR`，随后打开目录。
- 主缓存文件名为 `dyld_shared_cache_arm64`，使用目录 fd 的 openat 打开主缓存及分片。
- 预检包含 fstat、pread、签名注册、首部 mmap 等步骤，再调用共享区域检查和映射接口。
- 同步核对了实际 `_unix_syscall` 结尾：它正常返回，尾调用的引用计数检查也正常 RET；
  不能把另一函数 `unix_syscall_return` 的 `thread_exception_return` 误套到本调用点。

既有 `dyld_flags |= 8` 影响 dyld 的缓存发现路径，不是共享缓存文件的内核授权。
XNU 的共享区域设置还检查根/预启动卷等条件；文件能 vnode_lookup 成功不等于可以映射。
本轮没有据此猜测某个 errno，也没有放宽签名、卷或缓存目录检查。

尝试按用户建议对单条下载命令使用 `127.0.0.1:7897`，但沙箱返回 socket operation not permitted。
外部源码下载未完成，没有修改全局代理配置；上述判断来自本地实际二进制及现有 XNU 代码。

## 新的限量采集

新增 `scripts/fairlady-cache-trace.S`，仅包装以下既有调用点：

- `0xfffffff0079fc5f0`：同步异常路径调用 `_unix_syscall`；保留原始参数及实际返回值。
- `0xfffffff007a22cd4`：本图 PID 1 退出 panic 的调用点；重放后原样跳向原 panic 桥接函数。

仅在已启用 init exec 诊断且当前进程 PID 为 1 时采集：

| 记录 | 范围 |
| --- | --- |
| `cache open` / `openat` | 路径含 `dyld`，包括目录、主缓存与分片；支持 syscall 5/398/463/218 |
| `cache fstat` / `pread` / `mmap` | 最近一次成功打开的上述 fd；排除负 fd 的匿名映射，关闭后停止追踪该 fd |
| `cache signature` | PID 1 的 fcntl F_ADDFILESIGS_RETURN（97）调用 |
| `cache check` | shared_region_check_np（294） |
| `cache map` | shared_region_map_and_slide_2_np（536） |

使用真正的内核 `copyinstr`，提供非空且不重叠的可写长度输出槽。
复制失败或路径过长时跳过记录，仍调用原系统调用，不替换其错误或保存状态。
路径只展示前 32 字节；返回值保留完整 64 位。

每行 `ret=0x... C=...` 是系统调用处理后的用户保存状态：
`C=1` 时 ret 为 errno，`C=0` 时为成功结果，例如 fd、字节数或映射地址。
首次 `cache check` 返回 `0xc`（ENOMEM，不是 EINVAL），不能单独当成缓存加载失败的根因。

最多采集 128 条，私有环形区保留最后 8 条已接收记录。
该区仍位于原 `__DATA` 虚拟尾部同一页，范围严格验证为 704 字节，无节区或符号重叠。
复用 init exec 已清零的 `+16` 计数，原 PAN fast_fault/vm_fault 结果调用点恢复为原指令，
避免两个采集器共用计数；其旧处理器保留但不再挂接。

每条记录走原生 stage 输出；同一路径发生 PID 1 panic 前，再按时间顺序重放私有区，
使最终 `RECENT STAGES (oldest first)` 留下关键缓存结果。
这是针对该退出路径的采集，不是全局日志包装，也不拦截所有 panic。
panic 参数、完整变参栈、原始 LR 和控制流均保持；不吞 panic 或伪造成功。

## 代码边界与验证

主挂载/exec 注入仍为 5656 / 5712 字节。
新处理器使用旧的异常向量之前的独立对齐空隙：`0xfffffff0073fd9a8` 至 `0xfffffff0073fe000`，
为 1208 / 1624 字节，剩余部分保持零；严格禁止越过正式向量边界。
Run 35 的整个 8192 字节正式向量及返回代码区逐字节未变，显示函数完整哈希也未变。
本轮保留 SPAN 修正，全屏无标志、不搬移整屏显存；不改用户态 dyld、挂载与安全策略。

- 15 项新缓存探针机器码测试与 43 项原挂载/exec/显示测试通过。
- 覆盖实际 copyinstr ABI、寄存器和系统调用结果保持、完整 64 位返回、过滤与限量、
  匿名映射/关闭 fd 排除、环形重放，以及 panic 原始参数和变参栈保持。
- 3 项设备/配置、9 项 boot 容器、3 项 ADT 测试通过，共 73 项主机测试。
- 从 Run 29 与 Run 35 迁移后的内核逐字节一致，重复打补丁哈希不变，两个对象无重定位。
- 最终 boot 容器与实际内嵌 FAT 核对通过，提取的内核逐字节匹配输入，且再次通过两套机器码测试。

本轮没有源码重编译 XNU，主机模拟不能代替实机。

## 产物

`UniXNU-fairlady-run36-boot.img`：11,509,760 字节。

启动镜像 SHA-256：
`8fc78049de1adce2b145ebfee318ce1839fb237b708216a40de38f82f89f03ea`。

内核 SHA-256：
`d9fcce62a646704eebcb245034fab6eccc304ef6e2641661c43e4033739828e9`。

```bash
fastboot boot UniXNU-fairlady-run36-boot.img
```

继续拍完整 panic 屏，特别保留底部 `RECENT STAGES` 的 `cache ... ret=... C=...`。
Run 35 镜像保持不变，默认 release 镜像仍为 Run 29；未执行手机启动或分区读写，
未访问 Android `/dev/block/sda15`。

Run 36 实机已提供打开、读取成功及签名注册 `EBADEXEC` 的记录，
后续离线复现与源码构建条件见 [签名根因](launchd-cache-signature-run36.md)。

该镜像后来再次从最终产物直接解包核验：Android v4 `ramdisk` 为空，kernel 字段是
`gzip(BootShim + 3 MiB UEFI FD + 180 MiB FAT) + DTB`；解压后三段及 DTB 均与打包输入逐字节一致。
因此 Run 36 是后续单变量回归应固定使用的正常拼接基线。
