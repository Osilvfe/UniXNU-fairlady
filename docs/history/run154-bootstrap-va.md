# Run154：独立 GPU bootstrap IOVA 布局

## 最新实测与复盘

13:35照片仍为 `GPUX live s=26 W=3d02054 v=1`，未见 NOTIFY/CP/ZAP 完成证据；
本次未明确确认是否进入900e，不把 Run153 的确认沿用到本版。
暂停继续试探构建，见[Run150–154复盘与下一轮门槛](run154-bringup-retrospective.md)。
已确认遗漏 AP 总线底票/归属的等价验证，但尚未证明崩溃因果；下文保留发布时说明。

2026-11-05。Run153最新照片仍为alive4、`GPUX live s=26 W=3d02054 v=1`。
用户先反馈“仍然”，随后确认再次进入900e。没有NOTIFY/CP/ZAP完成证据，不把最后绘制点当故障PC。
照片hash及边界记录在patches/run153/hardware-20261105-1305.json，不操作手机、不采集dump。

## 再次查参考，选择可验证的布局隔离

已刷新IssacL04/Adreno740 main至a9a2cbb、myron a8xx仍为5bbeb3b。
没有发现可直接认定解决本板首次CP执行的A840v2实机补丁；不把新模块重组/编译通过当硬件证明。
继续使用13T已成功旧链d414fff/c61a603的固定参考，不切换到未经同等实测的新standalone。

13T的SQE/AQE、ring、memptrs和pwrup/scratch各有固定低GPU VA，与GMU分配池的offset无关。
本地此前所有GPU VA统一由0x80000000加服务arena offset生成，把主机私有启动缓冲区也混入
HFI共享分配地址策略。它们的ECATS通过，不能断言地址非法，也不能排除首次取指的地址分类问题。
本轮采用参考低地址布局，隔离这一差异；不是宣称已找到900e根因。

## 源码修改

| 缓冲区 | GPU IOVA | 本地槽容量 |
| --- | --- | --- |
| SQE | 0x100000 | 512KiB |
| AQE | 0x180000 | 512KiB |
| AP ring | 0x200000 | 32KiB；当前实际使用8KiB/16KiB backing |
| memptrs | 0x300000 | 4KiB |
| pwrup | 0x301000 | 4KiB |
| 独立sentinel | 0x302000 | 4KiB |

地址逐项对照固定NativeAdrenoGpuContext.h，容量按槽间距及本地固件上界限制，
没有套用A830固件长度或硬件参数。真实物理backing仍来自已持有的arena，权限仍为
微码RO+EXEC、数据RW/NX；只改变这六个缓冲区的GPU虚拟地址，不创建同页旧高VA别名。

host-only的bootGpu参数由gpuOwnBuffer显式选择，HFI请求解析/服务不提供这个选择。
槽选择在真实GPU页表commit之前完成，限制私有handle、kind0、GPU-only无GMU导入、
容量和对齐；所有GPU区间还进行碰撞检查。失败时不调用commit或消耗分配池。
幂等分配必须保持原地址。普通HFI共享服务仍使用原0x80000000+offset，GMU VA不变。

保留Run153的GPU IDR2.UBS几何、HUPCF与实际CB0/SID0，GMU/SID5仍32位；
ACTLR仍0x32b。TSB安全窗口及签名PAS13不改，不使用TRUST_CNTL fallback。
首SQE/WPTR连续写、pending期间只读AO/SMMU/完成页、真实fence后才读GX、
RBBM IRQ投递0、签名ZAP/unsecure后GMEM保护、失败隔离均保留。
不新增HUD行、滚屏或无界等待，不启用用户态GPU渲染接口或假secure后端。

## 验证与限制

- 实际gpuOwnBuffer、六槽分配器、PTE构建和CB0指令/数据ECATS模型在ASan/UBSan执行。
- 检查六个低VA映射到实际分配页、高HFI服务VA不变；权限/页数与SID5保留。
- 覆盖幂等、未知槽、错误kind/GMU导入、超容量、错对齐、VA碰撞，均在commit前拒绝。
- 旧分配器高VA仍作为回归模型，不能由新候选反向宣称旧地址已证实无效。
- 完整源码构建/预链接、主机回归、源内核与预链接early-alignment、正确Run36 UEFI/FAT/
  根盘配置回读、catalog及源码归档验证作为发布检查；旧镜像/快照不覆盖。

报告及source-snapshot.tar.gz在out/current/run154/analysis。本地通过不是实机取指或DMA权限证明，
普通GPU访问的VMID/XPU权限及完整Gen8.2.1 AP启动合同仍未全部排除，系统GPU合成尚未接入。

## 产物和观察

`artifacts/current/run154/UniXNU-fairlady-run154-bootstrap-va-boot.img`

90,533,888字节；SHA256 `847a00d7b0ac2d41358f1ffe7d29a32a5b5a910bbc88345cd0e103f7041ce0e4`。
只换boot，仍配同一21H461根盘、正确Run36 UEFI/shim/DTB、4GiB/1GiB RAM Data、cpus=1、
208项var、物理写入OFF、CPU显示/触控/panic、六行HUD和五项资格false。

关注s26是否出现NOTIFY=3d0201c、BUSY/IDLE，或新的s21/101、s25/106、s26/107具体错误。
最终仍须s30/0、cb0、cp1、zap1、fence47505538；既有CPU Hello不是GPU渲染验收。
若同样失败，只需最后完整六行并说明是否900e/仍读秒，无需重测旧版或再次收集密文dump。
