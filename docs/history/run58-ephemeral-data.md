# Run 58：无 SEP 的临时 RAM Data 启动环境

## 为什么改变路径

Run 57 实机照片 `2026-10-26-21-26-17-680.jpg` 已拍到
`FATAL KEYBAG ERROR: failed to load system bag`、`REBOOTING INTO RECOVERY MODE.`，
以及 `REBOOT REQUEST keybagd[11] opt=0x0`。原 vnode panic 是随后的卸载清理错误，尚未修复。

用户已明确同意先推进无 SEP、只写 RAM 的环境。本轮不是补造 systembag 或实现苹果硬件密钥。
使用原始 OS 已有的 `-apfs_shared_datavolume` 路径，加上实际可写、未加密、重启即丢失的 Data。
不启用 `sheng-aks=1`，不链接假定解锁状态的 keystore 服务，不修改用户态程序或签名。

“共享 Data”是苹果参数的名称，不表示和 Android 共享文件。现有专用分区保存的是只读的
OS/SystemOS 镜像窗口，不等于已具备可写的 `/private/var`。以后可以接入该分区的持久化后端，
但必须先验证实际 GPT、容量、独立窗口与根盘保护边界；本轮不启用它，也不写手机分区。

## 上游依据与适用边界

- 主仓库重新 fetch，`origin/main` 仍为 `ae687009348296e97e49ce6e925795044f363ce6`。
- 检查最新 `UniXNU-sheng`，HEAD `08cde20edc3254ed6f7df8d0f5384fb887786e8f`。
  它启用 `XNU_NATIVE_RAM_BLOCK`、`XNU_OWNER_DATA_MOUNT`，并使用真正的共享 Data 参数。
  没有照搬其 UUID、持久化、看门狗禁用、精简服务、图形或 AKS 参数。
- 复用 `RamBlock` `25c57e0e9b68bf452dd1986914525edc9d2320bc`，
  `SoftwareAES` `4a45326da5c2cd6fe6813d79ee43db20805628af`，两者源码未改。
  后者是上游 RAM storage 构建闭包的依赖，只支持显式提供的普通 AES key，不能提供硬件密钥或 SEP。
- 复用 `offline-owner-systemos-mount.patch` 的 Data 选择/挂载实现：按 UUID 选唯一 IOMedia，
  必须沿 provider 链追溯到真实 `NativeRamBlock`；不是把同 UUID 的 UFS 介质当成 RAM。
  挂载后检查实际 device、APFS 类型、非只读状态；缺失/错误仍使启动失败。
- 上游 QEMU/HVF 的 Data/user persona 结果仅作方案参考，不当成 fairlady 实机结果。
  本轮仍没有 SEP、密码保护、生产级安全存储或 UI 成功的证明。

## 新的 Data 输入与目录初始化

Linux 用户目录工具包来自 Arch extra `apfsprogs 0.2.1-2`。
包 SHA256 与本机仓库数据库一致：
`b34a05c92dfd87da9fdf8224512319e44bfdc02eaed2acfd6963cd3d2b33b0f6`。
未安装到 `/usr/bin`，没有要求 sudo；未另行声称完成包的 PGP 验证。

`scripts/prepare-fairlady-ram-data.py` 拒绝覆盖已有种子，生成新的 32 MiB raw APFS：

```text
out/run58-data/ram-data.img
SHA256 f88c589516222aa19e44d6a7fae3b3b761d5640fd1b405886b721a68dd82842f
volume UUID 8CA847AE-AF2D-4A76-B018-88F186C08488
container UUID 70F7720B-6C82-4FC0-8E0D-BF6C481AA38B
```

该输入不是旧的 102 MiB RestoreRamDisk。`7z` 独立识别容器和卷 UUID，
初始普通文件/符号链接数均为 0；`apfsck` 只读检查通过。
`apfsprogs` 是实验工具，**离线检查不证明原始 Apple APFS 已在手机上接受该格式**。

