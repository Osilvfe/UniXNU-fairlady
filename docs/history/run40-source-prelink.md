# Run 40 源码预链接候选

## 目标与结果

Run 40 用 Linux 源码构建的 XNU，经上游 `XnuPrelink` 与原始 iPadOS 17.7.11
`kernelcache.decompressed` 合并，得到包含 15 个 Apple kext 的候选内核。没有使用
`patch-fairlady-kernel.py` 或固定绝对地址的旧二进制补丁。

当前 candidate 已成功生成并封装，但上游预链接器仍明确报告：

```text
instruction_relocation_complete=false
abi_qualified=false
register_dataflow_qualified=false
loadable=false
runtime_qualified=false
```

因此 Run 40 只能作为受控 bring-up 候选，不能宣称内核可加载、SystemOS 挂载、
4K 签名校验或 PID 1 已通过。修复预链接资格仍是后续独立工作。

## 输入与产物

源码内核：

```text
out/linux-build/fairlady/kernel/kernel.macho
83710240 bytes
SHA256 123261b74534f100ea9cc3123f4fb28e8139cc6a9c1c941805a6ac1806fb56d2
```

原始 kernelcache：

```text
out/ipsw/21H461/kernelcache.decompressed
SHA256 f18b4df865405f2a287b84977d7aca745e056d656d9fc9df1662970ce2969de7
```

预链接候选：

```text
out/run40-prelink/kernel.prelinked.macho
116297728 bytes
SHA256 7a56f950cc1b0485db59332bbc65ad34a5679afab5f0cec5b0493d0b2e4f9725
```

候选包含 15 个组件、7 个 `com.apple.kpi.*` 接口和 30,259 个绑定
（10,403 个组件绑定、19,856 个内核绑定），组件与绑定数量与既有 Run 37 计划一致。

启动镜像：

```text
UniXNU-fairlady-run40-source-prelink-boot.img
80584704 bytes
SHA256 597cb897e2ef2535ae1a7f1dce99f6e9c0ba65a1b4b0a7e9e05b4c55eb8d50d9
```

镜像保留 Run 36 已实机使用的固定外层和 sidecar：

| 组件 | SHA256 |
| --- | --- |
| BootShim | `d5f4fee511a81b3c69c232734119ad3484651dcdda94b224f337dbb3bd7505e8` |
| UEFI FD | `a3d0dc3512330a134948cc1d69ad0fa30bc1acbdd804c0994901f03b31e1047b` |
| DTB | `253694054ecc829efbf918552f3264f5da06fa991e41572ff0f5b8464400870b` |
| FAT 其它文件 | 与 Run 36 逐文件哈希一致 |

Android boot v4 的 `ramdisk` 仍为空，`kernel` 字段为
`gzip(BootShim + UEFI FD + FAT) + DTB`，尾部保留 Run 36 的 4096 字节启动签名页。
FAT 仍为 180 MiB，仅 `EFI/UniXNU/Payloads/kernel.macho` 被替换；FAT SHA256
`26a27148e10c184c2cda128fe5671aa4d355deb88c90805d61d5bd6576a23a2c`，新内核
大小 116,297,728 字节，FAT 剩余 71,610,368 字节。使用 `mcopy -m` 保留输入时间戳，
连续两次构建的镜像哈希一致。

## 构建命令

源码内核：

```sh
cd UniXNU-fairlady
UNIXNU_TOOLCHAIN="$PWD/out/linux-toolchain" \
HTTPS_PROXY=http://127.0.0.1:7897 HTTP_PROXY=http://127.0.0.1:7897 \
./out/linux-controller/unixnu build kernel -j 2 -D "$PWD" --out "$PWD/out/linux-build"
```

预链接候选通过 `run37-controller/kits/XnuPrelink` 的 `emit` 生成，roots 与
`scripts/prelink-fairlady-regression.py` 一致，slide 为 `-0x1000000`，
AMFI 早期初始化器为 `0xfffffff005ab4ae0`。直接调用 `emit` 是为了保留真实报告；
没有把报告里的 `false` 改成 `true`。

镜像构建器显式要求承认未获资格：

```sh
python3 scripts/build-run40-source-prelink.py \
  --kernel out/run40-prelink/kernel.prelinked.macho \
  --prelink-report out/run40-prelink/kernel.prelinked.json \
  --output ../UniXNU-fairlady-run40-source-prelink-boot.img \
  --output-fat out/run40-prelink/payload.fat \
  --report out/run40-prelink/boot.json \
  --allow-unqualified-prelink
```

## 主机验证

- 源码内核与预链接内核的 4K 特征检查通过，`_cs_native4k_hash_cache_version=1`，
  `_cs_native4k_prepare` 和统计符号均已链接。
- 预链接候选仍含 `_native_verified_root_probe`、
  `_native_verified_block_root_authorized` 和 owner cache 导出。
- `fsck.fat -vn` 通过，FAT 仍有 8 个文件。
- 从 FAT 重新提取的内核与输入逐字节一致，SHA256 均为 `7a56f950...`。
- Android boot v4 解包重压缩、DTB、4096 字节签名页和固定 Shim/FD 哈希均通过。
- DarwinBoot 等价检查通过：文件低于 128 MiB 读取上限，18 个段、132,706,304 字节
  VA 跨度低于 256 MiB 窗口，入口位于文件背书的可执行段。
- 最终内核只包含真实的 SystemOS UUID `96096B28...`，没有旧
  `8846FE78...` / `04769D26...` 字符串。
- NativeUfs 主机测试、QEMU UFS DMA/窗口测试和 ARM64 TCG 测试均通过。

## 实机检查

```sh
fastboot boot UniXNU-fairlady-run40-source-prelink-boot.img
```

保持全屏日志、无 Apple 标志。若内核进入 XNU，应重点记录第一条 panic 或最后几条日志，
尤其是预链接段映射、`bsd_init`、NativeUfs/owner 验证和 4K 签名相关输出。由于
`loadable=false`，首次启动失败时应优先判定预链接候选，而不是 SystemOS 或用户空间。

未访问或修改任何 Android 分区；Run 36 基线和既有 Run 39 镜像保持不变。
