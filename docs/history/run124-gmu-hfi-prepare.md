# Run124：Gen8启动内存前置与常驻SID5

更新：2026-11-03。

## 实机基础

`patches/run123/hardware-20261103-1153.json` 已确认 `GMUM E=3 n=7 pg=142 cb=20 hw=142/142 off=1`。
这证明固件DDR复制/native4K页表/QTB500转换及清理，不证明真实GMU执行或HFI通信。

## 上游核对

15T匹配源码：OnePlusOSS/android_kernel_modules_and_devicetree_oneplus_sm8850，
`oneplus/sm8850_b_16.0_oneplus_15t@d447f713d6403f707a2910383495f4ada98cfa4d`。
新取得的adreno_hfi.h、kgsl_gmu_core.h和adreno_gen8_hfi.c均固定哈希，最后一个与已保存的Gen8厂商文件逐字节相同。
见 `patches/run124/hfi-source.json`；原文仅作参考，不编译进内核。

已检查UniXNU/AdrenoFirmware@20ad3d7aca14bd46aecab6335c780f5413fa054b。
AdrenoHfiStartup.h明确排除A8xx；现有transport要求table size168、页对齐queue与统一priority10，不能拿来初始化Gen8布局。
本轮采用匹配版本的wire契约，未把A6xx/A7xx启动器直接套在A840。

## 实现

- 在固件7段142页之后增加64KiB log和16KiB HFI：9段、162页。
- log IOVA=0x60004000，HFI IOVA=0x60014000；与固件预留段不重叠，CPU地址/物理页由真实owned分配提供。
- HFI表含17个预留queue header、仅3个活动queue；table=210 words、header=6 words、queue header=12 words。
  数据起点align16(840)=848字节；每queue4096字节，优先级10/10/40，读写索引及未用头全部清零。
- 在cache发布后用QTB500逐页核对全部162页，任何错仍回滚；成功才保留已验证的自有context和精确SID5路由。
  原TBU输入/fence/trigger仍恢复并回读；保留时再次确认route与bank匹配、context启用且无fault。
  路由被更改或恢复不确定则不声称附着，回滚原路由并关闭context，保留所有buffer。
- 仅在CM3 reset=1时写HFI_QTBL_ADDR/INFO与GENERAL_8日志指针，确认回读并再次确认reset。
  使用GPU word索引转换到GMU窗口相对字节偏移：0x47614/0x47610/0x47720；有静态边界检查。
- 不释放CM3复位、不写HFI_CTRL_INIT、不发送命令或伪造ACK，不启用GPU渲染。

本轮成功后context故意不关闭，不能再把off=1作为成功条件；所有相关内存和MMIO映射一直保留。
若HFI指针发布失败，已保留的SID5/context和内存不会被释放，CM3不由本代码启动。
错误18=不支持常驻路由的接口，19=reset不为1，20=HFI/log寄存器回读不符。

## HUD与验收

```text
GMUM E=3 n=9 pg=162 cb=<bank> hw=162/162 sid=5 on=1
GMUH q=3 tbl=60014000 log=60004000 cfg=1 reset=1
```

on=1只指映射启用；q=3只指表已准备。cfg=1/reset=1才证明指针回读且CM3仍停止。
保持六行；附着后第六行改为GMUH，撤掉已完成的常驻TCM版本输出。
失败拍完整GMUM/GMUH；cfg=0意味着仍未准备好，不表示HFI已运行。

执行build/test/hardware-audit/gpu-reference、两次early-alignment、verify、snapshot。
ASan/UBSan覆盖Gen8表布局、64KiB日志、FW复制不受影响、162页与常驻SID5、路由异常回滚、
不支持接口零写入、reset门控、寄存器回读以及既有触控/UFS/HUD/panic回归。
正确Run36 shim/UEFI/DTB、21H461根盘、ADT/trust/208项var、显示/按键/密钥库archive均不变。
发布时离线通过、实机待测，五项运行资格仍false，旧发布物与快照不改，构建端未操作手机。

## 2026-11-03 13:56 实机回报

照片已确认 `GMUM E=3 n=9 pg=162 cb=20 hw=162/162 sid=5 on=1`，以及
`GMUH q=3 tbl=60014000 log=60004000 cfg=1 reset=1`。
全162页、常驻SID5/context和HFI/log指针准备通过，不等于GMU执行/HFI通信。
触控为 `T0/00 AVDD r=ffffffed v=1001`；既有代码拒绝有效的legacy GPIO subtype1。
证据：`patches/run124/hardware-20261103-1356.json`，原发布物和原快照保持不变。
后继[Run125](run125-gmu-cx-prereq.md)补安全CX/timer并按厂商布局修AVDD，不提前释放CM3。
14:41后继照片出现v0115，与v1001不一致，故本轮单张照片不足以证明实机确为legacy GPIO subtype1；
[Run126](run126-counter-identity.md)先验证成对、稳定身份再配置，不放宽无效身份拒绝。

## 后续启动前置

还需移植/验证安全CX初始化、GMU时钟与CX timer、完整Gen8 boot/GBIF配置、所需DDR带宽/电源投票，
再按gen8_gmu_device_start释放CM3并检查FW_INIT_RESULT，之后才启动HFI和交换性能/带宽表。
本轮没有跳过这些前置，也没有宣称已执行固件。

## 产物

```text
artifacts/current/run124/UniXNU-fairlady-run124-gmu-hfi-prepare-boot.img
90,497,024 bytes
SHA256 7fb4ff7eaccce1f23c4d07fa5fcbc405ba7b26824a333f698378a2cd92b2dbbc
```

只换boot；4GiB RAM/1GiB RAM Data、cpus=1、物理盘写入关闭不变，RAM Data重启丢失。
