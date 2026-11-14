# Run176：同一 IOVA 换物理 BO 并真实绘制

## 20:32实测更新

用户照片 `2026-11-06-20-32-05-876.jpg` 显示 `GPUVM s=10/0 n=8/8 A=8da0f6000 B=8da0fa000 ok=1 p=0`，alive=7秒。
受控内核动态 BO 同 IOVA 换页、八轮真实 A2D、双 context 同步和最终回收已通过。
没有后续 alive 观测，不认定长期稳定；用户态/3D/呈现仍未接入。原 boot、源码和发布时归档保持不变。
证据 `patches/run176/hardware-20261106-2032.json`。以下保留发布时实现与配置说明。

2026-11-06。Run175 已实测四轮 A2D 填充，本版继续完成动态资源/VM 的受控内核子集。
不是重复要求用户验收旧 CP 或旧 2D 流，也不发布只有身份信息的伪用户 GPU 服务。

## 实现与边界

1. 激活前分配 64KiB physically-contiguous NC BO 池，逐页核验真实 CPU AT/PAR、物理地址和属性；
   三页 cached 下半区页表由固定上游 `ArmSmmu4KLivePrepare` 准备，叶子初始全空。
   IAS39 / OAS36、2MiB aperture `0x40000000`；上半区原固件/引导图继续保持冻结。
2. 四个内核对象槽、页粒度 extent bitmap、单调不复用句柄、映射状态和在途引用；
   暂无用户导入、任意 IOVA、通用多进程 VM 或用户 shader 提交。
3. 实际 RAW 单飞锁和 GPU idle 后才更新；精确观察 SID0/CB0、SID1/CB1、两个 ASID/TTBR/配置/故障寄存器，
   禁止额外匹配/外来流进入本银行。保留既有 CFIE、ASIDPNE、TBI 硬件读回约定，不弱化其余字段。
4. 同一张下半区根图被 CB0/CB1 共享。短时 TBU halt 覆盖更新窗口，不借 ATS 改路由。
   直接更新真实固定 L3 页，DC CVAC + DSB 发布，再分别执行两个 context 的 TLBIALL/TLBSYNC。
   前后精确审计下半区拓扑和上半区实际物理图；恢复原 TBU 请求、输入和 trigger。
5. 任一上下文、表图、halt、同步或恢复不确定时 poison VM，保留池/表/对象；只封锁已确认自有的 SID0/1 路由。
   不改 SID2，不释放可能仍被 DMA 引用的内存，不在丢 fence 或 RAW ACK 时重置 CM3。

上游复用文件固定为工作区 `UniXNU` 提交 `eb4405b194dc9af57341a121f36fbf5ba6393b64` 的
ArmSmmu4K Live/Program/Audit 源码，原许可保留在 `patches/run176/arm-smmu/`。
不用上游单 context updater 直接更新共享双 context 根图；板端事务额外同步两个真实 context。

## 自动验收

保留缩短后的 8 次 CP 和 4 次静态 A2D 前置；随后两次动态 BO 实验在同一次受控任务中执行，不再插入长等待。

- A/B 分别分配 16KiB、物理地址不同，映射位置相同。
- 先映射 A，四次真实 A2D 填充、全像素和 CACHE_CLEAN fence 验收，解除引用/撤映射。
- 再映射 B，同样四轮；核对 B 新结果、A 最终内容不变，原静态 ledger 和两 BO 全部保护区保持。
- 最后撤 B、释放 A/B，确认四次 VM 事务、八次 context 同步、空拓扑、零映射/引用/分配位。
- 测试只在离屏 NC 池内，不连接 GOP/IOSurface，因此不应期待本版加速 Hello 或画屏幕色块。

本地 ASan/UBSan 执行实际板端 `VmPort` 与上游物理图实现，覆盖双银行失效、TBU halt/恢复失败、
上下文/路由/描述符损坏、busy 拒绝、stale 句柄、引用期间拒绝撤映射与释放、失败资源保留。
另一测试执行实际生产 GPU 包装器和 PM4 流，通过真实 L3 描述符模拟 GPU 访存；
验证 A/B 换页绘制，并注入缺 fence、缺 ACK、第二轮错误保留旧翻译，确认不释放在途对象、不重置 CM3。
这些是软件模拟，不冒充实机 TLB/DMA 或长期稳定性验收。

## 镜像与观察点

`artifacts/current/run176/UniXNU-fairlady-run176-live-vm-boot.img`；hash 见同目录 `.sha256` 与独立拆包报告。
只换 boot，21H461 根盘 / unixnu 分区不变；正确 Run36 shim/UEFI/DTB/签名、4GiB RAM / 1GiB RAM Data、
cpus1/init208、物理写入 OFF、CPU 显示/触控/panic 和六行 HUD 均保留。

成功：`GPUVM s=10/0 n=8/8 A=... B=... ok=1 p=0`，A/B 两个 PA 不同，随后 alive 继续增长。
失败只需最终完整 HUD 和是否 900e，不必密集拍照或重测旧版。阶段号为 BO/VM 测试，不是 3D 渲染阶段。

| s | 含义 |
| --- | --- |
| 1 / 2 | 准入 / 分配 A/B |
| 3 / 4 / 5 | 映射 A / 绘制 A / 撤 A |
| 6 / 7 / 8 | 映射 B / 绘制 B / 撤 B |
| 9 / 10 | 释放验收 / 通过 |

错误 180/181：poison 或句柄/引用/映射冲突；182：实际 idle 拒绝；183/185：更新前板端合同/表图不符；
184：TBU halt；186：表页发布；187/188：CB0/CB1 同步超时；189：更新后审计；190：TBU 恢复。
191：整体验收准入；192：BO 分配/视图；193：引用管理；194：内容/保护区；195：最终回收验收。
绘制错误仍保留 150–156；GMUC/GPUF 首错优先。

## 后续

实机换页完成后，才把资源/完成管理接入匹配的用户态驱动 ABI 和受控提交。
目前没有宣称用户态 Metal/Turnip、shader/3D、IOSurface 导入或系统 GPU 呈现完成。
