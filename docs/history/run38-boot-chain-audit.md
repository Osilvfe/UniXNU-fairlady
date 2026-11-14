# Run 38 启动链审计

## 现场结论

USB 启动从未成功，不能把照片中的输出归因于旧 USB payload，也不能用工作区里存在旧 USB
目录证明固件实际选择了它。此前“旧 USB 卷抢占配置”的结论无效。

已实机运行到共享缓存签名注册的 `UniXNU-fairlady-run36-boot.img` 才是当前已知正常的封装基线。
该镜像已经成功交接内嵌 FAT、启动其中的 XNU、挂载 SystemOS，并打开和读取共享缓存；最终失败是
旧 4K 内核拒绝缓存的原始 16K 代码签名，`F_ADDFILESIGS_RETURN` 返回 `0x55/EBADEXEC`，不是
payload 路径或 boot 镜像拼接错误。

两张现场照片中没有看到以下 Run 38 行：

- `[XNU] bsd_init: done` 后没有无条件打印的 `[R38] bsd_init done`。
- `[XNU] bsd_init: bsd_do_post - done` 与 `[XNU] load_init_program enter` 之间没有无条件打印的
  `[R38] pid1 load_init_program`。

但全屏日志从上到下覆盖，单张照片只保存覆盖后的屏幕窗口；在没有连续录像或完整串口日志时，
缺少两行不能单独证明实际运行了旧内核。

Run 38 镜像本体已重新解包，确认其内嵌 FAT 包含 `fairlady-regression=38`、
`[R38] bsd_init done` 和 `[R38] pid1 load_init_program`。这只能证明主机产物正确，不能仅凭照片
确定 ABL 解压后的 payload 物理地址、UEFI 实际选择的卷或最终执行的内核哈希。

工作区里的 `out/fairlady-usb-payload*` 仅是主机侧提取物，不是成功启动证据，也不再用于解释
Run 38 现场结果。

## 镜像拼接核对

`UniXNU-fairlady-run38-boot.img` 是 Android boot header v4，实际字段和解压布局为：

```text
boot kernel field = gzip(BootShim + UEFI FD + FAT payload) + DTB
boot ramdisk field = empty

BootShim  offset 0x00000000  size 0x000000a0
UEFI FD   offset 0x000000a0  size 0x00300000
FAT       offset 0x003000a0  size 0x0b400000
```

各段从镜像本体 carve 后与打包输入逐字节一致；Run 38 的 FD SHA256 为 `a3d0dc...`，Shim SHA256
为 `d5f4fe...`，FAT SHA256 为 `de7c99...`。因此文件内的拼接边界没有错。尚未被主机验证的是
ABL 将整个解压结果放在何处，以及进入 UEFI 后该原始缓冲区能保持多久。

Run 36 基线也已重新从最终镜像直接解包，而不是依赖构建目录：Android v4 `ramdisk` 为零，kernel
字段由 9,782,524 字节的 gzip 流和 1,718,145 字节 DTB 尾部组成；gzip 解压结果恰为
191,889,568 字节，即 160 字节 BootShim、3 MiB UEFI FD 和 180 MiB FAT，无多余或缺失字节。
四段 SHA256 分别为 `d5f4fe...`、`a3d0dc...`、`7835ca...` 和 `253694...`，FD、FAT、DTB
均与工作区对应打包输入逐字节相同。Run 36 的实机执行进度进一步证明这套内嵌尾部拼接可用。

## 启动链问题

1. 当前 fairlady 私有方案不是上游标准 ramdisk 交接：BootShim 把追加 FAT 的原址和大小写到
   `0xC6C00000` mailbox，`BootPayloadDxe` 再发布 Block I/O。上游标准方案则使用 Android ramdisk、
   FDT `linux,initrd-start/end`、SEC entry-argument HOB 和 `UniXNURamDiskDxe`。
2. USB 从未成功，而 Run 36 已通过同类内嵌布局进入 XNU 并运行到共享缓存签名注册，所以内嵌尾部
   路径是当前有实机证据的正确基线。ABL 解压地址仍未知，但不能再把 `0x55/EBADEXEC` 归因于
   payload 路径或镜像拼接。
3. `0xC7800000..0xD7800000` 在板级内存图中名为 `Kernel`，不是通用 payload 保留区。将 FAT 起点搬到
   XNU 加载区会让 payload 与后续内核加载竞争同一段内存。
4. 900E 实验同时更换了 UEFI、BootShim、payload 地址、BootPayloadDxe 校验和配置卷优先级，违反
   单变量回归原则，无法把故障归因到任一改动。
5. 旧的 native-root 打包检查被本地提交直接跳过，并依赖 AMFI 的二进制 PMGR 兼容点。最新上游要求
   源码 PMGR provider；fairlady 还没有等价实现，这一项仍未完成。
6. Run 37/38 的 `kernel.prelinked.json` 明确为 `instruction_relocation_complete=false`、
   `abi_qualified=false`、`register_dataflow_qualified=false`、`loadable=false`。此前只记录
   `runtime_qualified=false` 并继续打包是错误做法；源码版更早停住不能归因于 boot 镜像拼接。

## 后续策略

- 固定使用已实机工作的 UEFI 和 BootShim，构建器按 SHA256 白名单拒绝其它二进制。
- 不在 BootShim 进入 UEFI 前复制 180 MiB payload，不再使用 `0xC7800000` 作为 FAT 起点。
- 后续回归保留 Run 36 的 Android v4 外层、gzip 内嵌布局、可信 UEFI 和 BootShim；只有预链接报告的
  指令重定位、ABI、寄存器数据流和 `loadable` 全部为 `true` 时，才允许替换 XNU/FAT 并实机验证。
- 撤销把 FAT 搬入 Android `ramdisk` 字段的探针方向；它没有实机成功基线，也不能回答已经由
  Run 36 证明的拼接问题。
- 配置卷优先级若要源码化，必须先恢复可信 UEFI 的精确源码基线，再作为独立实验验证。

## 已否决的实验产物

以下镜像实机进入 Qualcomm 900E，禁止再次启动。它同时更换了 UEFI FD，并在进入 UEFI 前将
180 MiB payload 搬到 `0xC7800000`，没有形成可归因的单变量实验。后续镜像必须固定使用
SHA256 为 `a3d0dc3512330a134948cc1d69ad0fa30bc1acbdd804c0994901f03b31e1047b` 的已验证 UEFI，
并使用 SHA256 为 `d5f4fee511a81b3c69c232734119ad3484651dcdda94b224f337dbb3bd7505e8`
的 Run 37/38 BootShim；构建器已对两者执行白名单校验。

```text
UniXNU-fairlady-run38-chainfix-boot.img
10932224 bytes
SHA256 8912791388b9bf74baced7027ef69185cdf0155a056a52cd9e901d6ffc2888d5

payload SHA256 de7c99ae724ac099d07cd2667f60dee211e2e7e5b2d221f2e3261955346ebcac
kernel  SHA256 c1656b153d63986f49b5cc78dc7c4240e8e8beeaec372cb312ef54108910cf80
UEFI    SHA256 58d436bf1c47e737a77c6f45b049828388d5c51a48db6ae57fe9d2d0edf637df
```

主机测试通过不代表该内存布局可用于实机。继续调查时不要同时改动 BootShim、UEFI FD、payload
地址和内核内容。