源码补丁 `patches/run58/zzzg-owner-data-skeleton.patch` 在确认可写 RAM Data 挂载之后、
原始 launchd exec 之前，创建上游离线方案所需的 31 个空目录。
原生 `mkdir`、`vnode_lookup`、`vnode_setattr` 执行真实文件系统操作；
拒绝符号链接、非目录或跨到其他 mount 的对象，错误不吞掉。
只有新建目录设置权限/所有者：root/keybags 为 0700，临时公共目录为 01777，
mobile 目录归 501:501；不写密码、密钥、用户记录或 Setup 完成标志。
通过已启用的 `XNU_OWNER_DATA_SKELETON` 单独门控，默认关闭。

## 修正发现的设备耦合

上游 `zzz-boot-progress.patch` 在启用 Data + 日志时无条件引用
`sheng_boot_watchdog_policy`，原先因没有 Data 而未暴露；本轮实际链接因此失败。
没有用空 stub 假装成功，也没有为了链接而导入 sheng 的禁用服务策略。

`patches/run58/zzzz0-sheng-boot-policy-scope.patch` 给该板级策略增加独立
`XNU_SHENG_BOOT_POLICY` 门控。已有上游配置的缺省行为保留，fairlady 明确关闭。
实际 `kern_exec.o` 不再引用该函数，最终内核也没有链接该符号。
这不关闭原始 watchdogd 或内核看门狗检查。

controller 的全部本轮接线增量保存在
`patches/run58/controller-owner-data-skeleton.patch`。目录模式和板级策略开关变化都会使
`kern_exec.o` 失效。反向移除本轮两份 XNU patch 后，`kern_exec.c` 与 Run 57 逐字节相同。

## 构建、内存与写入范围

独立 `out/run58-build` 从干净 feed 编译，不复用旧 object。
使用既有用户目录工具链、原双卷 owner manifests/开发 key、原 20H392 trust bundle。
最终源码构建退出码 0，15 个原始预链接组件不变。

`scripts/build-fairlady-ram-data.py` 调用上游 `build-arm-driver.py RamBlock`，
检查实际编译对象的 190 个 storage 方法槽、24 个覆盖和 11 个原始导入。
复用已校验的 NativeUfs original-storage 绑定，避免重复链接同一别名对象；
不把公开的 `IOBlockStorageDevice` 参考对象链接进内核。
SoftwareAES 按上游构建和原始绑定规则生成，内部 NIST KAT 仍保留；本轮尚未观察其硬件运行结果。

FAT 仍为 180 MiB，外层仍为 Run 36 Shim + 正确 fairlady RELEASE UEFI FD + FAT 的 gzip，
后接原厂 DTB，Android v4 ramdisk 字段保持 0，boot signature 不变。
Data 是 FAT 内 `Payloads/scratch-data.img`，通过 XNU entry 的 `initrd` 交给既有 DarwinBoot，
不是再次拆到 Android ramdisk 字段，也不改 UEFI。

ADT 仍请求真实 512 MiB owned window，仅额外增加 `RAMDisk` 的 16 字节占位符与
`ephemeral-storage=1`；其余节点/属性、随机种子、root-matching 和信任输入与 Run 57 一致。
固定 DarwinBoot 的真实 ARM64 ADT parser 完整接受新树和 RAMDisk 占位符；
该测试不调用 UEFI allocator，实际新增内存分配/挂载仍需手机确认。

新增参数只有：

```text
-apfs_shared_datavolume
sheng-data-persist=0
```

NativeUfs 原有持久化代码仍存在，但其 storeMode 缺省为 0，本镜像又显式指定 0；
不加入 `sheng-log`、`sheng-data-reset`、`sheng-aks`。RamBlock 在 mode=0 时不打开持久化窗口。
打包器检查临时 seed 身份，并拒绝该 RAM-only 配方中的非零持久化或上述设备日志/重置/AKS 参数。
不将静态配置核对写成实机“已观察 UFS 写入数为零”。

## 验证结果与限制

- 31 目录真实源码的 C/ASan/UBSan 测试通过，覆盖权限、所有者、已存在目录、
  copy/mkdir/lookup/type/mount/setattr 失败及 vnode put 配对。
- 原始 Data mount 函数的 9 场景测试通过。上游旧主机 fixture 缺少 `user_addr_t`
  及当前禁用 GPU/staged-app helper 声明，原脚本直接执行会失败；本轮在独立兼容头中
  明示补齐类型与这两个关闭态 no-op 后重跑，没有修改或替换被测挂载函数。
