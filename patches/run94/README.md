# Run94：长时 seeding 观测与 RAM Data 空间

当前尚未实机验证，不宣称修好 LS 或首帧。详见 [本轮记录](../../docs/history/run94-longrun-seeding.md)。

```sh
python patches/run94/build.py
python patches/run94/test.py
python drivers/BootProgress/Test/early-alignment.py out/current/run94/build/fairlady/kernel/kernel.macho --report out/current/run94/analysis/early-source-alignment.json
python drivers/BootProgress/Test/early-alignment.py out/current/run94/prelink/kernel.prelinked.macho --report out/current/run94/analysis/early-prelink-alignment.json
python patches/run94/verify.py
```

只重编 console/probe，增加独立 BSD VFS 查询对象，完整链接/预链接同样28个原始组件。
`console.patch` 作用于冻结的 Run93 控制台；长时采样与 I/O/VFS 源码在 `drivers/BootProgress/`
及 `drivers/Display/`，实际编译副本和所有本轮头文件摘要保存在 `out/current/run94/`。
首次构建后拒绝覆盖已发布内核/boot；复用 Run93 的修正 RPC 对象和 Run92 的同版基础。

默认关闭 `XNU_FAIRLADY_LSD_LONGRUN`，仅本轮显式设为1。live64之后每四个发布pass最多采一次，
ACT保留四页；显示FS/ACT年龄。I/O只观察真实返回值，最多保留两个首错栈，不把fd解释成路径。
VFS查询每30秒运行在独立线程，只读匹配UUID的 `/private/var`，不与绘屏/进程快照线程同阻塞。
仍是14行HUD；将长期空白的IN主/worker三行改为VAR空间、I/O状态、IN身份一行。

原Run36固件链、21H461根盘、trust/ADT/参数/32MiB RAM seed逐字节不变。无需重刷unixnu；
无物理Data写入，不修改Apple用户态、不跳过seeding、不伪造成功、不扩大512MiB owned RAM。
