# Run166：遵守本板三级SMMU页表约束

## 后续实测

11:48照片alive4、`GPUX live s=26 W=3d7e650 v=1 B=2`，用户确认仍进入900e。
证据：`patches/run166/hardware-20261106-1148.json`。三级表修正未消除失败，无CP/渲染证明；
后继为[Run167全局高区布局](run167-split-global.md)。以下保留原发布说明，不改旧boot/源码归档。

## 发现的具体遗漏

Run165仍在最后s26/W检查点后进入900e，证据和[首取指复查](run165-cp-first-fetch-review.md)保留。
本轮继续核对实际原厂DT，发现`/soc/kgsl-smmu@3da0000`明确带有布尔属性`qcom,use-3-lvl-tables`。

固定SM8850内核`fc30e54174d254ff7f33622a9278e4435f6718d2`的
`drivers/iommu/arm/arm-smmu/arm-smmu.c`将此属性解析为`ARM_SMMU_OPT_3LVL_TABLES`，
在AArch64 stage1创建时执行`ias = min(ias, 39UL)`。
原字节已在`patches/run161/reference/arm-smmu.c`，SHA256
`e73488bfdbf34213a4527952023c293f0541c68ac788397481e6d3ac5f93f3ae`；未改或重编厂商参考。
实际打包DTB的SHA256仍为`253694054ecc829efbf918552f3264f5da06fa991e41572ff0f5b8464400870b`。

旧`gmuGpuInputBits`只读取IDR2.UBS硬件能力。当UBS大于39时，它使普通GPU和secure CSW使用四级表，
漏掉了这项板级限制。此前“覆盖全部UBS宽度”的测试只验证硬件能力，没有验证能力与板级策略的交集。
这是可复现的源码合同遗漏；不据此宣称唯一900e根因，ECATS通过也不等于真实CP取指已完成。

## 修复范围

- 共用`GmuMemoryAccess.h`返回`min(有效UBS,39)`；无4K支持或无效宽度编码仍返回0，不能把无效能力钳成39。
- 同一函数继续贯穿普通GPU的首次提交、最终重建、激活/再核验及secure后端建表，没有只改TCR或只改一端。
- GMU本身仍为32位；输出物理地址仍36位，HFI地址仍64位，超过4GiB的合法VA没有被截断。
- GPU启动VA、CSW的`0xf0000000`、原TSB窗口、SID/CB/ASID、所有PTE权限和319页真实CP_PIXEL数据归属不变。
  secure表在测试中由4页变3页，只对实际可达表页执行共享；未使用的容量不交给CP_PIXEL。
- 不修改ArmSmmu4K通用库、206项profile、HWSCHED/RAW/PM4、固件、签名PAS/ZAP或TRUST控制。

以Run165冻结产物增量构建，仅重编`GmuMemory.o`、`GpuSecureMemory.o`、`BootProgress.o`并完整重链接。
`GmuBoot.o`、`GpuStart.o`和`GpuZap.o`与Run165逐字节相同；启动流程及已有六行HUD不变，只有版本横幅变化。
旧Run165缺少独立的复用`GmuMemory.o`文件，校验时从其已核验哈希的冻结归档补回；未覆盖任何既有发布文件。

## 本地验收

- 对照真实DT与固定厂商属性解析/39位限制，重现旧代码四级表反例。
- 六种有效UBS能力及全部无效编码；使用实际生产建表/context/ECATS代码核验三级根、TCR、指令权限和大于4GiB的VA。
  超出有效IAS、TCR回读损坏均拒绝；SID2/SID5和HUPCF/非stall策略保留。
- 21组直接包含实际secure后端的ASan/UBSan测试，逐页核验319页、RO共享表及未映射尾部；
  数据移交后mprotect(PROT_NONE)，成功为3/3表页，仍覆盖所有权失败、SID/ASID冲突、故障和单次尝试。
- 重跑冻结512组完整安全START、206项适配器/TSB拒绝、21组真实ZAP后端及CP十阶段/fence回归。
  这些冻结路径未改，不将旧二进制回归冒称为新几何后端的执行证据。
- 实际XNU SDK编译、完整内核重链、独立拆包通过；归档成员无重名，新内存对象确实替换旧成员。
- 正确Run36 header/shim/UEFI/DTB/signature、配置/ADT/trust/RAM Data及用户态组件与Run165逐字节一致。

报告和源码归档位于`out/current/run166/analysis/`。本地测试不证明实机CP、secure DMA或GPU渲染成功。
本轮没有操作ADB、刷写或采集dump；仍为4GiB RAM/1GiB RAM Data/init208/cpus1/物理写入OFF。

## 新镜像与观察

`artifacts/current/run166/UniXNU-fairlady-run166-three-level-boot.img`

90,542,080字节；SHA256：
`d3a6847a73ec8675535579f7f3871fbac534013e9f5ac56882b44858afc833a9`。

只换boot，保持当前21H461根盘/unixnu分区，Run165不必重测。

- 先确认顶部`RUN166`。若看见早期GPUS READY，表页可能为3/3，不再要求旧4/4；不必专门抓拍这一闪过的阶段。
- 重点是末行GPUX是否越过s26；最终完整目标仍为`s=30/0 cb=0 hw=T/T cp=1 zap=1 fence=47505538`，再看alive继续增长。
- 若受控失败、停屏或900e，提供完整最后六行及后续状态即可，不把最后W当故障PC，不要求密集拍照或密文dump。

这是按原厂板级约束修正的候选，不是已经获得硬件GPU执行或Hello动画加速资格。
