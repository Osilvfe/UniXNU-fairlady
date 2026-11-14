# Run 39 native-4K 候选审计

## 目标与边界

Run 36 已在实机完成 BootShim、UEFI、内嵌 FAT、XNU、SystemOS 挂载及 dyld 缓存读取，最终在
`F_ADDFILESIGS_RETURN` 返回 `0x55/EBADEXEC`。离线复现确认旧 4K 内核拒绝原始 16K
CodeDirectory。Run 39 只修复这一处，不重新采用未通过预链接门槛的 Run 37/38 源码内核。

`scripts/fairlady-native4k-cache.c` 将上游 `native-4k-signature-hash-cache.patch` 的安全模型移植为
Run 36 专用、源码生成的 side table 注入：

- 只接受 SHA256 为 `d9fcce62...` 的精确 Run 36 内核。
- CodeDirectory 门禁额外接受 16K，仍拒绝 8K。
- `ubc_cs_blob_add` 发布 blob 前读取 vnode，先完整验证原始 16K 摘要，再从相同数据派生 4K 摘要。
- 摘要存储在发布前改为只读；fault path 不执行 vnode I/O，缓存缺失时 fail closed。
- 64 个固定表项不回收，避免 cleanup 与 fault 并发导致 UAF；这是实机回归方案，不替代最终源码修复。

注入位于 Run 36 已有 `__PLK_TEXT_EXEC` 零洞 `0xfffffff0049be800`，大小 2953 字节；side table
位于 `__DATA` zerofill 尾部 `0xfffffff007bb9800`。原 `ubc_cs_blob_add` 和 `cs_validate_hash`
前 16 字节由绝对跳板替换，并通过 trampoline 原样执行被覆盖的函数序言。

## 单变量封装

`scripts/build-run39-native4k.py` 只接受 SHA256 为
`8fc78049...` 的 `UniXNU-fairlady-run36-boot.img`。它验证并固定：

| 组件 | SHA256 |
| --- | --- |
| BootShim | `d5f4fee511a81b3c69c232734119ad3484651dcdda94b224f337dbb3bd7505e8` |
| UEFI FD | `a3d0dc3512330a134948cc1d69ad0fa30bc1acbdd804c0994901f03b31e1047b` |
| Run 36 FAT | `7835ca68637f3a47c77a522f3b58f3d948163588d6b36e2003ac0e1d31cd5cdb` |
| DTB | `253694054ecc829efbf918552f3264f5da06fa991e41572ff0f5b8464400870b` |

Run 36 的 `kernel.macho` 恰好占用 FAT32 连续簇 6–26437。新内核大小不变，因此构建器直接替换
该数据区，并断言 FAT 其它字节逐字节不变。最终布局保持：

```text
Android boot v4 kernel = gzip(BootShim + 3 MiB UEFI FD + 180 MiB FAT) + DTB
Android boot v4 ramdisk = empty
boot signature field    = Run 36 的 4096 字节零页
```

构建命令：

```bash
python scripts/patch-run36-native4k.py \
  ../out/run36-baseline-audit/fat/EFI/UniXNU/Payloads/kernel.macho \
  out/run39-native4k/kernel.macho \
  --report out/run39-native4k/kernel-patch.json
python scripts/build-run39-native4k.py \
  ../UniXNU-fairlady-run36-boot.img \
  out/run39-native4k/kernel.macho \
  ../UniXNU-fairlady-run39-boot.img \
  --kernel-report out/run39-native4k/kernel-patch.json \
  --output-fat out/run39-native4k/payload.fat \
  --report ../UniXNU-fairlady-run39-boot.json
```

## 验证与产物

- 9 项 Run 39 ARM64 指令仿真通过，覆盖十参数 ABI、原函数 trampoline、完整 16K 预验证、
  4K 派生、只读发布、失败释放、缓存缺失 fail closed 和末尾部分页 NX。
- 5 项上游隔离测试与 12 项源码内核特征测试通过；另有 3 项 ADT 测试通过。
- `unpack_bootimg` 再解包确认 Android boot v4、空 ramdisk 和 4096 字节 boot signature。
- `fsck.fat -vn` 通过；从最终 FAT 用 `mcopy` 再提取的内核与输入逐字节一致。
- BootShim、UEFI FD、DTB 和 FAT 非内核区域均保持 Run 36 基线。

产物：

```text
UniXNU-fairlady-run39-boot.img
11513856 bytes
SHA256 237c9ab3d2d2fed27e90a29d033ba97cad1bb1c0c79507e9f40ecc83259572f0

kernel.macho
54132736 bytes
SHA256 c51893bcb4757bd7a80d6fbc0f91098624c5942e7089477d0a7575f5273a8ba3
```

实机临时启动：

```bash
fastboot boot UniXNU-fairlady-run39-boot.img
```

Run 39 保持 Run 36 的全屏日志和无 Apple 标志显示。大体积缓存必须先完整读取并验证，出现
`[R39] native4k ready blocks=... pages=...` 才代表 side table 已发布；失败会打印
`[R39] native4k prepare failed errno=...`。当前报告必须保持 `runtime_qualified=false`、
`hardware_tested=false`，直到实机结果确认。未访问或修改手机 Android 分区，尤其未访问
`/dev/block/sda15`；Run 36/37/38 镜像均未覆盖。
