# Run156：区分 SQE 启用与首包提交

## 最新实测

17:20照片为alive4、`GPUX live s=32 W=3d02054 v=1 B=2`，用户明确确认900e。
本版没有提交非0 WPTR或CP_INIT，也未进入ZAP，因此它们不是本次复现所必需的触发步骤。
没有SQE-RET/HOLD，仍不能证明store返回或定位故障PC，也不能直接断言是微码取指失败。
下一轮以SQE HALT=3作同地址暂停对照，保留其余前置，不把0误当作关闭。
证据见 `patches/run156/hardware-20261105-1720.json`。原镜像与源码归档不改，下文保留发布说明。

2026-11-05。Run155最后为alive4、`GPUX live s=26 W=3d02054 v=1 B=2`，用户确认900e。
AP CNOC/DDR两组请求及清理已完成，补底票未消除故障；仍未取得NOTIFY、CP或ZAP完成证据。
因此本轮不再调整上下文、地址、固件或安全参数，只做可区分的执行隔离。

## 依据与唯一执行变化

匹配厂商 d447f713 的 `adreno_gen8.c:gen8_rb_start()` 先初始化空ring，再启用SQE，之后才发送CP_INIT。
13T成功GPU链 c61a603 的 `NativeAdrenoA830HwInit::configure()` 也先启用SQE，设备代码随后才执行cp.run。
它们支持把“启用SQE”和“提交CP包”拆开审查，但不等于已证明A840v2的AP接管合同完整。

本轮保留Run155的所有前置步骤：AP底票、HFI四ACK/BW1、真实页表/IOVA/CB0/SID0/SID5、
固件、CP aperture、OOB、寄存器/保护表、空ring准备及TSB/签名安全策略。
原 `gpuExecSequence` 在ring准备后增加静态观察回调；生产调用固定使用此回调并直接返回，
不落入原CP_INIT/首次timestamp路径。原完整路径仍作为主机回归代码保留，不在本版执行。

新增 `GpuSqeObserve.h` 的步骤：

1. 要求AP ring已准备、没有pending/已启动/RAW事务、OOB/GX许可有效、页表冻结且CB0已附着。
2. 启用前读取真实RPTR/WPTR，要求两者和memptrs三个状态字均为0。
   HUD的wp来自此次读数；前置失败、尚未读取时为ffffffff，不以硬编码0冒充读回。
3. 记写前点，设置pending隔离，写SQE_CNTL=1并执行barrier；返回后才记录 `SQE-RET`。
4. 不发布CP包，不写非0 WPTR；只用AO/SMMU健康状态观察200ms。
   pending后不读GX/SQE/RPTR/WPTR寄存器，时间不推进或超过循环预算则失败。
5. 完成时返回专用112/HOLD，不标记CP/哨兵成功，不继续ZAP、unsecure或MEM_WRITE。
   持有OOB、AP票及映射/backing；不尝试不安全的回收/重启，不把CM3复位当GPU静止证明。

`SQE-RET`只证明CPU越过该store及barrier，不证明GPU已取指。
最后一次绘制仍不是故障PC，未显示RET也不能单独定位失败指令。

## 本地验证

- ASan/UBSan执行实际观察回调与生产序列的交接，确保退出早于任何CP_INIT、非0 WPTR、ZAP或哨兵。
- 覆盖正确空ring、前置失败、未准备/已有事务、失去许可、断开context、非0指针/完成页、
  pending故障、停滞时钟和有界HOLD；直接编译实际HUD格式，检查单行及小buffer截断。
- 除 `GpuStart.cpp`、`GmuBoot.cpp`、`GpuExecSeq.h` 和新增观察头之外，
  既有运行源码逐文件对照Run155不变；总线回归及原AP完整路径模型继续保留。
- 发布检查包括源码构建/预链接、完整主机回归、early-alignment、Run36 UEFI/FAT/根盘/ADT、
  参考/安全审查、catalog和源码归档。主机模型不能证明真实GPU取指或NoC/XPU权限。

## 镜像与观察

`artifacts/current/run156/UniXNU-fairlady-run156-sqe-isolate-boot.img`

90,533,888字节；SHA256：
`b7d3deab59fb17fa74818f79d68c8ed5074d490f41114ccab5167eb7092473eb`。

只换boot；正确Run36 UEFI/shim/DTB、21H461根盘、4GiB/1GiB RAM Data、cpus=1、init208、
物理写入OFF、CPU显示/触控/panic及六行HUD不变。未操作手机，旧镜像/源码归档不改。

| 最后状态 | 能说明什么 |
| --- | --- |
| `GPUQ HOLD s=32/112 ret=1 wp=0 B=2 ... cp=0`，alive继续增长 | 空ring SQE观察窗口通过；本轮有意不提交首包，不是GPU成功 |
| `GPUX live s=32 SQE-RET=...` 后900e | 本轮没有首包提交，故障不需要本机非0 WPTR/CP_INIT路径即可触发；仍不等于定位故障PC |
| `GPUX live s=32 W=3d02054 ...` 后900e | 同样未提交首包，但store是否返回仍未知；不能继续猜具体故障指令 |
| `GPUQ FAIL s=32/113 ...` | SQE前置被拒绝；wp=ffffffff表示未取得读数，并非真实指针 |
| `GPUQ FAIL s=32/114 ...` | 观察期健康检查失败，保留ret/fs/rst等字段；不是正常HOLD |
| `GPUQ FAIL s=32/115 ...` | 时间源/观察预算未通过，不能称为健康观察完成 |

本版不会产生GPU帧，也不应期待s30/cp1。请只反馈最后完整六行、alive是否推进、是否900e；
若HOLD稳定，等约20秒补一张即可，不必长等Hello、重测旧版或采集密文dump。
HOLD稳定也只排除本次空ring条件下的复现，不能排除首包触发的取指/权限或时序问题。
报告与源码归档在 `out/current/run156/analysis/`，仅本轮未发布初稿保存在该目录的drafts中，不是测试入口。
