# Run153：GPU 页表几何与故障策略

## 实机补记（13:05）

最新照片仍为alive4、s26/W=3d02054/v1；用户反馈“仍然”后进一步确认再次进入900e。
没有NOTIFY或CP完成证据，也不能据此认定SQE store就是故障PC。
见patches/run153/hardware-20261105-1305.json；原发布物不改，不建议原样重复启动。
下一候选见run154-bootstrap-va.md。

2026-11-05。Run152最后照片2026-11-05-12-42-36-173.jpg显示alive4、4096/4096M、
`GPUX live s=26 W=3d02054 v=1`。用户报告崩溃并提醒最后显示点未必是故障位置；
本条没有再次明确900e，记录不擅自补充USB模式。照片hash见patches/run152/hardware-20261105-1242.json。

## 现场边界

s26而不是Run151的s25，来自Run152把SQE启动移到首次doorbell；不是凭阶段号认定硬件推进。
按源码，只能推断CP_INIT及其timestamp已经发布到ring；没有NOTIFY、CP/ZAP完成证据。
即使两次store已经返回，后续重绘未完成也可能留下此图，不能由此锁定SQE store。
本轮继续对照原厂和13T的内存与故障合同，不重复采集密文dump，不操作手机。

## 两处具体差异

### GPU 不能未经选择就沿用 GMU 的 IAS

之前所有GPU页表及CB0都固定32位输入。13T成功旧链c61a603中，GpuContext按IDR2.UBS
计算input_bits，再用于页表/上下文；GMU才保持32位。厂商arm-smmu.c的AArch64 stage1
也使用由UBS得到的smmu->va_size。32位页表的ECATS通过只能证明那一组转换，
不能证明其几何与CP取指/页表上下文合同一致；差异不是已经证实的900e根因。

Run153读取真实IDR2.UBS，从32/36/40/42/44/48选择GPU IAS；没有硬编码48。
HFI分配提交、最终GPU页表重建和CB0激活共用这一选择，激活前再次核对IDR2。
UBS无效/不支持4K时受控拒绝，页数预算不扩大，页表冻结后不再修改。
生产GPU IOVA仍从0x80000000起、输出PA仍36位；这里只改变页表几何，不增加映射范围内的页面。
GMU/SID5的32位输入和已通过的翻译/权限路径不改，也不添加13T的SID1路由。

### 无 stall 不等于后续事务可以继续

之前GPU使用CFCFG=0、HUPCF=0，缺少故障后独立处理后续事务的位。
13T成功SmmuContext显式continue_after_fault=1；匹配KGSL的非GPUHALT策略分支
同样为CFCFG=0/HUPCF=1。Android的GPUHALT/有ISR恢复分支可能采用别的策略，
不能把泛型qcom回调或某条KGSL分支说成所有原厂默认配置。

本轮仅给GPU SID0上下文启用HUPCF，继续使用终止出错事务而非stall；
CFRE(bit5)错误报告仍开，CFIE(bit6)中断投递仍关，FSR/FAR及原错误轮询保留。
HUPCF不把失败访问翻译成成功、不映射缺页、不清除错误；读回未锁存时先于SID0路由拒绝。
这修复了可把首个访问故障放大成后续事务阻塞的策略风险，但不能证明硬件已不会900e。

## 未盲目套用的配置

实际DT的SID0和SID5均要求ACTLR=0x32b，13T板级准备也设置0x32b，本轮保留。
不因通用mainline表出现0x303就修改它。真实CB0/路由所有权、两级halt、64保护槽、
原Gen8.2.1配置、native32 TSB窗口、签名PAS13/ZAP及独立GPU写回标准不变。
继续保留Run152的首SQE/WPTR连续写、fence前禁止GX诊断、RBBM IRQ关闭、签名ZAP后GMEM保护。
没有新增HUD行或高频日志，没有引入二进制patch、TRUST_CNTL绕过或假secure后端。

## 本地验证

- ASan/UBSan执行实际GPU service页表构建、SMMU上下文编码与CB0/ECATS模型。
- 覆盖全部六种UBS、L0/L1根、低32位及>4GiB测试IOVA、RO可执行微码和特权RW/NX数据。
  >4GiB只在测试夹具中映射，不是生产增加了映射。
- 检查HUPCF/CFRE置位、stall/IRQ关闭；模拟HUPCF写丢失，在路由前拒绝并禁用本次CB。
- 保留SID5及CB占用/别名/权限/超时等完整旧回归，验证生产提交、重建、激活都使用同一IAS。
- 原厂/13T源码固定hash、DT ACTLR、完整源码编译/预链接、源内核和预链接early-alignment、
  Run36 UEFI/FAT/根盘配置回读、catalog及源码快照均作为发布检查。

报告在out/current/run153/analysis；source-snapshot.tar.gz包含本轮源、探针、测试与证据记录。
本地验证不等于实机CP执行、ZAP完成或GPU加速。普通CP DMA的VMID/XPU权限、真实首个故障，
以及Gen8.2.1 AP路径的完整硬件合同仍未全部排除；ECATS不能为其背书。

## 镜像与测试

`artifacts/current/run153/UniXNU-fairlady-run153-gpu-context-boot.img`

90,533,888字节；SHA256 `483872accd7c171a5b0a3ab1d9d2b34f4635a97f19ce72a68e3576c48a3728cc`。
只换boot，同一21H461根盘、正确Run36 UEFI/shim/DTB、4GiB/1GiB RAM Data、cpus=1、
208项var、物理盘写入OFF、CPU显示/触控/panic、六行HUD和五项资格false不变。

关注s26是否出现NOTIFY=3d0201c、随后BUSY/IDLE，以及有界失败的具体s21/101或s26/107。
成功仍须s30/0、cb0、cp1、zap1、fence47505538；不是GPU合成或GPU绘制的Hello。
若再次崩溃，只需最后完整六行，不要求继续盲等或重测Run150–152，也不再要求密文dump。
