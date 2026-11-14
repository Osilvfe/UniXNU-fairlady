# Run170：CPU现场映射与SID2转换门控

2026-11-06。承接[Run169全链复盘](run169-full-chain-review.md)：用户已确认Run169进入900e，
没有CM3/SMMU首错、RAW ACK或CP执行证据。本版补两项此前没有实机验收的内存前置合同，
**不是已确认900e根因的修复，也不是GPU渲染版**。

## 实测更新

17:52 照片为 alive=4、`GPUX live s=26 TX=83 v=1300b83 B=2 C=4328 S=319`，
用户明确确认随后进入900e。CPU第二轮4328页和SID2全部319页转换/恢复门控已经真实通过，
但尚无RAW ACK、CP idle、ZAP或fence；不是CP取指、secure DMA或XPU许可证明。
证据见`patches/run170/hardware-20261106-1752.json`；不建议重复测试本版。
后续[Run171](run171-smmu-store.md)修复原厂记录的r31 MMIO编译兼容隐患，不重复C/S探针或改安全常数。
以下保留发布时的配置和验证说明；原boot、源码、测试、构建器及归档保持不变。

## 镜像与观察

`artifacts/current/run170/UniXNU-fairlady-run170-memory-preflight-boot.img`

90,546,176字节，SHA256：
`b2d1a05d5fc0a17f76eacff22cbf16da3ad724e4143fdaeffc517b0562fb0864`。

只换boot，21H461根盘/unixnu分区不动。确认顶部RUN170；不要求重测失败旧版或采密文dump。
仍是原六行HUD，没有新增滚屏：

- `GPUX live ... B=2 C=... S=319`：C为第二轮CPU映射检查实际通过的总页数，S为SID2实际通过的页数，均为十进制。
  C应非零、S应为319；早期阶段C/S为0是正常的尚未完成状态，不能提前认定失败。
- `GPUC HOST k=... r=... p=.../... va=... pa=... par=... a=...`：CPU映射验收失败，停在CP之前。
  pa为期望物理页，真实地址/属性在par中；k=1输入边界、2翻译失败、3物理页不符、4非NC/未知属性。
  r=1普通arena、2 GMU页表、3 GPU页表、4空TTBR0根；这不是SMMU硬件fault的通用错误码。
- `GPUS AT p=.../... cb=... hw=.../319 va=... par=... clean=... fs=...`：SID2前置失败，未进入HFI/CP。
  p斜线后为probe错误；clean=1仅说明TBU与原路由检查/恢复通过，不表示清除了fault或DMA成功。
- 若仍900e，保留最后完整末行及C/S即可；C/S通过只缩小范围，不证明XPU数据访问正常或最后TX就是故障PC。
- 后续完整执行目标仍是`s=30/0 cp=1 zap=1 fence=47505538`及alive继续增长；当前没有这项实机证明。

## 1. CPU现场映射，不再把请求标志当观测

新增`GpuHostVisibility.h`和`GpuHostPlatform.h`：

1. arena准备后、CM3启动前逐页执行真实CPU `AT S1E1R`，检查PAR.F、物理页同一性及实际内存属性。
   只有成功才置`hostUncached=1`，不再无条件写1。
2. 自有SQE/AQE/pwrup/fence/ring准备后、SID0激活和首RAW之前，再检查整个arena，
   同时验证GMU/GPU页表池及空TTBR0根的CPU地址确实对应预期物理页。
   arena要求非缓存；页表仍使用原cache发布策略，仅检查地址同一性，不强迫它们变成NC。
3. AT/PAR临界段按本地XNU `machine_routines_asm.s::mmu_kvtop`的方式屏蔽IRQ/FIQ，
   另外保存并恢复原PAR和完整DAIF。每页一段，不在整个arena检查期间长期关中断。
4. 按本地XNU `proc_reg.h`同时识别Device及Normal NC、XS/非XS属性；不把合法的Device-GRE或XS误拒绝为WB。

没有改变PTE/pmap属性，没有新增cache维护或读写secure数据。
这检查的是指定内核VA的当前翻译，**不证明所有物理别名、stage2/XPU属性或GPU访问都正常**。
初始与最终两次检查之间的原固件加载、分配及页表策略不变。

