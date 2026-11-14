# Run160：零读回不是 HALT 成功，也不再直接当作硬件失败

2026-11-05。Run159照片最后为alive8、
`GPUQ FAIL 35/116 ret=1 ctl=0/0 wp=0 B=2 n=0 fs=400`。
用户确认此后继续计时，没有报告900e。
证据：`patches/run159/hardware-20261105-1953.json`。

## 修正上一轮解释

- ret=1表明CPU store2及barrier返回；ctl=0/0表明同寄存器读取也返回，
  但没有获得HALT位置位的读回。不能继续称之为“已暂停”。
- 116是本地“低两位必须为2”的检查主动拒绝；n=0说明没有进入1秒观察。
  固定厂商启动和Linux恢复代码没有为本板提供这个读回合同，
  13T的A830写1读回检查也不等于A840v2写2必须读2。
- 该失败路径随后在captureGpu里复位GMU。因此“此后继续计时”不能证明写2后、
  GMU持续运行时仍稳定，更不代表CP工作。
- fs=0x400只有SMMU FSR.FORMAT位，不是翻译/权限fault。
  真实fault掩码仍为0xc00001fe；不清除或掩盖任何真实fault位。
- Run158的正常停止fs字段之前未经快照采样，默认0不能视作原始FSR读数；
  正常健康检查通过与报告字段确实采样是两件事。

## 本轮受限更改

仍只写SQE控制2一次，不请求1/3/0，不提交CP_INIT/非0 WPTR、不进入ZAP。
重新核验许可后只读回同一个控制寄存器：

1. 精确读回0：保留为“未确认控制状态”，进入既有1秒AO/SMMU观察，
   完成后独立返回117/NotReady，显示OBS2；不是HALT通过或执行成功。
2. 非0且低两位为2：维持112/HALT2，但仍不证明quiescence。
3. 全1、低位错误或失去许可：保留116拒绝；健康故障114、时钟失败115仍复位/隔离。

正常观察结束新增只读snapshotGpu：取真实GPU CB0 FSR/FAR及GMU reset，
有真实fault或reset非0则失败114；否则不复位GMU、不读GX、不改变stream或资源。
所以OBS2将显示实际fs=400或其他原始值，而非默认0。
除观察头、GmuBoot的只读快照/117返回映射和HUD外，生产运行源码与Run159一致。
固件、页表、HFI、总线底票、保护表、TSB、PAS13及OOB隔离均不改变。

这解决的是未经证实读回假设造成的提前拒绝，**不是SQE启动900e的根因修复**。
不因0读回而自动请求启用、不把117映射为kIOReturnSuccess，不释放或重用backing。
下一步仍需匹配A840v2的有效控制/启动合同证据，不能只靠换控制常数推进到CP。

## 参考核查与本地验证

本次直接核对已有固定厂商adreno.c的adreno_get_firmware：
分配fw->size-4、GPUREADONLY/UCODE并复制data+4，与现有本机微码载入一致；
kgsl_iommu.c为UCODE去掉NOEXEC，与本机RO/EXEC映射一致，未发现需要再改头部或权限的依据。
首次尝试独立adreno_firmware.c返回404，不把失败请求当成新的上游实现。
myron/13T成功链参考不变，A840v2 AP路线仍未实测完成。

- ASan/UBSan同时编译旧Run159实际观察器与新观察器，旧版精确复现
  FAIL35/116、ctl0/0、n0、fs400及GMU复位；新版同输入为OBS2/117、1秒轮询、
  实际FORMAT快照且不复位。
- 使用实际生产snapshotGpu方法及HUD，覆盖读回2/保留位、1/3/全1拒绝、
  真实FSR0x408、快照时GMU reset、失去许可、17/900ms故障及冻结时钟。
- 完整主机回归、源码重编译/预链接、early-alignment、硬件/参考审查、
  Run36 UEFI/shim/DTB/FAT/ADT/21H461配对、catalog与源码归档校验；
  本地通过不表示GPU硬件资格。

## 产物与观察

`artifacts/current/run160/UniXNU-fairlady-run160-sqe-readback-boot.img`

90,533,888字节；SHA256：
`c382b942359cfbccd8680eab3a4e373c2971f718b78bf3860cb457ecb56e6ca0`。

只换boot，正确Run36链、21H461根盘、4GiB内存/1GiB RAM Data、
cpus=1、init208、物理写入OFF及CPU显示/触控/panic不变，仍六行HUD。
未操作手机，不采集密文dump；原镜像/归档保留。

预期`GPUQ OBS2 36/117 ret=1 ctl=0/0 wp=0 B=2 n=... fs=400`，
n应大于0，OBS2成立同时要求真实快照reset=0。
若稳定约20秒后看alive；如果出现FAIL或900e，只补最后完整六行及现象。
不必等待GPU帧/Hello。报告和源码归档位于`out/current/run160/analysis/`。

## 后续实测及原厂对照

2026-11-05 20:29照片alive9、`GPUQ OBS2 36/117 ret=1 ctl=0/0 wp=0 B=2 n=582 fs=400`。
已完成1秒观察与真实reset0快照；不证明HALT、CP或更长时间存活，未补后续精确alive。
证据为`patches/run160/hardware-20261105-2029.json`。
用户随后连接原厂Android并确认root/su，已完成[只读采集与路线复核](../stock-gpu-reference.md)。
222MHz在原厂频表内，不能据当前191MHz改频；实际LPAC/抢占/GMU_AB/LLCC为1，但因果未证实。
不再生成仅改诊断的新boot；原Run160镜像及发布时614文件源码归档保持不变。
