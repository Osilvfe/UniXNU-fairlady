# launchd 启动：Run 28

**已知回归：Run 28 路径探针错误地传入空的 `copyinstr` 长度指针，实机发生 panic。
请使用 [Run 29](launchd-exec-run29.md)，需要回退时使用 Run 27。以下保留当轮设计及构建记录。**

## Run 27 实机观测

照片 `2026-10-25-13-22-10-920.jpg` 显示：

```text
SystemOS cache verified at /private/preboot
DYLD_SHARED_CACHE_DIR injected into PID 1
/usr/appleinternal/sbin/launchd.development
SystemOS Run 27: mount-stage tracing; mode=1
existing dyld cache reused
SystemOS cache verified at /private/preboot
DYLD_SHARED_CACHE_DIR injected into PID 1
```

缓存主文件的 `vnode_lookup()` 已成功，挂载阶段取得实机进展。
这不等于 dyld 已打开所有子缓存、完成代码签名校验或映射共享缓存。

检查实际预链接内核的 `_load_init_program`，其 DEVELOPMENT 默认候选路径
先是 `/usr/appleinternal/sbin/launchd.development`，再是 `/sbin/launchd`；
`launchdsuffix` 启动参数还可覆盖选择。当前 payload 未传该参数。
因此仅出现 `.development` 路径不足以判定 release 启动失败，
也不能判定已经执行用户态指令。

Run 27 未输出 `___mac_execve` 的返回值，无法从最后一屏区分
调用尚未返回、候选文件不存在、镜像加载错误和后续用户态问题。

## Run 28 诊断

保留 Run 27 的 mode=1、`/private/preboot` 优先挂载、缓存探测和环境注入逻辑。
不新增权限、签名或错误返回值绕过。

调用 `___mac_execve` 前，用 `copyinstr()` 将用户地址中的路径复制到内核栈，
输出 `PID1 exec <path>`，不直接解引用用户指针。
调用返回后输出 `PID1 __mac_execve ret=0xXXXXXXXX`。
日志保存完整 32 位状态，包括负值的二进制表示，同时原样返回原始 `x0`。
路径诊断复制失败不覆盖真正的 exec 返回值。

在六个已核对机器指令的调用点增加入口及返回探针：

| 标记 | 调用 | 返回类型 |
| --- | --- | --- |
| `cloneproc` | `cloneproc()` | 线程指针，仅记录 NULL / non-NULL |
| `activate` | `exec_activate_image()` | BSD 状态 |
| `load_machfile` | `load_machfile()` | `load_return_t`，不是 BSD errno |
| `copyout_strings` | `exec_copyout_strings()` | BSD 状态 |
| `switch_task` | `proc_exec_switch_task()` | proc 指针，仅记录 NULL / non-NULL |
| `signature` | `process_signature()` | BSD 状态 |

入口输出 `exec-stage <标记> begin`，整数返回输出
`exec-stage <标记> ret=0xXXXXXXXX`。某阶段只有 begin 而没有返回，
说明在当前可见日志中尚未观察到该调用返回，不能直接断言函数内部死锁。

`___mac_execve == 0` 也不能单独证明 launchd 正常运行：
XNU 在激活越过不可回退点后，部分失败路径会先安排终止再返回 0。
需要联合阶段日志、异常/退出日志及后续实际进程行为判断。

包装器保持 16 字节栈对齐，保存并恢复参数 `x0..x7` 和被调用者保存寄存器，
不截断线程或 proc 指针返回值。这六个调用均没有第九个及之后的栈传递参数。
挂载探针支持迁移已核对的 Run 27 分支；其余未知调用点指令仍会拒绝修改。
总注入大小为 4680 字节，小于 5712 字节洞容量。

## 主机验证

- 15 项实际 ARM64 汇编仿真及内核分支落点测试通过。
- 覆盖两种 launchd 路径、零/正/负返回值、copyinstr 失败、全部六个 exec 包装器，
  并保留原有挂载、copyout、根设备过滤和 ABI 回归覆盖。
- 仿真桩会破坏 `x1..x18`，检查返回值、参数、栈和被调用者保存寄存器。
- 9 项启动容器测试和 3 项 ADT 测试通过。
- 重复打补丁前后内核 SHA-256 一致。
- 从最终 boot v4 镜像解压验证 BootShim、UEFI FD、原厂 DTB、空 Android ramdisk
  和内嵌 FAT payload，并从实际内嵌 FAT 提取内核与输入逐字节比较。

主机测试不代表 Run 28 已在手机上通过。本轮未执行设备启动或分区写入，
不访问 Android `/dev/block/sda15`。

## 构建与回退

上游仍为已同步的 `16e592abee8a550dec8154ed1f38b5ebc4f16213`，
本地 PMGR 适配提交为 `eb4405b194dc9af57341a121f36fbf5ba6393b64`。
继续使用该工作区的最新打包工具；XNU 没有重新源码编译。
设备仓库 `upstream.rev` 仍保留原有源码构建基线。

从设备仓库应用补丁并运行测试：

```bash
python3 scripts/patch-fairlady-kernel.py
python3 scripts/test-fairlady-mount-hook.py -v
```

从 `../UniXNU` 打包：

```bash
./unixnu build payload -D ../UniXNU-fairlady --out ../UniXNU-fairlady/out \
  --kernel ../UniXNU-fairlady/out/fairlady/kernel/kernel.prelinked.macho \
  --trust-cache ../files/fairlady/seeds/fairlady-iphonex-trust.bundle \
  --uefi ../Mu-Silicium
./unixnu bootimg -D ../UniXNU-fairlady --out ../UniXNU-fairlady/out \
  --uefi ../Mu-Silicium \
  --fd ../Mu-Silicium/Build/fairladyPkg/RELEASE_CLANGPDB/FV/SILICIUM_UEFI.fd \
  --dtb ../files/fairlady/fairlady.dtb \
  --ramdisk ../UniXNU-fairlady/out/fairlady/payload/payload.img \
  -o ../UniXNU-fairlady-run28-boot.img
```

内核 SHA-256：
`303e10983d6d433ebfd963831efee8ad3768107e841475b285e6ad4e44f4b723`。

启动镜像为 11,509,760 字节，SHA-256：
`33ecf47b401693d8dfe1ae43a4215ece3ad57e5ea5ebe9c34f1a383962e4a68b`。

在 UEFI 工作目录临时引导：

```bash
fastboot boot UniXNU-fairlady-run28-boot.img
```

拍摄最后一屏，重点保留最后的 `PID1 exec`、`exec-stage` 和 `ret=0x...`。
`UniXNU-fairlady-release-boot.img` 同步为 Run 28 别名；
`UniXNU-fairlady-run27-boot.img` 保持不变，可用相同方式临时启动回退。
Run 27 内核及其汇编对象保存在 `out/fairlady/kernel/kernel.prelinked.run27.macho`
和 `out/fairlady/kernel/mount-hook-run27.o`。
