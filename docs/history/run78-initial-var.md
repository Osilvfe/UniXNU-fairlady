# Run 78：从同版原始内容初始化 RAM Data

## 依据与范围

Run 77 实机仍返回原容器错误 51。身份修正保留，但不能把它作为已解决的根因。
本轮执行 [Run 77 审计](run77-ios-identity.md)确定的下一步：
按同版 20H392 初始 `/private/var` 清单补齐内容与 POSIX 所有权/权限，
排除预置应用子树，不再先增加探针。
方案遵循已检查上游的原始 initial-var 初始化原则；不导入其禁用服务、用户态改写、
其他设备 UUID、硬件地址或 keystore 状态替身。

## 源码实现

- `scripts/build-fairlady-initial-var.py` 校验固定清单哈希、197 项类型与路径，
  逐一核对原盘提取的 36 文件长度和 SHA256，生成只读 C 输入。
- `drivers/BootProgress/InitialVarSeed.h` 执行真实文件系统初始化：
  160 目录、36 普通文件（589,907 字节）、一个原始 timezone/localtime 链接。
- `patches/run78/zzzl-fairlady-initial-var.patch` 在确认实际 Data device、
  可写 APFS 与 NativeRamBlock 来源后、旧骨架和 launchd exec 前调用。
- `XNU_FAIRLADY_INITIAL_VAR` 默认关闭。本轮 `kern_exec.o` 的准确编译命令显式启用，
  同时原 NativeRamBlock=1；并指定设备源码头和生成输入搜索路径。

每个目标的父目录必须是同一 RAM mount 的真实目录，不跟随父目录末级符号链接。
目录创建后验证类型、mount、mode、UID/GID；已有目录只接受准确匹配的元数据，
不静默覆盖或放宽权限。文件使用 O_EXCL/O_NOFOLLOW，拒绝覆盖既有文件，
写入后设置原始 mode/UID/GID、fsync，再按块逐字节读回并检查长度。
链接按原始目标创建，验证链接类型、元数据和 readlink 结果。
引用、句柄和单个 4 KiB 缓冲区在错误路径亦释放。

失败仍走原 Data 挂载失败 panic；只在同一错误文本中增加 `initial-var=完成项数/197`，
以免首次失败后还须另做镜像定位。没有新增正常绘屏、逐文件打印或实时探针。
在这项功能启用时，后续用户态运行意味着初始化调用已正常返回；
仍须实机观察，不能把主机模拟结果当作 Apple APFS 实测。

## 权限与实际 Data 含义

先建立原版 160 目录，再运行旧 34 项骨架。共有的 14 目录不会被旧骨架重新设权限，
因此恢复审计指出的七处 mode/gid 差异；旧骨架额外 20 运行目录保留。
完成后应有 180 个这些清单涉及的唯一目录，原 `dirs=34` 计数仍只统计旧骨架循环，
不是最终目录总数。

原文件有 APFS 压缩表示；输入采用原盘解压后的逻辑内容，物化为普通文件，
不将 `UF_COMPRESSED` 标志或 decmpfs 压缩资源叉复制到未压缩的新文件。
本轮不声称重建原卷所有 ACL、xattr、inode、时间戳或物理压缩布局。
声明范围是这些初始逻辑文件内容、POSIX mode/UID/GID 和唯一链接目标，
不是生产设备完整 Data、账号、密钥或 SEP 的等价实现。

32 MiB APFS 初始种子本身仍逐字节不变；文件内容以不可变源码数据链接进内核，
在每次启动的已验证 RAM Data 上创建，重启即丢失，不写手机分区。
仍为真实 512 MiB owned window，无密码/加密保护；没有新用户记录、密钥、
Skip Setup、服务禁用或签名/根验证绕过。

## 构建与检查

保留独立 `out/run78-build/fairlady/xnu-source/bsd/kern/kern_exec.c`，基于准确 Run 73 源码
应用本轮三处小改动；源码 patch 的反向检查通过。
生成输入、源码、对象和完整链接 filelist 均保留哈希。
重编 `kern_exec.o`、控制台和既有显示探针后完整链接，原 Run 74 SVC 对象及其余平台对象复用。
显示探针没有功能变化，不对 Mach-O 运行绝对地址补丁。

