# Gen8.2.1安全内存：Run161源码阶段

最新实测[Run172](history/run172-lpac-nsh.md)的CP/ZAP/安全退出及真实设备写回通过，
用户确认后续alive增长、未900e；这不独立证明保护CSW实际DMA或系统渲染。
本版按原厂修正自有S2CR的NSH位，
安全domain、SecureReady和probe读回门槛同步修改；owner/保护CSW/权限/布局/签名及SID2转换门控不变。
新增SID1/CB1只映射冻结的普通GPU图，不与SID2或保护CSW合并，不开LPAC队列。
[Run171](history/run171-smmu-store.md)的r31修正后仍900e，尚无真实CP/secure DMA证明。

[Run170](history/run170-memory-preflight.md)在既有移交/附着后增加SID2的319页ECATS转换验收，
不写SMR/context、不读CPU保护数据页，恢复TBU后才允许SecureReady；不把它当secure DMA或XPU数据权限证明。
CPU arena同时新增实际AT/PAR检查；已实测C4328/S319通过后仍900e，仍无真实CP/secure DMA证明，原owner/TSB/fault策略保持。

后续：[Run162真实后端验收](history/run162-secure-memory.md)已接入IOKit/SHM bridge/逐页归属/SID2，
生产源码模型与真实SDK编译通过；以下保留Run161当时的边界，不再代表最新源码缺口。
Run162实机GPUS READY、SID2/CB2，用户确认后续alive仍增长；只验收安全内存，不证明secure DMA/CP/GPU渲染。
[Run163](history/run163-hfi-secure-csw.md)实机已完成真实保护CSW回复和七ACK START，aq1/sec1/rst0，照片alive0x26。
[Run164](history/run164-hwsched-cp.md)恢复厂商RAW CP/签名ZAP/真实写回后已报告CP初始化阶段900e；不是UI加速版。
[Run165](history/run165-trusted-csw.md)修复CSW地址4GiB与当前256MiB trusted窗口不匹配，移入既有窗口，不扩大权限。
[Run166](history/run166-three-level.md)按实际DT限制GPU/secure IAS为min(UBS,39)，319页数据/权限/TSB不变；实测仍900e。
[Run167](history/run167-split-global.md)迁移普通GPU全局资源至TTBR1，secure后端对象/CSW/真实归属保持，但实测仍900e。
[Run168](history/run168-raw-fault-watch.md)提前只读观察实际SID0/2/5故障，实机仍900e，未见GPUF不证明SMMU干净；旧产物不改。
[Run169](history/run169-async-fault.md)补CM3异步故障/有界等待/首错立即发布；secure后端、stall策略、权限和归属保持，但已实测仍900e。
[全链路复盘](history/run169-full-chain-review.md)明确GPUS的4/4是页表页共享计数，不是SID2转换或secure DMA证明；下一候选先验收转换合同，不盲改owner/SID。
重要纠正：以下SHM bridge合同仅针对assign_mem参数；厂商PAS元数据反而禁止主动注册bridge，须独立连续4KiB对齐且非缓存。

2026-11-05。Run148已证实完整AQE配置会请求kind5/0x1007/0x13f000；
当前没有实现其真实安全内存后端。Run160的AP路径仍未证明CP取指或执行。
这两件事不能合并成“已证实secure内存缺失是900e根因”。

本轮以固定厂商源码补安全移交基础，而非再切换SQE值。
新增`patches/run161/GpuSecureAssign.h`和主机/ARM64编译验收；
**没有新boot、没有执行真实SMC、没有启用secure请求或GPU加速。**
用户已授权的Android只读采集未扩展为刷写、挂载debugfs或原始寄存器访问。

## 更正参考依据

本次从固定`fc30e54174d254ff7f33622a9278e4435f6718d2`的
`drivers/iommu/arm/arm-smmu/arm-smmu.c`重新取回110491字节，
SHA256为`e73488bfdbf34213a4527952023c293f0541c68ac788397481e6d3ac5f93f3ae`。
它包含`secure_vmid`及QCOM页表分配扩展。
历史Run160同名参考为另一个2390行版本，SHA256为`6345148d8448a1edcf49998cc353b8131741af20484b5aa38a13325d1dd03e68`，
不含这些扩展；旧参考的来源归类有误，不能视作上述厂商文件的完整实现。
头文件同样不同。旧文件原样保留，不修改发布归档，也不据此宣称旧硬件测试失效。