## 2. SID2转换，不重编程stream/context

`GpuSecureProbe.h`在既有真实ownership移交和secure domain附着后、CM3 reset/GX collapsed时执行：

- 要求实际SID2精确匹配原slot/CB、无既存FSR/GFSR错误、TBU无其他fence或触发器占用。
- 采用固定原厂QTB500的特权、数据读、非安全总线事务合同：INFLD0=2、INFLD1=0x2408。
  CP_PIXEL是保护内存的owner，不等于必须设置ARM安全总线事务位；原厂通用fault复现路径也不因secure_vmid自动加SEC。
- 对319页逐一比较真实ECATS返回的物理页与独立分配的CSW backing；检查cold状态和FSR/GFSR。
- 恢复原TBU输入、trigger和fence，并再次核对SID2路由未变；失败保留资源，不清fault、不复位、不重试其他SID/权限。
- `FairladyGpuSecureReady`现在要求这项验收完成，未通过则不得回答保护CSW请求或继续HFI/CP启动。

没有调用`qcomQtb500Begin`去重写SMR/S2CR，没有改SCTLR/ACTLR/TTBR/fault策略，没有故意制造权限fault。
ECATS需要TBU寄存器写入和握手，**不是只读探针，也不是实际CSW数据DMA**。
AP调试事务能进行页表转换，不证明CP的SID/VMID/XPU数据权限或SQE取指已通过。
现有CM3异步故障、只读SMMU首错锁存和pending失败不复位仍保留。

## 源码、构建和回归

生产候选、测试及构建器位于`patches/run170/`；构建前17项源码/脚本哈希冻结于
`out/current/run170/analysis/source-freeze.json`，构建后逐项核对，157项组装/复用源码哈希另见`source-build.json`。
实际重编`BootProgress.o`、`GmuMemory.o`、`GpuSecureMemory.o`、`GmuBoot.o`、`GpuStart.o`并完整重链；
签名ZAP对象保持Run169字节，不改PAS元数据例外、签名、TSB或微码。

首次SDK编译发现历史secure-memory配方强制预包含Run166的`GmuMemoryAccess.h`，
与当前高区常量不兼容，编译报错，**未产出该次boot**。
构建器现将此强制包含和GPU include优先级固定到本轮组装源，实际五份编译依赖文件已核对：
没有历史GPU头文件或历史patch头文件进入编译。该发现属于本次重编配方问题，不是已证实的旧版900e根因。
失败尝试日志/冻结清单保存在`analysis/attempt1/`；没有修改Run166/169或绕过编译错误。

- ASan/UBSan执行实际PAR解码：256种属性、XS、64位PA、翻译失败、别名/边界及首错保留。
- 实际新内存准备/激活方法回归包含“重新检查发现arena变为WB时拒绝冻结和SID0激活”。
- 实际新安全后端33种场景：319页转换、错误PA、timeout/fault、global fault、cold丢失、TBU占用/不可读、
  旧route变化、预存fault、halt/恢复失败；确认probe期间没有SMR/context写入。
  模拟保护数据页用`mprotect(PROT_NONE)`，probe期间CPU不能访问；页表walker只读取HLOS仍可读的共享页表。
- 实际HUD checkpoint/首错发布函数重编执行，C/S可见、首错仍不被TX覆盖。
- 冻结HFI/512组安全START、RAW/CM3/队列、公平性、206项适配器、CP/PM4及21组ZAP回归重跑通过；
  与新增源码测试分开，不把冻结模型说成新的实机结果。
- 独立拆包确认正确Run36 header/shim/UEFI/DTB/signature；根盘配置、ADT/trust、RAM Data和用户态组件不变。

保持4GiB总RAM/1GiB RAM Data、init208/cpus1、物理写入OFF和原CPU显示/触控/panic。
本轮未操作手机/ADB、刷写、重启或原始手机MMIO；旧Run169 boot/源码归档不覆盖。
发布时尚待实测；后续实测仍900e，结果见本页实测更新，不宣称GPU渲染可用。
