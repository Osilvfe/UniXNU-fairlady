# Run95：4 GiB owned RAM＋1 GiB 稀疏 RAM Data

保留 Run94 的全部诊断，先扩大实际内存申请与 Data 文件系统容量，不新增服务绕过。
十一图已实测扩容/可写Data，LS到服务RunLoop，但353秒仍无首帧；详见 [本轮记录](../../docs/history/run95-expanded-memory.md)。

```sh
python patches/run95/build.py
python patches/run95/test.py
python drivers/BootProgress/Test/early-alignment.py out/current/run95/build/fairlady/kernel/kernel.macho --report out/current/run95/analysis/early-source-alignment.json
python drivers/BootProgress/Test/early-alignment.py out/current/run95/prelink/kernel.prelinked.macho --report out/current/run95/analysis/early-prelink-alignment.json
python patches/run95/verify.py
```

只重编 Run94 冻结控制台，应用 `console.patch` 更新版本标签和真实 RAM 行；所有 Run94 诊断对象、
原生接口、28 个原始组件和正确 Run36 固件不变。共用 Run92 打包器增加显式可选参数，旧默认 ADT
逐字节复现。格式化全新 1 GiB APFS，使用既有上游 DBRDISK1 工具无损打包，沿用隔离 Data UUID。
内核既有 RamBlock 的 PackedRAMDisk 分支按需分配，非零初始页之外的空洞不预占 1 GiB RAM。

`memory-test.py` 执行固定 PE 的实际 ARM64 ADT/packed 校验、内存窗口分配指令与两个交接字段；
仅 UEFI 服务为模拟，不能证明手机当前有连续 4 GiB 空闲内存。没有合适窗口或 AllocatePages 失败时
必须拒绝启动；不能跳过所有权检查。`test.py` 另执行实际 1 GiB seed 的稀疏读写、ENOMEM、越界、
真实 RAM 行渲染与 Run94 回归；`verify.py` 独立回读最终 Android/FAT、冻结源和复用链接输入。

无需重刷已有 21H461 unixnu 根盘；Data 仍仅驻 RAM、重启即丢失，物理持久写入仍关闭。
4 GiB 包含内核、用户态和按需驻留的 Data，并不是 4＋1 GiB。仅改内存，不改 SMP/SEP/签名/Sandbox。
