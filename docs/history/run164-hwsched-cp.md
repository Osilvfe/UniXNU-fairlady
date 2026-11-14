# Run164：恢复厂商HWSCHED CP与真实写回

2026-11-06。前置Run163实机：`HFI READY s=12/0 ack=7 aq=1 sec=1 mem=10 rq=10 rst=0`，
照片alive0x26（38秒），真实保护CSW回复与完整START通过。一个时刻不是持续计时趋势，也不证明secure DMA或CP执行。
证据在`patches/run163/hardware-20261105-2347.json`，旧发布boot/907文件源码归档不覆盖。

09:54实机更新：最后alive4、`GPUX live s=26 W=3d7e650 v=1 B=2`，用户确认进入900e。
没有NOTIFY/写返回、RAW ACK、CP idle、ZAP或fence证据；不把该检查点当故障PC。
证据见`patches/run164/hardware-20261106-0954.json`。原boot与1043文件归档不覆盖，不建议重复此版。
[Run165](run165-trusted-csw.md)已定位并修复CSW地址与本版TSB窗口不匹配的具体源码合同错误，但没有证明它就是900e唯一根因。

## 厂商路径与旧诊断隔离

固定graphics版本`d447f713d6403f707a2910383495f4ada98cfa4d`的
`gen8_hwsched_gpu_boot`配置微码基址后通过HFI RAW命令执行CP初始化；
`gen8_hwsched_init_ucode_regs`不含CPU直接写SQE_CNTL。
旧AP路径的SQE写1/2/3及HALT/OBS诊断不能直接接回这条路径。

本轮恢复完整CP执行序列，不再调用gpuSqeObserve，不运行AP ring或AP doorbell。
生产GmuBoot.cpp中不含0x815，startGpuQueue只验收HWSCHED/真实保护资源/自有映射，不写控制寄存器。
保留SQE/AQE真实自有只读可执行映射、全206项Gen8.2配置、真实SID0/CB0和厂商权限。
须同时满足HWSCHED、七ACK、AQE、secureReady和唯一CSW绑定才进入CP；SID1/2/5不接管。

顺序：自有微码/指令ECATS → CB0映射 → aperture → 受限投票/OOB/GX租约 → 配置/微码基址 →
HFI RAW CP_INIT成功ACK且GMU忙位清除 → 签名ZAP/PAS13 → RAW切换非安全模式 → GMEM保护 →
GPU写回自有fence页`0x47505538`，最后检查CP状态和真实fault。
不能把ACK本身当作设备写回；无签名认证不发送切换或fence，不直接写TRUST_CNTL。
LPAC/额外stream仍不盲开，UI渲染器/呈现并未接入。

## 更正PAS元数据判断

此前Run162/163文档把SHM bridge要求推广到ZAP，判断错误。
固定kernel版本`fc30e54174d254ff7f33622a9278e4435f6718d2`的
`qcom_scm_pas_init_image`明确说明：PIL/PAS由hypervisor临时建立保护，客户端不得主动注册bridge；
如果传入已经属于SHM bridge的buffer，该调用将失败。
原字节来源：`patches/run160/reference/qcom_scm.c`，Run161来源清单的哈希已再次核对。

因此不把ZAP元数据塞进assign_mem已注册参数池，也不新增SHM bridge create或hyp_assign。
保留/强化独立IOKit连续4KiB页、36位PA/实际连续长度/host对齐/保留区重叠检查；
明确使用kIOMapInhibitCache，已核对实际XNU IOBufferMemoryDescriptor会将该cache选项传给映射。
非缓存页只用已有volatile32清零/复制和DSB，不执行DC ZVA或dc cvac。
元数据完整复制并发布后才调用PAS，不在INIT_IMAGE后再触碰元数据；只在mem_setup成功后写入自有ZAP保留区。

