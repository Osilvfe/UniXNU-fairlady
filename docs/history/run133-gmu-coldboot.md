# Run133：一次推进Gen8冷启动与HFI应答

## 2026-11-04 实测结果补记

11:48照片显示 `GPU A840 gmu-memory fw=4/4`，alive4，ESR96000061。
实际发布内核反汇编确认PC `fffffff00c0e63a4` 为 `bzero+0x44: dc zva,x3`，
LR `fffffff00c0cb560` 的前条指令从 `allocate` 调用bzero。
长度0xa7000正是新167页arena；FAR `fffffff9e6b85040` 已64字节对齐。
根因是新kIOMapInhibitCache映射仍执行通用DC ZVA清零，不是申请的指针未对齐。
本版未到CM3释放/HFI，未确认新167页翻译或固件启动成功；Run132时钟已通过的历史结论仍有效。
原x86 ASan/UBSan无法模拟这种内存属性异常，故原离线通过不足以覆盖该问题。
证据见 `patches/run133/hardware-20261104-1148.json`；修复和目标指令回归见[Run134](run134-nc-word-access.md)。
原镜像/发布时快照不覆盖。下文保留发布时实现与本地结论，不再作为最新实机状态。

更新：2026-11-03。按用户要求合并多个实际步骤，离线通过、实机待测，不再只发只读诊断版。

## 保留基线与源头

Run132在23:08实机通过PLL/475/150/RCG/162页；证据为`patches/run132/hardware-20261103-2308.json`。
本轮GmuClockSeq.h/.cpp/.h与Run132逐字节相同，触控/显示/按键无变更。实际冷启动依据同版厂商
Gen8.2.1 first_boot/register_config/device_start及gen8_hfi，源提交d447f713d6403f707a2910383495f4ada98cfa4d。
新增adreno.h/adreno-gpulist/kgsl_gmu_core原文与哈希，见`patches/run133/boot-source.json`。
A840参考继续用于A8xx ring/CP/IRQ/timer回归，不把其A740 GMU、RSC/PDC或warm wake直接搬来。

## 已实现的组合

1. 在HFI16K/log64K之外补VRB4K和trace16K，167页/11区全部通过真实QTB500 ECATS后常驻SID5。
   VRB填1024word容量和trace指针；trace使用DROP/version1、size/cookie/type，threshold/timeout0按原文关闭通知。
2. payload arena从分配端使用IOBufferMemoryDescriptor kIOMapInhibitCache，无额外缓存别名；
   HFI使用volatile32和system barriers，避免两个处理器更新同一WB缓存行时的clean/invalidate覆盖。
   页表仍cached并PoC发布。新增纯函数单测VRB/trace布局与容量边界。
3. 要求时钟成功、CM3 reset1、内存/HFI布局正确。只读GICD核对INTID112/332/336/337未使能，
   GMU/AO host source保持mask、clear旧事件，不写GIC、不新增handler。
4. 配置RPMH/FAL/fresh FW_INIT/BOOT_CONFIG2、队列指针、fence/CM3_CFG、Gen8.2.1共用六项GBIF、
   GBIF_HALT8、VRB/log/revision与缓存旁路。GMU revision按ADRENO_GMU_REV计算为08020100，不是物理chipid。
5. 真正释放CM3并等待FW_INIT_RESULT&1ff=100；再init HFI控制器并等待STATUS1。
6. 真正发出GET_VALUE GPUCLK（id12/type109/subtype0/seq1），按Gen8 V2/4word/padding布局写CMD队列和doorbell。
   轮询MSG队列而非masked IRQ；严格检查包长、环形索引、ACK类型和嵌入请求头，按HFI v2.7解释data/status。

FW/HFI各100ms、ACK1000ms，以实际CNTPCT/CNTFRQ单调计数限制并有硬迭代上限；poll间1ms sleep。
FW NMI/AO watchdog/fence/AHB错误提前停止。释放后失败重新assert CM3、保存回读和失败前FW/HFI/ACK/at/v。
不回收仍可能在用的backing、不清SID5、不关clock/rail、不撤共享vote、不自动重试。

## 必须区分的边界

这是冷启动和首个HFI应答尝试，不是完整Gen8 perf/bw/feature/core-start或GPU加速。
本轮没有新AP ICC/BCM带宽floor，保留boot NoC/DDR状态；厂商icc_set_bw的返回值未被检查，
不能据此证明现有带宽足够。新HUD必须能区分FW、HFI控制器、ACK和FW返回错误，不能把控制器ready当完整HFI初始化。
无secure SQE/AQE/CP提交、正常异步调度/IRQ生命周期或Metal/Turnip渲染接入；资格仍false。

## 产物与验收

```text
artifacts/current/run133/UniXNU-fairlady-run133-gmu-coldboot-boot.img
90,505,216 bytes
SHA256 769362db3157096f23808b9811ff94245afb31c5b6d3a7b30ad73c214f3e13ce

GPU A840 gmu-hfi-ack fw=4/4
GMUM E=3 n=11 pg=167 cb=<bank> hw=167/167 sid=5 on=1
GMUB s=7/0 fw=100 h=1 ack=1 d=<raw> e=0 rst=0 at=<address> v=<raw>
```

成功必须同时满足s7/0/fw100/h1/ack1/e0/rst0；此版成功要CM3已运行，不能再要求rst1。
d是查询原始返回数据，不是GPU渲染证明或测量频率。at可为MMIO物理地址或HFI队列IOVA。
错误70–85说明在补丁README；失败拍完整GMUB/GMUM/TOUCH，无需长期等待。仍六行HUD，GMUB替代已完成时钟摘要。

ASan/UBSan执行完整正常路径和新负例：stale FW、stale HFI、GIC/内存/时钟前置、索引/包长、
错误/负ACK、debug插包、NMI、各阶段超时及reset隔离；实际HUD/167页/VRB/trace与新对象MRS机器码验收通过。
原触控、UFS、panic、ARC、PLL、counter旧版反例及A8xx组件回归通过。原Run113–132快照和Run124–132镜像哈希不变。
源码、测试、来源审计、完整源码relink/prelink、early alignment、正确Run36启动链校验与快照均在本地完成。

只换boot、不重刷根盘。21H461、4GiB/1GiB RAM Data、cpus=1、208项var、物理盘写入关闭保持；
无真实SEP/数据加密。未操作/重启/刷写手机，离线验证不能代替实机确认FW执行或HFI应答。
