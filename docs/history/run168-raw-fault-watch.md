# Run168：RAW有序通知、首故障采样与未排空DMA隔离

## 前驱实测

Run167仍进入900e。13:53照片alive=4，末行仍为
`GPUX live s=26 W=3d7e650 v=1 B=2`，用户明确确认结果。
照片SHA256已重新读取，记录在`patches/run167/hardware-20261106-1353.json`。
TTBR1全局布局修正未消除失败；没有RAW ACK、CP idle、PAS或GPU fence证据。
W仍是doorbell写前绘制点，不是故障PC，也不能证明store/DSB返回。

本版停止继续猜测页表宽度/地址作为唯一根因，转而修正三个实际软件盲区。
这些改变有原厂发布/等待合同依据，但**尚未证明就是900e根因或已消除故障**。

## 原厂依据与改动

固定SM8850 graphics版本：`d447f713d6403f707a2910383495f4ada98cfa4d`。
本轮经7890代理补取同一版本的`kgsl_regmap.c`，原字节保存在
`patches/run168/reference/kgsl_regmap.c`，SHA256：
`271a4dbd3136123ef576e817f9900a380ca7fccc1a1b2f0aded61d198021c5b4`。
没有更新或重置兄弟仓库；未将参考源码链接入XNU。

### 1. 通知不是全局完成屏障

原厂`gen8_hfi_queue_write`先发布包与write_index，`gen8_hfi_cmdq_write`在doorbell前执行`wmb()`；
`gmu_core_regwrite`进入`kgsl_regmap_write`，使用`wmb()`加`writel_relaxed()`或`writel()`，
没有在doorbell后执行本地旧代码中的全局`DSB SY`。

本版保持HFI arena原来的uncached属性，但生产/消费屏障使用`DMB OSH`。
仅pending RAW的HFI doorbell使用`DMB OSHST → volatile store → DMB OSH`，
不会立即以全局完成屏障等待该通知；其他设备控制、页表cache发布、SCM/PAS屏障不变。
移除过强屏障是对发布合同的修正，不等于已经测出是哪条DSB阻塞，也不保证设备总线永不挂起。

RAW阶段的寄存器、PUBLISH、NOTIFY、ACK、BUSY检查点只更新既有状态，不在关键路径同步重绘 framebuffer；
阶段边界、IDLE及最终失败仍可显示，后台HUD仍在原六行内刷新。
因此新NOTIFY只表示CPU已发出store并执行排序屏障，**不再表示DSB完成，更不是GMU收到、ACK或CP执行证明**。

### 2. 等RAW时立即采样实际GPU/secure/GMU上下文

提交前只读核对SID0/2/5的实际SMR/S2CR、bank几何、启用状态和本方ASID，
并与已经建立的GPU/GMU context一致性核验；不使用固定CB2猜测secure上下文，不接管SID1。
掩码/重复/外来路由、错误ASID、上下文混用或几何越界均拒绝进入RAW。

实际`gmuBootTransfer`新增可选observer：发包前、每次等待循环先检查，idle入口也检查。
只读相应FSR和全局GFSR；首次异常才读取FSYNR、CBFRSYNRA/SID及稳定的FAR高低字。
首份记录锁存，不被后来的清零或其他错误覆盖；FORMAT-only的`0x400`继续视为非fault。
这使CPU不必等RAW超时/idle失败才检查GPU页表异常；不保证能捕获短于轮询窗口或绕过SMMU的XPU/TZ fatal。

**没有改变CFCFG/HUPCF或stall/terminate策略**，不注入页表故障，不清FSR，不写RESUME，不改变权限。
GPUF的HOLD仅在实际FSR.SS置位时使用，不是本版主动把GPU设置成stall模式。

### 3. 不在未排空RAW后贸然复位CM3

旧失败路径虽然跳过pending时的GX读回，却仍直接写CM3 reset。
RAW未确认idle意味着CP/GMU可能仍有在途DMA，不能把“写了reset”当作安全排空。
本版pending RAW失败只保留现场、撤销本地GX访问许可并退出工作线程；不再读GX、不写CM3 reset、
不清故障、不重试、不释放或复用相关内存。非pending的原有失败处理保持。

这不是GPU自动恢复实现。若硬件本身继续触发fatal，仍可能900e；本地模型无法排除这一点。

## 保持不变

Run167的TTBR1全局布局/真实空TTBR0、三级IAS限制、GMU32、SID/ASID、全部PTE权限和缓存属性不变。
secure CSW/TSB/319页CP_PIXEL归属、固件、频率、206项profile、CP包与签名ZAP/PAS流程不变。
只追加报告尾部字段，所有旧字段偏移经编译断言核验；重编GmuMemory/GmuBoot/GpuStart/BootProgress并完整重链。
GpuSecureMemory和GpuZap对象与Run167逐字节一致。
正确Run36 UEFI/shim/DTB/signature、21H461根盘、4GiB RAM/1GiB RAM Data、init208/cpus1、物理写入OFF和六行HUD保持。

## 本地验收

- 新ASan/UBSan测试执行实际只读probe：SID0/2/5、首错锁存、FORMAT-only、不可读、全局fault、FAR撕裂和路由/几何拒绝。
- 实际transfer模板覆盖发包前阻止通知、通知后先于ACK解析、持续等待中提前退出，以及健康ACK正常返回。
- 重编实际适配器方法，保留206项profile/TSB/租约/窗口负例；验证release notify、真实secure bank故障采样和pending失败零MMIO/零reset。
- 抽取生产通知/fence代码，独立ARM64编译确认生成DMB和store而无DSB；不是只用字符串代替编译验证。
- 原内存模型、重新编译512组安全START、高位CP/PM4十阶段、21组secure和21组ZAP/PAS回归通过。
  内存/secure/ZAP未改的冻结回归不冒称为新硬件执行证据。
- 真实XNU编译、完整重链、归档成员替换和正确Run36独立拆包通过；不提升GPU执行或渲染资格。

本轮没有操作ADB、刷写、重启、读取原始手机MMIO或采集900e密文dump。
旧Run167 boot/1522文件源码归档保持不变，证据、报告和本版源码另存。

## 镜像与观察

`artifacts/current/run168/UniXNU-fairlady-run168-raw-fault-watch-boot.img`

90,546,176字节；SHA256：
`6984554323d24bd36bc204f4cce0540264967196d49a2f9d40b10d8b2bfd76f6`。

只换boot，当前21H461根盘/unixnu分区不动，先确认顶部RUN168。

- 若出现`GPUF FAULT/HOLD cb=... fs=... va=... sy=... sid=... gf=... fv=...`，拍完整末行；
  cb是真实bank，sid来自故障综合寄存器，fv=1才表示FAR高低字稳定。
- `GPUF READ`表示监测寄存器不可读/监测前置不可用，不等于真实页表fault；`GPUF GLOBAL`表示全局GFSR非零，不能把默认va=0当故障地址。
- 若是`GPUX ... rst=ffffffff pend=1`，表示pending失败时有意未再读/写reset，**不是读到了全1的reset寄存器**。
- 若继续推进，完整目标仍为`s=30/0 cp=1 zap=1 fence=47505538`和alive增长；NOTIFY/ACK本身不算完成。
- 若仍900e，只需最后完整六行及现象；可能停在TX/阶段标记而非旧W，不把最后屏幕当故障PC，不要求采密文dump。