PAS调用复用已测的SCM64有界busy/中断续调合同，保留x6 cookie，不把WAITQ/pending当成功。
描述符、映射及元数据有界常驻，整次认证只尝试一次，失败/未完成不free、不复用、不重启认证。
这不是宣称固件单次SMC有主机超时保护，也不保证不会900e。

此前错误注册建议未进入Run162/163运行路径，因为那两版根本不调用PAS。
本轮本地实现中曾考虑注册，但在核对厂商例外后删除，未构建或发布过含该注册方案的镜像。

## HUD与验收

保持六行，不加滚屏。GPU执行期间checkpoint优先，完成/失败时GPUX/GMUF优先，避免旧HFI READY遮住新阶段。
删除旧GPUQ OBS/HALT输出；健康轮询改为100ms，减少CPU显示负担。

- 复用且核对Run163冻结真实安全后端，重跑21组生产模型和512组完整安全START，不覆盖旧报告。
- 21组直接包含新生产GpuZap.cpp的ASan/UBSan测试，仅替换IOKit/硬件边界。
  覆盖分配/prepare/短段/物理与host对齐/36位上限/重叠/映射/安全上下文丢失、PAS不可用、pending、
  INIT/mem_setup/auth失败、busy恢复/耗尽、中断恢复/耗尽、损坏ELF与重复调用；严禁模型中出现bridge/assign调用。
- 实际签名12088字节Gen80200 ZAP的所有截短输入、metadata/payload布局、PAS13 ABI和续调回归。
- CP十个阶段失败、PM4 parity、拒绝非自有fence，生产适配器206项写入、OOB/GX失效隔离、RAW发布/doorbell/ACK顺序回归。
- 六种UBS几何下真实CB0页表/指令ECATS模型额外验证SID2/CB2路由/ACTLR不被覆盖，同时保留SID5。
- 实际XNU SDK重编BootProgress/GpuStart/GmuBoot/GpuZap，复用Run163真实保护后端对象并完整重链接。
- 独立拆包核对正确Run36 header/shim/UEFI/DTB/signature及与Run163相同的配置、ADT、trust、RAM Data、用户态组件。

以上本地验证已通过，后续实机进入900e，尚无CP或ZAP成功证据；主机模型返回0不等于GPU执行成功。
报告在`out/current/run164/analysis/`，源码快照在同目录`source-snapshot.tar.gz`。
本轮没有通过ADB操作、刷写、重启手机或采集dump。

## 镜像与观察

`artifacts/current/run164/UniXNU-fairlady-run164-hwsched-cp-boot.img`

90,542,080字节；SHA256 `e726e125de8f8dcf4fe8b62ad81604b294c8ea679beccee5b39d323e08b3c77a`。
只换boot，21H461根盘和unixnu分区保持；4GiB RAM/1GiB RAM Data/init208/cpus1/物理写入OFF不变。

真正完成应为`GPUX s=30/0 cb=0 hw=T/T cp=1 zap=1 fence=47505538`，随后确认alive继续增长。
只有s=30、cp=1、zap=1及精确fence共同成立才算本轮目标；HFI READY、ACK增加或`s=0/0 cp=0`都不是CP成功。
此版本即使写回成功也不代表Hello动画已经GPU加速，仍需用户态渲染及呈现端到端验收。

若失败，拍完整GPUX/GMUF末行并说明之后是继续计时还是900e；无需密集拍照或采密文dump。
最后显示的checkpoint不是故障PC，不能据此断言某次寄存器写一定完成或就是崩溃点。
阶段20=准备，21=映射/aperture，22=投票，23=OOB/GX，24=配置，25=微码基址，26=RAW CP_INIT，
27=ZAP，28=切换/GMEM保护，29=真实写回，30=本轮完成，31=后续健康失败。
ZAP子结果120=输入，121=不可用，122=INIT_IMAGE，123=mem_setup，125=auth，
126=元数据/上下文门槛，127=发布，128=独立准备失败，129=重复尝试拒绝。
