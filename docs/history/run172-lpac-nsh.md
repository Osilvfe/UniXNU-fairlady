# Run172：新13T参考揭示的SID1与NSH路由缺口

2026-11-06。Run171已确认仍900e，照片alive4、s26/TX、B2/C4328/S319。
r31写入兼容修复未消除故障；没有RAW ACK或CP执行证明，旧发布物和归档保持。

## 实测更新：首次真实CP执行与写回通过

18:43照片alive=`0x13`（19秒），完整末行为：

```text
GPUX s=30/0 cb=0 hw=378/378 cp=1 zap=1 fence=47505538
```

GMU为`E=3 n=19 pg=4263 cb=20 hw=4263/4263 sid=5 on=1`。
用户随后确认：按要求再观察约20秒，alive仍增长、未进入900e；未提供后续精确alive值。
证据见`patches/run172/hardware-20261106-1843.json`。

结合本版真实执行顺序，已通过：首CP初始化RAW/idle、签名ZAP认证、安全模式退出/GMEM保护，
以及由零初始化的自有fence经`CP_MEM_WRITE`写成`0x47505538`并完成末尾健康检查。
这不再只是ECATS、START或主机模型通过，**首次确认真实命令处理器执行和设备写回**。

Run172作为新的CP可执行基线保留，boot、源码、构建器、测试和原源码归档不改。
SID1与NSH在同版一起修改，不能据此独立断定哪一项是900e的唯一原因，也不回退其他已经验收的修复。
本次只证明启动和短观察窗口：不是长期稳定、2D/3D绘制、保护CSW独立DMA或系统GPU合成通过。
下一步见[渲染接入门槛](../gpu-render-next.md)，不再要求重复旧版SQE/900e对照。
以下为本版发布时的配置和验证边界。

## 镜像与观察

`artifacts/current/run172/UniXNU-fairlady-run172-lpac-nsh-boot.img`

90,546,176字节；SHA256：
`0df8936df0a992ce17e582004f78b4ecf058e684ac8669a987f548288fe2d6c6`。

只换boot，21H461根盘/unixnu分区不动。确认RUN172；仍为六行HUD。

- 原末行新增`L=1`：SID1/CB1已完成普通GPU全部数据页、微码指令页转换及TBU恢复，随后才允许首RAW。
  早期L=0只是尚未完成，不能提前判断失败；L=1仍不是实际LPAC取指或CP执行证明。
- `GPUL s=<phase>/<result> cb=... hw=.../... rst=...`：SID1前置未通过，尚未进入首CP。
  result=19包含已有SID匹配，3为无法认领要求的空闲CB1，4为ASID冲突；不强占资源。
- 若通过，关注是否越过`s=26`，或出现`GPUF`/`GMUC`；完整执行门槛仍为`s=30/0 cp=1 zap=1 fence=47505538`且alive增长。
- 如仍900e，保留最后完整HUD和后续现象即可，不需重测旧版或密文dump。

## 新参考与证据边界

用户新增：<https://github.com/Shad0w23333/UniXNU-OnePlus13T/tree/main/Adreno830>。
本地固定到`8c1829588f75490093c74d42143305d292c26114`，位于`out/reference/unixnu-oneplus13t-shad0w/Adreno830/`。
该合集README与PROGRESS明确记录13T/21H461 GPU实机运行；本轮查阅的是源码与作者记录，没有独立复测13T。
它不是myron的A840v2 HWSCHED实现，不能整组照搬；同样不能把所有“代码完成”条目当作已上机。

关键新依据为`docs/ARCHITECTURE.md` 4.5.5和`A830Cp::startCp`：
即使不启用LPAC队列，遗漏SID1也可能让BR/BV的SQE停在THREAD_SYNC（PC 0xe3/0x4a），
作者引用的早期同SoC轮次甚至整机复位，因此它把LPAC路由列为SQE之前的功能门槛。
本地先前“LPAC队列关闭，所以不连接SID1”的推断证据不足，应与微码启动访问分开。
**这是SM8750/A830经验，不是SM8850/A840v2相同依赖或当前900e因果的实机证明。**

