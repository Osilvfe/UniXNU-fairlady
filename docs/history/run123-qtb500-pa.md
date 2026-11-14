# Run123：QTB500输出PA需要FIELD_GET移位

更新：2026-11-02。

## 实机停点

证据：`patches/run122/hardware-20261102-2346.json`。

```text
GMUM FAIL s=4/9 cb=14 e=6 f=1/1 t=1 st=1 p=8cc967000000 off=1
```

bank20、fence应答、临时SID5路由、DONE=1及非fault输出均已越过；e=6/off=1确认路由、QTB和context清理通过。
当前失败是软件物理地址比较，不能称为转换fault或将off=1当作142页全部验证通过。

## 根因与修正

固定厂商源码 `OnePlusOSS/android_kernel_oneplus_sm8850@fc30e54174d254ff7f33622a9278e4435f6718d2`
使用 `FIELD_GET(QTB_OVR_ECATS_OUTFLD0_PA, val)`，mask为bits63:12，提取后必须右移12位。
Run122只mask未shift；模型也直接返回未编码的字节PA，因此错误的实现与错误模型互相匹配。
照片原始值0x8cc967000000按上游提取为0x8cc967000，但未打印expected PA，不能预先宣称它等于真实分配地址。

Run123同时修正：硬件模型将字节PA左移12位编码，驱动mask后右移12位，与真实owned PA逐页比较。
通用ARM PAR仍保留原语义；不改变真实页表、物理分配、IOVA、权限、SID5路由和QTB访问顺序。
高位全部参与字段提取，真实错误PA仍被拒绝，不通过截断到36位来制造相等。

## HUD与验收

成功仍为 `GMUM E=3 n=7 pg=142 cb=<bank> hw=142/142 off=1`。
比较失败改为同一行 `GMUM PA ... hw=... va=... raw=... got=... want=... off=...`；保持六行，不增加刷屏。
raw为原始输出，got为解码后的PA，want为真实分配PA。fault时不把输出解码成有效地址，got=0。

ASan/UBSan覆盖Run122原头文件拒绝正确编码地址的复现、照片原始值、52位字段边界、正确编码的142页、
真实错误PA/高位不符及失败VA/raw/got/want字段。继续执行bank保护、fence/trigger保护、超时/fault/清理、
触控恢复、UFS首错、六行HUD和完整panic回归。
执行build/test/hardware-audit/gpu-reference、两次early-alignment、verify、snapshot；
确认正确Run36 shim/UEFI/DTB、ADT/trust/208项var、显示/按键/密钥库archive未改，旧发布物与快照保留。
离线通过、实机待测，所有运行资格仍为false。尚未启动GMU/HFI或GPU加速，未操作手机。

## 产物

```text
artifacts/current/run123/UniXNU-fairlady-run123-gmu-qtb500-pa-boot.img
90,497,024 bytes
SHA256 6242806fa6b9dea8923123c22f6528e2d32636a704ff03da5d0262ead7cbee25
```

只换boot，无需重刷Run92的21H461根盘；4GiB RAM、1GiB RAM Data、cpus=1、物理盘写入关闭不变。

## 2026-11-03实机验收

`patches/run123/hardware-20261103-1153.json`：`GMUM E=3 n=7 pg=142 cb=20 hw=142/142 off=1`。
全部142页硬件结果匹配真实owned PA，QTB、SID5路由、context关闭及TLB清理已确认；TCM版本回读仍正确。
仅此内存链路实测通过，不表示GMU执行、HFI交换或GPU渲染已通过。
后继[Run124](run124-gmu-hfi-prepare.md)接入匹配Gen8的HFI/log内存、常驻SID5和寄存器指针，CM3仍保持复位。
