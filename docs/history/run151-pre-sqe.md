# Run151：补齐 AP SQE 启动前置

## 实机补记（2026-11-05 12:16）

用户明确报告再次900e，照片IMG_20261105_121625.jpg仍为alive4、s25/W=3d02054/v1。
这不是已修复的证据，也不能证明store本身是故障PC；同phase读检查点可能未重绘。
没有首WPTR、CP或ZAP完成证明，见patches/run151/hardware-20261105-1216.json。
镜像和原源码归档不覆盖，不再建议无改动重复启动；后继见run152-sqe-handoff.md。

2026-11-05，Run150用户报告900e。照片 `2026-11-05-11-30-53-058.jpg` 显示
`GPUX live s=25 W=3d02054 v=1`、alive4、RUN150/21H461。
该点是CP_SQE_CNTL写前checkpoint，不是故障PC，不能证明该store就是崩溃指令。
没有首WPTR、CP或ZAP完成证据。本轮不再采集900e，不操作手机。

## 再次核对13T，而非只增加探针

成功旧链仍固定设备d414fff、Adreno740 c61a603；NativeAdrenoA830HwInit::configure
首先清零并严格回读GBIF_HALT和RBBM_GBIF_HALT，再做完整保护表与SQE启动。
本地保留了Gen8 GMU冷启动写入的GBIF_HALT=8，却遗漏AP CP启动前的清零。
这是明确的启动合同差异，不是已由PC证明的900e根因。

同时对照匹配SM8850的arm-smmu-qcom.c：GPU从CB0/CB1分配，其他设备从CB2起。
13T成功旧链使用真实CB0；我们此前只挑任意空闲GPU bank，主机旧行为可复现为CB19。
CB0约定与CP页表切换有关，不能用ECATS成功断言任意bank都满足硬件约定。
本轮要求真实、未路由且禁用的CB0；若CB0占用、属于stage2或已有SID0/掩码别名路由，
写任何寄存器前就拒绝，不伪报bank0、不接管活跃bank、不修改SID5。

已重新fetch参考主仓，当前为ba694e1；新增记录是完整ARM64/Metal内核构建通过，
没有新实机结论可直接解释本板900e，因此不混用新standalone与旧链的实测资格。
固定源码及hash见patches/run151/pre-sqe-source.json。

## 合并的源码修复

1. 取得OOB/GX/AHB租约后，先置aperture0，清零并回读两级GBIF halt，失败不进SQE。
2. GPU使用经过空闲/所有权检查的CB0和实际SID0，SCM aperture也使用该实际bank。
   GMU仍保持原SID5/bank；SID1是本板LPAC，继续不连接。
3. 完整初始化64个全局保护槽：保留原Gen8.2.1全部54条有效span，10个未定义槽清零。
   每槽回读验证；没有换成A830保护值，profile从197行增为207行。
4. NativeAdrenoRing attach之前检查RPTR/WPTR都是0，不用写WPTR=0掩盖遗留指针。
   SQE启动前回读ring base/control、BR/BV RPTR地址及指针，失败不写CP_SQE_CNTL。

未改gen80200固件、GPU VA与native32 TSB、签名PAS13/ZAP顺序；不写TRUST_CNTL绕过安全。
AP四ACK及真实timestamp/独立47505538仍保留，不回退HWSCHED RAW，不增加HUD行或高频日志。

## 验证与边界

实际生产configureGpu由ASan/UBSan夹具执行：旧函数返回成功后仍保留halt8/1，
新函数清零并回读；模拟写丢失或未清保护槽会被拒绝。
生成表对照Run150，54条有效保护值及其余寄存器保持原样，仅补10个零槽。
CB0测试覆盖真实页表/ECATS、保留SID5，以及占用/路由/别名/stage2的写前拒绝；
旧通用选择CB19保留作反例。实际NativeAdrenoRing覆盖遗留指针、配置回读异常和错误bank，
均在SQE启动前拒绝；原AP四ACK/队列环绕、fence/掉电/超时隔离及完整主机回归保留。

内核编译/预链接/封装通过；继续最终源内核和预链接early-alignment、UEFI/FAT回读及源码归档。
这些是本地验证，不代表900e已解决。根因、实际CP执行、ZAP完成和系统GPU渲染仍待实机。

## 镜像与观察

`artifacts/current/run151/UniXNU-fairlady-run151-pre-sqe-boot.img`

90,529,792字节；SHA256 `bec3f70024ab79b87581f4e6d6a67cc218ab8efa965cecc1695bd6395ab9c046`。
只换boot；21H461根盘、正确Run36 UEFI/shim/DTB、4GiB/1GiB RAM Data、cpus=1、
208项var、物理盘写入OFF、CPU显示/触控/panic及五项资格false不变。

- `s21/101 m=1/3`：CB0未满足可用条件；`m=1/19`：SID0已有路由/别名，未强行接管。
- `s24/105 at=... v=...`：两级halt或保护表回读未通过；应保留该行完整地址/值。
- `s25/106`：空ring指针或寄存器映像未通过；仍未交付CP命令。
- 最终目标不变：`s30/0 cb=0 cp=1 zap=1 fence=47505538`；只证明GPU执行，不是GPU合成。
- 若仍900e，只保留最后完整六行即可；不要求反复启动旧版或重新导出密文dump。