```sh
python scripts/build-fairlady-initial-var.py --output out/run78-build/fairlady/initial-var/FairladyInitialVarInput.h
python out/run78-analysis/build-source.py
python out/run78-analysis/build-image.py
python out/run78-analysis/verify-container.py
python out/run78-analysis/validate-seed.py
```

这些命令面向干净输出；已有源码内核、生成输入与预链接候选会拒绝覆盖。
复现还需保留 Run 77 的原文件/audit 和前轮准确链接输入。
通用完整构建不会自动启用此设备专用开关；不能漏掉生成输入和两项 include 路径后声称已包含本修正。

已通过：

- 实际 197 项初始化代码 ASan/UBSan：完整内容、权限、链接、已有目录匹配/拒绝、
  不覆盖文件、RAM parent/mount/type 门禁、分配与 15 项 VFS 失败控制、引用/缓冲区释放。
- 输入清单、内容哈希、错误链接目标负控；实际内核 hook 位于挂载认证后、旧骨架前。
- 旧 34 项骨架、七项 ADT、服务探针与实际 framebuffer/panic 布局回归。
- 最终源内核和预链接中直接按符号读出 589,907 字节，均逐字节匹配原文件拼接哈希
  `d9b1c572f40306dc3ec4e7e97001dde588c3d901e1bc3a1b87a25ede6cf00363`。
- 两份实际 ARM64 物理入口对齐检查；独立 Android/FAT 回读。

相对 Run 77 只改变 FAT 内 kernel；正确 Run 36 Shim/UEFI/DTB/signature、
修正后的 iPhone10,3/D22 ADT、启动参数、20H392 trust、初始 RAM 种子均不变。
没有连接或操作手机。报告在 `out/run78-analysis/`，以下只有最终候选的哈希有效。

## 产物与下次实测

```text
UniXNU-fairlady-run78-initial-var-boot.img
76,226,560 bytes
SHA256 bdf940432e6727fee1a22945d5a3be6b707f3010ec9f814bd09aa63e2cc69e6a
source kernel 8da102d3a27061f72a6c5181c80434fd1e7670c7b5e845146ad928b29374a60f
prelinked     d5fe134d3130ba32c2fb17d7faa996274597acf4a1cd1c8336a752b11f22196e
```

父目录临时启动，不 flash：

```sh
fastboot boot UniXNU-fairlady-run78-initial-var-boot.img
```

本轮是实际初始化修正，但**尚未证明解除错误 51 或进入 UI**。
若出现 `offline scratch Data mount failed`，拍完整错误与 initial-var 计数；
若继续启动，约 30 秒拍完整面板或新界面，不必长时间空等。
如果完整初始内容仍返回同一错误，应转查实际 XPC 建连/服务注册，不再猜 Data 目录。

## Run 78 实机补记（2026-10-28）

`2026-10-28-13-14-44-049.jpg` 与补图 `2026-10-28-13-17-02-091.jpg`
显示 RUN78、CM PID 64、BB 首次错误仍为 `51`，原始调用点为
`0x191b3ea08`；扣除本次 cache slide `0x3da0000` 为 `0x18dd9ea08`。
没有 Data 初始化失败 panic，已经进入原用户态；这说明启用的 197 项初始化返回成功，
但**补齐 initial-var 没有解除容器连接失效**，不能将其记录为 UI 修复。

补图 `C1` 的 PC `0x1c8a289dc`、LR `0x1c8a41998` 归一后分别为
`+[MCMFileManager defaultManager]+0x2c` 与
`-[MCMCommandOperationReclaimDiskSpace _removeItemOrMoveToTempAtURL:error:]+0x6c`；
尾四帧属于 dispatch workloop。这是容器后台回收磁盘空间任务的单次快照，
不是实际 XPC lookup 返回，也不证明死锁、SIMD 故障或前台服务就绪。
`s=49` 是 WAIT|UNINT|WAIT_REPORT；该线程 PC 不在 SVC，所显示的 x16 数值不能当作 syscall 编号。

普通 userListener 非空、永久错误监听为空仍只证明对象存在。
下一轮改为捕获原连接对象的服务名与 invalidation reason，见 [Run 79](run79-xpc-reason.md)。
