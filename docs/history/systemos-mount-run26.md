# SystemOS 挂载：Run 26

## Run 25 实机结果

照片 `2026-10-25-12-42-37-954.jpg` 仍显示 SystemOS 挂载失败，存在
`/dev/disk3s1` 的 `EPERM (0x01)` 和 `/dev/disk1s1` 的 `EBUSY (0x10)`。
这也纠正了旧总账中“切片节点均不存在”的推断。
失败后出现的 `DYLD_SHARED_CACHE_DIR injected into PID 1` 不能证明挂载成功：
旧钩子的 `cand_fail` 分支同样会无条件注入指向 `/mnt1` 的环境变量。

## 挂载模式的二进制证据

当前预链接内核包含 `com.apple.filesystems.apfs` 版本 `2236.140.6`。
以下地址来自这份内核，不能套用于其他构建：

- XNU `_mount_common` 在 `0xfffffff00748e01c` 跳过用户参数开头的 8 字节
  `fspec` 指针，再将剩余参数交给 APFS。
- APFS 在 `0xfffffff0056c6370` 读取内部参数偏移 `+8` 的 16 位模式，
  即原用户参数的 `+0x10`。
- `0xfffffff0056c81f0` 的跳转表将模式 `0` 分派到
  `0xfffffff0056c67dc`，模式 `1` 分派到 `0xfffffff0056c66f0`。
- 模式 `0` 在 `0xfffffff0056c67f0` 调用 `current_task()`，随后与
  `kernel_task` 比较。不同则打印 `not allowed to mount as root`，并在
  `0xfffffff0056c6824` 设置返回值为 `EPERM (1)`。

因此旧记录中“模式 1 是快照挂载，模式 0 是普通实时卷”的解释错误。
SystemOS 应使用模式 `1` 的普通数据卷挂载路径，与上游已经验证的
`scripts/qemu-entry/native-apfs-mount.inc` 和
`patches/xnu/offline-owner-systemos-mount.patch` 一致。
这些证据确认了错误参数和相应拒绝路径；是否还有其他挂载障碍仍需实机验证。

## 本次修正

- 使用 16 位模式 `1`；APFS 参数内的只读标志保持为 `1`，联合挂载的
  `MNT_UNION` 仅放入外层系统调用标志。
- 挂载点长度保存在栈上，避免原来的 `w5` 被 `copyout()` 覆盖。
- 检查全部参数及环境变量 `copyout()` 的返回值。字符串长度由汇编标签计算，
  包含且仅包含结尾空字符。
- 初始化 `envp` 和 `mac_p`；只有挂载成功且三次环境复制均成功才发布 `envp`。
- 优先尝试 APFS 切片；错误日志在同一行显示设备、挂载点和 errno。
- 添加启动标记 `SystemOS Run 26: APFS data mount mode=1`。

## 验证与复现

`scripts/test-fairlady-mount-hook.py` 使用 Unicorn 执行实际生成的 ARM64 钩子，
模拟外部调用时覆盖 `x1..x18`，检查数据模式、只读标志、栈与被调用者保存寄存器、
三种挂载目标，以及挂载失败和七个 `copyout()` 失败点。测试不模拟 APFS 或硬件。
依赖本机的 Clang、LLVM 工具及 Python `unicorn` 包。

```bash
python3 scripts/patch-fairlady-kernel.py
python3 scripts/test-fairlady-mount-hook.py -v
./unixnu build payload \
  --kernel out/fairlady/kernel/kernel.prelinked.macho \
  --trust-cache ../files/fairlady/seeds/fairlady-iphonex-trust.bundle \
  --uefi ../Mu-Silicium
./unixnu bootimg \
  --uefi ../Mu-Silicium \
  --fd ../Mu-Silicium/Build/fairladyPkg/RELEASE_CLANGPDB/FV/SILICIUM_UEFI.fd \
  --dtb ../files/fairlady/fairlady.dtb \
  --ramdisk out/fairlady/payload/payload.img \
  -o ../UniXNU-fairlady-run26-boot.img
```

本次构建的内核 SHA-256：
`261b58ff0de39231cc0dd82520a1677637aec4e536258e4c695f2c2014aaf3c2`。

引导镜像为 11,505,664 字节，SHA-256：
`b6c3d87d30767d6dedf9f5e3bb6454cf14e47e58dbdf925530156671390119b7`。
FAT 文件时间等构建元数据可能使重新打包的镜像哈希不同。

```bash
fastboot boot ../UniXNU-fairlady-run26-boot.img
```

观察 `SystemOS mounted to /mnt1` 或其他明确的挂载成功信息。
若仍失败，新格式示例为 `/dev/disk3s1 /mnt1 err=0x01`；记录设备、目标和错误码。
本轮仅构建本地镜像，尚未实机确认挂载成功。
Android 的 `/dev/block/sda15`（userdata）保持受保护，Darwin 数据限于 `sda16`。
