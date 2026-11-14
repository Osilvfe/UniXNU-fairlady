# Run171：修复SMMU写指令的r31兼容隐患

2026-11-06。Run170已实测C=4328、S=319后仍900e，CPU现场映射和SID2转换门控通过。
尚无RAW ACK、CP idle、ZAP或fence，TX不是故障PC。不能再把这两项前置检查未验收当作当前缺口。

## 实测更新

18:18照片为alive4、`GPUX live s=26 TX=83 v=1300b83 B=2 C=4328 S=319`，
用户明确确认随后进入900e。修正r31写入兼容隐患未消除失败；没有RAW ACK或CP执行证明。
证据见`patches/run171/hardware-20261106-1818.json`。不要求重测；本版发布物和源码归档保持。
以下保留发布时配置和测试边界。

## 镜像与观察

`artifacts/current/run171/UniXNU-fairlady-run171-smmu-store-boot.img`

90,546,176字节，SHA256：
`c000317bcde21015c75aba9540e2fc2addddbd7f4986e68fccfecc9833c66041`。

只换boot，21H461根盘/unixnu分区不动，确认顶部RUN171。
不新增探针或HUD行，仍关注现有最后一行是否越过s26、是否出现GMUC/GPUF。
完整执行门槛仍是`s=30/0 cp=1 zap=1 fence=47505538`且alive继续增长；只有C/S通过不够。
如仍900e，最后完整HUD及现象即可，不需要重测Run170或采密文dump。

## 原厂依据与实际旧指令

固定厂商内核`fc30e54174d254ff7f33622a9278e4435f6718d2`的
`patches/run161/reference/arm-smmu.c`明确记录：部分Qualcomm hypervisor会拦截并模拟SMMU寄存器访问，
其中存在源寄存器为r31（XZR/WZR）的store处理错误。原厂用`QCOM_DUMMY_VAL=-1`避免TLBSYNC等操作编译成这种指令。
这是已公开的兼容风险，**不是已证明本板hypervisor仍有此缺陷，更不是已定位的900e崩溃PC**。

重新反汇编已发布Run170的真实Mach-O对象，普通与安全后端都存在：

- `GmuMemory.o`的`gmuTestTlbSync`：`str wzr, [x8, #0x618]`，随后`dsb sy`。
- `GpuSecureMemory.o`的domain附着：`str wzr, [x9, #0x618]`，随后`dsb sy`。
- 两个对象的TBU trigger清除：`str xzr, [x8, #0x448]`，随后`dsb sy`。

因此这不是从C++源码猜编译器行为；先前ECATS成功也不能证明所有被拦截的store对真实设备事务均无副作用。
不过它们都发生在首次RAW之前，Run170已经通过转换，**本轮不宣称这就解释了后续900e**。

## 改动范围

新增`patches/run171/GpuMmio.h`，使用`+r`读写通用寄存器约束执行原32/64位STR并保留原DSB SY。
零值必须先物化到普通寄存器，不能作为r31 store源。
普通`SmmuWindow`覆盖其32/64位写入和TBU写入口；安全后端的`secureWrite32/64`复用同一helper。
不把有语义的零改成-1，不改变写入地址、值、宽度、顺序或现有cache/TLB策略。

路由、CB/ASID、TTBR、SCTLR、权限、CSW/TSB窗口、SQE/PM4、HFI控制权、固件、频点、签名/PAS不变。
不盲接SID1/4/7，也不重复新增CPU/SID2验收。
同日联网核对myron/a8xx仍为`5bbeb3b8d049a637a595090319835a49e58a8b56`，
13T仍为`09dccc8a3b120516e0f5e9a374b9e1c85931b459`，未发现新的可直接替换实现。

## 验证与边界

- O0/O2/Os三档真实ARM64指令，102组新路径：零/非零、32/64位、高位地址、实际SmmuWindow及secure平台入口。
  Unicorn执行并检查每次唯一store的地址/值/宽度、源寄存器非r31和DSB；8组优化后的旧写法重现r31。
  这是模拟MMIO内存的指令验收，不是hypervisor/GPU仿真或硬件根因证明。
- 重跑64次冻结回归：包含33种安全后端、21种ZAP以及既有内存、512组START、RAW/CM3/队列、适配器及首错发布。
  与新指令实验分开记录，未把冻结模型冒充新生产状态机或实测。
- 实际重编`GmuMemory.o`、`GpuSecureMemory.o`、`GmuBoot.o`、`GpuStart.o`和`BootProgress.o`，完整重链。
  独立反汇编检查两个内存生产对象中紧邻DSB的所有STR，拒绝r31；编译依赖必须使用当前组装头。
- 独立拆包核对Run36 header/shim/UEFI/DTB/signature；配置、ADT、trust、RAM Data及用户态组件与Run170逐字节相同。
  ZAP对象保留原字节。构建前源码冻结、组装源码与复用对象哈希、boot报告和源码归档均保留。

保持4GiB总RAM/1GiB RAM Data、cpus1/init208、六行HUD、物理写入OFF及原CPU显示/触控/panic。
未操作手机/ADB、刷写、重启或原始手机MMIO。旧Run170发布物不覆盖。
发布时待实测；后续仍900e，见实测更新。仍缺真正首次SQE/CP的SID/VMID/XPU及动态执行证据，不宣称GPU渲染可用。
