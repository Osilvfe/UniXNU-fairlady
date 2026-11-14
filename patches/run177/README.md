# Run177：真实用户态二维提交与自动回读验收

继承 Run176 实测换页/回收基线，不覆盖旧源码、boot 或原归档。

本版一起接入：
- Root 专用 `FairladyGpu2D` / `FairladyGpu2DClient`，独立有版本的受限 ABI，不假冒 NativeAdreno/Metal。
- 用户 BO 分配、在相同 IOVA 上切换对象、任意 R32_UINT 颜色填充、设备完成戳、4KiB 像素回读、释放及异常关闭。
- GPU/HFI 单飞锁覆盖用户调用和后台健康轮询，避免旧 worker 的复制/写回覆盖新 sequence 或 ACK。
- 真实 ARM64/iOS 用户程序，4KiB SHA256 签名、精确 IOKit 类授权、独立 owner trust module；原 Apple 两模块逐字节保留。
- 上游 RAM addon 写入与只读 union 启动任务通道，自动运行八次交替 BO 绘制，用户进程逐项校验 8192 个像素，再释放和报告。

保持 Run36 shim/UEFI/DTB/签名、原根盘与 1GiB RAM Data seed、init208、CPU 显示/触控/panic 和六行 HUD。
只替换 boot；新增三个 owner 文件写入 RAM Data，不改物理 unixnu 分区。

成功末行：`GPUUSR s=5/0 c=1 n=8/8 ok=1 p=0 e=0 job=5/0 add=3/0`，随后 alive 继续增长。
`c` 是真实连接数；`n` 是当前连接的完成绘制/不同设备完成戳的回读次数；`ok` 是用户程序验证后、对象释放后的验收次数。
若停在 `c=0`，重点是 owner 任务/签名/IOKit 打开链，不再把问题归因于已通过的 A2D 或动态 VM。

镜像：`artifacts/current/run177/UniXNU-fairlady-run177-user-2d-boot.img`。
尚待实机；本地 actual probe → mock IOKit → actual runtime/VM/PM4 链通过，不冒充实机 IPC/DMA 证据。
不是 Turnip、Metal、shader/3D 或 Hello GPU 加速。未暴露用户 PM4、PA、页表或 CPU 映射，也未接 IOSurface。
详见 `docs/history/run177-user-2d.md`。