- framebuffer 实际 renderer 包含完整 vnode/重启/keybag/RAM Data 状态，无裁切；
  原 panic 入口、keybag 输出、vnode 引用检查、cache observer 回归通过。
- registered-port MIG、只读联合根、owner manifest 的正/负控通过；
  5 项 ADT、14 项配置、12 项 kernel feature、7 项原始 trust/打包回归通过。
- RamBlock 的 overlay/direct 模型测试通过，仅为主机内存模型，不证明物理写入。
  上游旧 `Test/sparse.cpp` 在“超过 2 GiB 必须拒绝”的断言失败：当前解析器上限已为 1 TiB。
  未改这个无关旧用例；本镜像使用 32 MiB **dense** RAMDisk，不使用 packed/sparse 格式。
- 独立解析实际成品 Android/gzip、提取所有 FAT 文件。相对 Run 57 只改 kernel、ADT、配置，
  只新增 Data 文件；原始 trust bundle 不变。Data 提取回读 hash 和 `apfsck` 通过，FAT32 检查通过。
- 原生非空可执行段在预链接后逐字节保持；五项预链接资格仍为 false。
  `hardware_tested=false`、`apple_apfs_mount_observed=false`、`vnode_shutdown_bug_fixed=false`。

报告位于 `out/run58-analysis/` 的 `container-validation.json`、`source-inputs.json`、
`firmware-parser.json`、`owner-boot-manifest.json`、`{source,prelink}-features.json`，
以及 `out/run58-image/boot.json`、`out/run58-data/ram-data.json` 和实际编译记录。

## 当前产物与反馈

```text
source kernel SHA256
92aac9996292d458f103b7f8ea7d68d94079f7b2ef173b8353189185c949fae1

prelinked kernel SHA256
04d7f9454430ecd454338988294719334b955872f5b1ff1aee8a997a995e1051

UniXNU-fairlady-run58-ephemeral-data-boot.img
75,046,912 bytes
SHA256 cd9b0d0ea3bb45fb470fd4a4e74b5c1aa2f2d81ed4cc82bbfe004132b1592c76
```

从父目录只由用户手动临时启动，不 flash：

```sh
fastboot boot UniXNU-fairlady-run58-ephemeral-data-boot.img
```

若出现 panic，请拍全 `MESSAGE` 与 `RAM DATA`、`KEYBAGD WRITES`（若存在）。
成功挂载并完成空目录初始化的预期为 Data `stage=4 status=0 RO=0`、
`ready=1 bytes=0x2000000 dirs=0x1f`；写次数应来自真实请求，不预设固定值。
若出现新的 Data 挂载拒绝，应按实际 stage/errno 调查，不放宽校验或返回假成功。
若越过当前 keybag 失败，继续记录真实下一个停止点，不宣称已有桌面或完整安全启动。

## 发布后实机记录：2026-10-26

照片 `2026-10-26-22-25-44-388.jpg` 显示：

```text
tzinit[17] exited -- no exit reason available -- (signal 0, exit status 2)
****** DEVICE HAS EPHEMERAL DATA VOLUME, SKIP INIT ****
RAM DATA: stage=4 status=0 RO=0
ready=1 bytes=0x2000000 writes=0x10 failures=0 dirs=0x1f
```

原始 Apple APFS 已在本机接受新建的 Data，确认可写挂载、31 个目录初始化及真实 RAM
写请求成功；原始 keybagd 也确实选择了 ephemeral 跳过初始化路径。它不等于生成硬件密钥。
新停止点是 tzinit/status=2，不是这次又发生了 reboot/vnode 清理 panic。
旧 vnode 引用问题依然没有被修复，只是本次未走到该清理路径。

照片还显示 handoff/kernel 都为 `0x20000000`、signing ready=`0x2b`、UFS failures=0。
free=`0x83`，但 available=`0xec78` 高于 critical=`0x1999`；不能仅凭 free 小就关闭 jetsam。
发布时报告中的 `hardware_tested=false` 等字段保留为当时快照，以上是后续实机证据。

[Run 59](run59-timezone-parent.md) 修正本轮空 Data 目录骨架遗漏的原始
`/private/var/db/timezone`，不修改 tzinit、不预造其符号链接、不关闭服务。
