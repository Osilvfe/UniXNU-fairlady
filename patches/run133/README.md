# Run133：Gen8冷启动与首个HFI请求应答

**2026-11-04实测更新：本版已在CPU清零阶段panic，停止作为当前候选。**
PC `fffffff00c0e63a4` 是 `bzero+0x44` 的 `dc zva,x3`；LR指向 `GmuMemory.cpp::allocate`。
新167页非缓存arena仍走通用bzero，地址虽64字节对齐仍触发ESR96000061。
尚未执行CM3冷启动/HFI，不能据此判断固件失败；证据见 `hardware-20261104-1148.json`。
Run134同时修复清零、复制/比较和HFI/VRB/trace访问，保留本版完整冷启动源码及原镜像/快照。

一次合并推进：VRB/trace内存、GBIF/GMU启动寄存器、CM3释放、FW ready、HFI控制器初始化及真实GET_VALUE应答。
不再只发布探针版。Run132已实机通过的PLL源码三文件逐字节保持，触控/显示/按键不改。

镜像：`artifacts/current/run133/UniXNU-fairlady-run133-gmu-coldboot-boot.img`
90,505,216 bytes；SHA256 `769362db3157096f23808b9811ff94245afb31c5b6d3a7b30ad73c214f3e13ce`。

## 一次性接入的实际路径

- 依匹配Gen8.2.1 hw-scheduler路径补VRB4K和trace16K，新增5页，总167页/11区；
  仍须全部真实ECATS比较并常驻SID5。原HFI16K、log64K地址不变。
- VRB[0]=1024、VRB[2]=trace IOVA；trace DROP/version1/size16K/cookie/type1。
  按源码文档使用threshold0/timeout0，禁用无异步消费者时的trace通知，不拿A740布局替代。
- CPU arena通过IOBufferMemoryDescriptor的kIOMapInhibitCache分配，从分配端避免HFI相邻双向索引的WB缓存行竞态，
  不叠加物理内存别名。页表仍按原方式cached并PoC发布。
- 按gen8_gmu_register_config设置RPMH/FAL、fresh FW_INIT/BOOT2、队列表、fence/CM3CFG、
  Gen8.2.1选中的六项GBIF配置、GBIF_HALT8、VRB/log指针与0x08020100 GMU revision、缓存旁路。
- 释放CM3，等待FW_INIT_RESULT&1ff=100；再写HFI_CTRL_INIT1，等待STATUS bit0。
- 发送V2 GET_VALUE(id12/type109 GPUCLK/subtype0/seq1)，按4word对齐、fafafafa填充；
  使用真实MSG队列读取及嵌入请求头关联ACK，按HFI minor7解析data/status。不伪造FW ready、ACK或成功值。

## 观察一行即可

```text
GPU A840 gmu-hfi-ack fw=4/4
GMUM E=3 n=11 pg=167 cb=<bank> hw=167/167 sid=5 on=1
GMUB s=7/0 fw=100 h=1 ack=1 d=<返回值> e=0 rst=0 at=<地址> v=<值>
```

成功必须同时满足s7/0、fw100、h1、ack1、e0、rst0；这次成功需要CM3已释放，**不再要求rst1**。
d是GPUCLK查询原始返回值，不能直接当作GPU渲染已工作或计量频率。
at是最后MMIO物理地址或HFI队列IOVA，v是寄存器/报文值。仍六行HUD，GMUB替换已完成时钟摘要。
失败拍完整GMUB/GMUM/TOUCH即可，无需等很久。前置未执行时部分字段尚未采样，不能只看rst0认定已启动。
70映射、71前置、72GIC线启用、73不可读、74配置、75FW超时、76HFI超时、77NMI/AO错误、
78队列布局、79CMD队列、80ACK超时、81报文损坏、82ACK不匹配、83FW拒绝、84FW错误消息、85reset异常。
FW/HFI各100ms、ACK1000ms，按CNTPCT/CNTFRQ墙钟检查并有循环上限，1ms睡眠；调度/单次MMIO仍可带来超时误差。

## 安全与范围

GICD只读要求INTID112/332/336/337关闭；GMU/AO host source保持全mask，不注册handler、不写GIC。
ACK直接轮询共享队列，不等待已mask的IRQ视图。错误不放宽匹配；NMI/AO错误立即停止。
释放后失败重新assert CM3并记录回读，保留失败前FW结果/ACK/at/v，内存、SID5、时钟和rail不释放/降票；不自动重试。

**不是完整GPU加速驱动。** 本轮未发送perf/bw/feature/core-start整套HFI初始化，也没有新AP ICC/BCM DDR floor、
secure SQE/AQE/CP提交或Metal/Turnip渲染。保留boot NoC/DDR状态；厂商first_boot的icc_set_bw不检查返回，
这不证明当前带宽足够。若失败停在FW/HFI/ACK，新HUD给出真实停止点，不宣称整个vendor启动已完成。

来源与完整边界见`boot-source.json`；新增同版adreno.h、adreno-gpulist和kgsl_gmu_core原文与哈希。
A840参考的ring/CP/IRQ/timer继续回归，不套A740 RSC/PDC/warm wake流程。
本地ASan/UBSan覆盖完整正常路径、旧FW结果/已就绪HFI拒绝、坏布局/索引/包长、错误或负ACK、
debug插包、NMI/各阶段墙钟超时、失败reset隔离、167页/VRB/trace和实际六行HUD。
机器码实际检查CNTPCT/CNTFRQ MRS，原panic/UFS/触控/ARC/PLL回归保持。

```sh
python3 patches/run133/build.py
python3 patches/run133/test.py
python3 patches/run133/hardware-audit.py
python3 patches/run133/gpu-reference.py
python3 drivers/BootProgress/Test/early-alignment.py out/current/run133/build/fairlady/kernel/kernel.macho --report out/current/run133/analysis/early-source-alignment.json
python3 drivers/BootProgress/Test/early-alignment.py out/current/run133/prelink/kernel.prelinked.macho --report out/current/run133/analysis/early-prelink-alignment.json
python3 patches/run133/verify.py
python3 patches/run133/snapshot.py
```

源码relink/prelink，无二进制指令patch。只换boot，正确Run36链、21H461根盘、4GiB/1GiB RAM Data、
cpus=1、208项var和物理盘写入关闭保持；无真实SEP/数据加密，运行资格false不提升。
发布时离线构建/回归/封装核验通过；后续实测panic见页首，发布时快照不覆盖。代理未操作手机。
完整记录：`docs/history/run133-gmu-coldboot.md`。
