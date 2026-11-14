# Run167：原厂 HWSCHED 的 TTBR1 全局内存布局

## 后续实测

13:53照片alive4、`GPUX live s=26 W=3d7e650 v=1 B=2`，用户明确确认仍900e。
证据为`patches/run167/hardware-20261106-1353.json`；全局高区修正没有消除失败。
后继为[Run168有序通知与首故障采样](run168-raw-fault-watch.md)。以下保留原发布说明，不改旧boot/源码归档。

## 实测前驱与本轮判断

Run166仍进入900e。11:48照片alive=4，末行仍为
`GPUX live s=26 W=3d7e650 v=1 B=2`，用户明确确认结果。
证据在`patches/run166/hardware-20261106-1148.json`；照片SHA256已重新读取核验。
三级表策略遗漏修正没有消除失败；W是doorbell写前绘制点，不是store返回或故障PC。

本轮找到另一项具体的原厂合同差异：本地HWSCHED的普通GPU全局资源仍位于低地址TTBR0，
原厂则把全局资源放入TTBR1，TTBR0留给可切换的进程页表。
这不是对当前900e唯一根因的证明。此前成功的13T/myron AP-ring路径确实能用低地址TTBR0，
不能因此声称所有Adreno都必须使用split；本轮针对的是本机固定HWSCHED链，而非跨代替换。

依据是固定SM8850原厂源码，未联网替换或修改参考文件：

- `patches/run160/reference/kgsl_iommu.c`：`KGSL_IOMMU_SPLIT_TABLE_BASE=0x0001ff8000000000`，
  `kgsl_iommu_default_pagetable`使用该全局基址；映射层将bit48置位的GPU地址符号扩展后交给IOMMU。
- `patches/run160/reference/oneplus-sm8850-arm-smmu-qcom.c`：仅GPU SID0启用TTBR1，
  `qcom_adreno_smmu_set_ttbr0_cfg`独立启用/切换低区，而不重建全局高区。
- `patches/run160/reference/adreno_gen8_hwsched_hfi.c`：进程上下文注册携带TTBR0及ASID。
  不将这段进程注册代码当作已经证明首次RAW必然改写TTBR0的动态证据。
- 固件首次RAW先从自身描述符编程ring并启用SQE，之后才复制首条PM4，
  既有[固定固件审计](run165-cp-first-fetch-review.md)保持有效。

## 源码改动

1. 六个自有SQE/AQE/ring/memptrs/pwrup/fence，以及普通HFI申请的GPU共享资源，统一放入上述全局窗口。
   对外GPU寄存器/HFI/PM4使用原厂49位地址形式，建表与ECATS显式转为64位符号扩展形式；不截断高半部。
2. 普通GPU使用真实`ArmSmmu4KBuildUpper`，按Run166的min(UBS,39)构建TTBR1；
   TTBR0另分配、清零、发布真实4KiB空根，只有空根没有叶映射。两根物理页互不重叠，无低地址别名。
3. 原生产context编码同时接入上下两区，回读TTBR0、TTBR1、TCR及两项MAIR；保留SID0/CB0、ASID和逐页数据/指令ECATS。
   错误读回、无效几何、分配失败、权限/翻译失败均受控拒绝，不新增SID1接管或绕过。
4. 普通GPU池的虚拟槽按pool编号划分，不再附带物理arena前缀偏移；物理backing、GMU地址及权限不变。
   同时保持4KiB到2MiB的防御性GPU对齐。

需纠正本轮中途推断：原厂`hfi_mem_alloc_desc.align`低8位约束**GMU VA**、高8位约束GMU映射大小，
不是通用的GPU VA对齐合同。旧GPU地址含arena偏移的现象可以重现，但不能称为已确认的GPU64KiB对齐缺陷，
更不能据此认定它导致900e。防御性对齐不是本版根因证明。

GMU本身仍32位；secure CSW仍为SID2、`0xf0000000`、319页CP_PIXEL RW及共享RO页表，TSB不扩大。
SQE/AQE只读可执行、其他页权限与缓存属性保持；固件、频率、206项profile、RAW/PM4、签名PAS/ZAP及TRUST不改。
仅重编`GmuMemory.o`和版本横幅`BootProgress.o`，完整重链接；
`GpuSecureMemory.o`、`GmuBoot.o`、`GpuStart.o`、`GpuZap.o`与Run166逐字节相同。

## 验证与边界

- 新ASan/UBSan模型抽取并执行实际生产分配器、微码复制、最终建表、准备和激活函数；
  核验高区PTE、真实独立空低根、数据/指令ECATS，以及SID1/2/5保持。
- 在模型中替换TTBR0后，TTBR1页表行走仍能访问全局SQE；旧低地址无映射。
  这只是页表行走模型，不是硬件TLB、真实固件改表或实际取指的证明。
- 验证不支持高区窗口的UBS32/36拒绝；有效39位配置、TTBR1损坏、执行翻译失败、冻结后追加拒绝通过。
- 新编译512组安全START覆盖两种wire版本/全部队列位置，普通高位地址回复和原secure CSW回复分别验收。
- 21组真实secure后端、包含高位微码/PM4地址的CP十阶段及fence顺序通过；冻结206项适配器和21组ZAP/PAS回归重跑通过。
- 真实XNU编译/完整重链通过，确认新对象实际引用`ArmSmmu4KBuildUpper`，不是只改配置或HUD。
- 独立拆包核验正确Run36 header/shim/UEFI/DTB/signature；配置、ADT、trust、RAM Data和用户态组件与Run166逐字节一致。

本地通过不证明实机900e已解决，也没有CP执行、ZAP认证、GPU写回或渲染资格。
没有操作ADB、刷写、重启或采集900e密文dump。旧boot/源码归档不覆盖。

## 镜像与观察

`artifacts/current/run167/UniXNU-fairlady-run167-split-global-boot.img`

90,542,080字节；SHA256：
`a7b1abd472829d57e1fa9ff509e08d2e27ff0ef05410efd1d7fe240af30f702c`。

只换boot，21H461根盘/unixnu分区不动；4GiB RAM/1GiB RAM Data、init208/cpus1、物理写入OFF、CPU显示/触控/panic与六行HUD保持。
确认顶部RUN167。重点看GPUX是否越过s26；完成目标仍为
`GPUX s=30/0 cb=0 hw=T/T cp=1 zap=1 fence=47505538`，再确认alive持续增长。
若为受控失败，保留整行；高位基址读回或高区翻译失败也不能算CP执行。
若900e，发最后完整六行并说明现象即可，不要求密集拍照、重复旧版或采密文dump。