## 两项源码修正

### 1. 精确的原厂NSH路由

固定SM8850厂商内核`fc30e54174d254ff7f33622a9278e4435f6718d2`：
`arm-smmu.c::arm_smmu_write_s2cr`显式写`SHCFG_NSH`；同版头定义其值为3，位域为9:8。
因此正常路由应为`0x300|bank`，阻断路由为`0x20300`。
本地旧代码仅写bank/`0x20000`，SHCFG实际为0；此前只核对bank/type，漏了这项总线属性合同。

新增`GpuStreamRoute.h`统一常量；普通/GMU QTB路由、安全SID2附着、SecureReady、SID2 probe、
retained-route读回和RAW故障watch一并改为NSH。只改本轮自有stream，原始foreign路由恢复仍逐字保留。
这不是扩大trusted范围或绕过保护；CPU/PTE cache策略、owner、权限、页表几何及地址布局不变。

### 2. 本板SID1的独立CB1

实际DT明确存在`gfx3d_lpac`/SID1；固定SM8850 KGSL在创建GPU默认页表前初始化该context，
厂商SMMU将SID0/1限定在CB0/1。故本版采用SID0/CB0、SID1/CB1，**不照搬13T把SID1与SID0都路由CB0的做法**。

在GX仍collapsed、普通GPU内存图已冻结时：

1. 原SID0/CB0验收完成后，为SID1严格认领未路由、SCTLR.M=0的CB1；已有SID1精确/掩码匹配、
   外部stream占用CB1或ASID碰撞则受控拒绝，不复位/覆盖外部上下文。
2. CB1使用独立ASID0x101，与CB0共享不可变TTBR1普通GPU图及独立空TTBR0根。
   不映射SID2保护CSW，不新增物理页、不扩大权限或CPU访问保护数据。
3. 逐页验收数据与微码指令转换、完整context/NSH路由读回及TBU恢复。
   失败保留资源，不进入CP；真实RAW入口再要求SID1数据/指令验收完整。
4. 只读首错观察从SID0/2/5扩至SID0/2/5/1，并要求SID0/CB0、SID1/CB1及四个上下文互异。

本版只补启动取指路由，不开启LPAC队列、AQE1执行/微码、抢占或按进程页表切换，
没有新增LPAC aperture SMC；现有CP aperture、HWSCHED/AQE0、RAW/PM4、签名ZAP/PAS顺序保持。
L1、ECATS、START均不能替代真实CP DMA/写回验收。

## 验证

- ASan/UBSan执行实际生产分配/prepare/activate函数和真实页表构建器：SID1独立ASID/共享不可变根、
  全数据/指令页转换、NSH读回、占用CB1、已有SID1/掩码/外部路由、ASID冲突、取指故障和SHCFG写丢失拒绝。
- 新真实四stream首错watch和真实`Port::startGpuQueue`入口重编执行；
  未完成SID1数据/指令验收、错误CB/context或旧SHCFG=0均阻止RAW。
- 33种实际安全后端在新NSH合同下重编重跑，包括319页probe、route/fault、ownership失败及保护数据CPU不可访问。
- 102组MMIO实际指令验收继续通过；冻结RAW/CM3/队列、512组START、CP顺序及21种ZAP另行重跑，
  不将冻结模型冒充新生产验证或硬件结果。
- 实际重编内存/安全后端/GMU适配器/worker及BootProgress五个对象，完整重链；
  编译依赖为当前组装头，两个内存对象的有序STR仍无r31，ZAP对象原字节保持。
- 独立拆包核对正确Run36 header/shim/UEFI/DTB/signature，配置、ADT、trust、RAM Data和用户态组件与Run171相同。
  使用的参考源码/文档原字节与哈希保存在本轮analysis/reference及cp-tests.json，均为参考、不编译。

保持4GiB总RAM/1GiB RAM Data、cpus1/init208、物理写入OFF、六行HUD及原CPU显示/触控/panic。
构建过程未操作手机/ADB、刷写、重启或原始手机MMIO。发布时待实测；后续CP执行/短时存活通过如上，仍不宣称GPU渲染可用。