新增参考原字节保存在`patches/run161/reference/`，原许可证保留且不编译；
14项来源/路径/commit/哈希见`patches/run161/sources.json`。
复用的SCM/KGSL五份参考也已重新从固定远端取得并逐字节比较。

## 完整调用链

1. KGSL创建`gfx3d_secure` domain，先设置`VMID_CP_PIXEL`，再attach并取得实际CB。
2. 厂商SMMU把该VMID传入`qcom_io_pgtable_info`，QCOM页表实现传给页表分配器。
3. 页表页通过`qcom_scm_assign_mem`共享给HLOS RW和CP_PIXEL RO；失败页不得归还普通分配器。
4. CSW数据页通过`kgsl_lock_sgt`/`hyp_assign_table`独占移交给CP_PIXEL RW。
5. 安全VA只映射进secure domain，全部成功后才返回真实GPU地址和HFI host handle。

因此，“把数据页移交，然后用现有普通页表连SID2”仍少一层权限；
“把所有页都独占移交”也不对，CPU须保留更新页表的权限。
这里的secure domain使用厂商stage1上下文/页表机制，不是看到SCM里存在旧
`iommu_secure_ptbl_size/init`接口就应盲目调用它们。

| 对象 | 原owner | 目标owner与权限 |
| --- | --- | --- |
| CSW数据页 | HLOS | CP_PIXEL：RW(6)，无HLOS、无EXEC |
| 安全页表页 | HLOS | HLOS：RW(6)；CP_PIXEL：RO(4) |
| 回收数据页 | CP_PIXEL | HLOS：RWX(7)；但必须先完成真实DMA静止/撤映射 |
| 回收页表页 | HLOS、CP_PIXEL | HLOS：RWX(7)；同样不能跳过页表/TLB生命周期 |

固定枚举为HLOS=3、CP_PIXEL=10；不是SMMU CBAR.VMID或CB编号。
原厂OF的SID2是secure stream，不等于CB2；厂商为非SID0/1设备从CB>=2动态分配，
仍须现场确认空闲并独占，不能覆盖有效stream/context。
SID0、SID1、SID5、正确Run36 UEFI及其他设备不受本轮源码修改影响。

## 已实现与未实现

已实现的helper提供SCM64七参数的精确编码：
源列表4/8字节，区域描述16字节，目标ACL每项24字节；
元数据四个64字节区块分别存放源VMID、目标物理范围、目的ACL和扩展参数。
x5指向从参数索引3开始的扩展区，0x1117保留各指针参数类型。
所有地址保留64位，检查36位PA、4KiB页和2MiB范围上限及元数据重叠。

移交后不访问数据页；任意归属错误保守隔离，不自动回收。
记录原始SCM transport/firmware返回和x6续调cookie；busy及中断总调用数有界。
WAITQ/未完成续调会保留元数据，阻止下一次覆盖；不把busy或wait当成功。
这些仅是软件合同，不能保证一次固件SMC会返回或设备不会900e。

**尚缺真实生产后端：**
- 独立IOKit自有页及元数据分配，不能复用已被SID5映射的GMU arena。
- 元数据TZ可访问性/cache发布；按实际平台启用情况正确注册SHM bridge，不能用普通buffer假定等效。
- 对所有可达安全页表页执行上述共享移交；任一失败隔离整组资源。
- SID2的独立CB/ASID/TTBR、只含安全页的映射、故障/TLB/回收及HFI成功回复门槛。
- 全事务串行化与真实DMA静止；不能用CM3 reset或主机模型假定硬件已停。

在这些完成前不解除kind5/secure标志拒绝，不发下一张仅修改诊断输出的boot。
不需要用户为本轮再拍HUD或采集900e dump；原厂Android可保持现状。

## 验收

`TMPDIR="$PWD/out" python3 patches/run161/test.py`
完成参考哈希/关键链条检查、ASan/UBSan状态机/ABI测试和freestanding ARM64 Mach-O编译。
测试还直接调用Run160分配器，确认kind5/0x1007仍返回90。
输出：`out/current/run161/analysis/secure-assign-tests.json`。
生产Port未实现，模型返回0不代表真实SCM成功；尚无secure页表、CP或GPU渲染资格。

下一可测版本应完成真实分配器＋SHM bridge＋SID2 domain整条链，
再回到匹配厂商的HWSCHED/AQE启动，而非继续比较AP SQE的0/1/2/3。
现有Run160镜像与源码归档不覆盖；它仍只是原对照版本，不是本轮修复产物。
