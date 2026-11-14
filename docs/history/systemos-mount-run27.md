# SystemOS 挂载：Run 27

## 上游同步

先将 `UniXNU/` 同步到上游 `16e592abee8a550dec8154ed1f38b5ebc4f16213`。
上游重写过 `main` 历史，因此只重放了本地的 PMGR payload 检查适配，
该提交由 `84eb174` 变为 `eb4405b`。原有分区工具和驱动工作区改动保留。
重命名后的通用驱动子模块按上游提交检出，原有带修改的旧驱动目录保留。
同步前的 Git bundle 和工作区差异保存在 `../out/upstream-sync/`。

Run 27 使用更新后的 `UniXNU/` 打包工具。fairlady 既有的 Android Boot v4、
内嵌 FAT payload 和连续 DTB 支持已迁回此工作区的 `scripts/unixnu/bootimg.py`，
并保留新版上游的错误提示。

本次基于 Run 26 的预链接内核增量打补丁，没有重新编译 XNU。
设备仓库的 `upstream.rev` 仍是原有源码构建基线 `d9460ebbbf43...`；
以下命令从已更新的主仓库执行，不使用设备包装脚本的旧缓存。

## Run 26 的观测与本地证据

照片 `2026-10-25-12-55-30-191.jpg` 中，SystemOS 仍未挂载成功，
`disk3s1`、`disk3`、`disk1`、`disk1s1` 的可见错误为 `EBUSY (0x10)`。
仅凭该错误不能判断是目录冲突、设备占用还是 APFS 内部拒绝。

对本地 `unixnu-root-full.img` 的 OS 窗口进行离线检查，确认：

- 根卷 UUID 是 `DADD93F8-DBBF-4B17-A1DF-0F11E64172F7`。
- `/private/preboot` 存在，是目录；`/mnt1` 不存在。
- SystemOS 镜像含 `System/Library/Caches/com.apple.dyld/dyld_shared_cache_arm64`。

因此 Run 27 优先尝试 `/private/preboot`，而非不存在的 `/mnt1`。
同时根据实际 `rootvnode` 跳过根卷设备和其所在容器，减少无意义的 `EBUSY` 日志。

## 挂载路径与诊断

先通过内核 `vnode_lookup()` 检查三种位置的缓存文件，若已可见则直接使用，避免重复挂载。
新挂载返回成功后也必须找到缓存文件，才允许发布 dyld 环境变量。
仅找到设备节点或得到 `mount() == 0` 均不再打印缓存就绪。

新的 `mount-stage` 日志标记错误来源：

| 标记 | 来源 |
| --- | --- |
| `coveredvp` | 挂载点准备，包括刷新、失效处理和已覆盖目录检查 |
| `setmounting` | 设备节点挂载状态检查 |
| `device_open` | `VNOP_OPEN` |
| `device-vcount>=2 EBUSY` | XNU 因设备打开引用数拒绝挂载的分支 |
| `filesystem` | `VFS_MOUNT`，包括 APFS 自身的挂载返回值 |

这些探针保留原函数的返回值，没有把 `EBUSY` 改成成功。
用于记录错误的四个函数包装器检查了参数、栈和被调用者保存寄存器。
五个补丁分支均校验目标地址，未知原始指令会使补丁脚本中止。

旧图形钩子中无条件打印的“PID 1 loaded and signature verified”、
“entering EL0 userland”和“bootstrap complete”已移除。
其实际位置只是 `load_init_program()` 返回后，不能作为用户态成功运行的证据。

## 验证与构建

已通过 11 项 ARM64 仿真测试及 9 项 Android boot 容器测试。
还需实机确定缓存能否就绪，以及剩余 `EBUSY` 的实际来源。

从设备仓库执行补丁与仿真测试：

```bash
python3 scripts/patch-fairlady-kernel.py
python3 scripts/test-fairlady-mount-hook.py -v
```

从 `../UniXNU` 执行新版上游打包工具：

```bash
python3 scripts/test-bootimg.py -v
./unixnu build payload -D ../UniXNU-fairlady --out ../UniXNU-fairlady/out \
  --kernel ../UniXNU-fairlady/out/fairlady/kernel/kernel.prelinked.macho \
  --trust-cache ../files/fairlady/seeds/fairlady-iphonex-trust.bundle \
  --uefi ../Mu-Silicium
./unixnu bootimg -D ../UniXNU-fairlady --out ../UniXNU-fairlady/out \
  --uefi ../Mu-Silicium \
  --fd ../Mu-Silicium/Build/fairladyPkg/RELEASE_CLANGPDB/FV/SILICIUM_UEFI.fd \
  --dtb ../files/fairlady/fairlady.dtb \
  --ramdisk ../UniXNU-fairlady/out/fairlady/payload/payload.img \
  -o ../UniXNU-fairlady-run27-boot.img
```

内核 SHA-256：
`232c8b32e48f8cf345fd03aaf9610c5cb49b84a08f401eb85c9db0cad6075998`。

镜像为 11,505,664 字节，SHA-256：
`3c368959c86183a7e98a24bbb02d84910b50a9d139dd41e4d36a438b011aa555`。

从 UEFI 工作目录临时引导：

```bash
fastboot boot UniXNU-fairlady-run27-boot.img
```

缓存就绪标记是 `SystemOS cache verified at ...`；
若失败，记录 `mount-stage ...` 和紧随其后的设备、挂载点及错误码。
本轮没有操作手机分区；Android `sda15/userdata` 仍受保护。

## 实机后续

照片 `2026-10-25-13-22-10-920.jpg` 已出现
`SystemOS cache verified at /private/preboot`，后一次尝试还出现
`existing dyld cache reused`。这确认缓存主文件在该挂载点可以查到，
但不能证明 dyld 已映射缓存或 launchd 已进入用户态。
下一轮的 exec 返回值和分阶段探针见 [Run 28](launchd-exec-run28.md)。
