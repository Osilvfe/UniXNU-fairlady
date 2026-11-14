# Run122：修正 ARM TBU / QTB500 接口选择

更新：2026-11-02。

## Run121 实机结果

证据：`patches/run121/hardware-20261102-2328.json`。

```text
GMUM FAIL s=4/14 r=e00002bc sc=240406 cb=14 e=1 st=0 p=0 off=1
GMUL it=127 dt=16 sk=1 m=3 v=50030030 p=50000124 h=20070001
```

cb=14 是十六进制，即 bank20。已通过筛选、显式清零、页表/context 配置回读与使能。
off=1 确认该 context 关闭和 TLB 同步完成；旧 TBU 预检提前返回14，没有 TBU 写入或 SID5 路由更改。
因此它不能证明 TBU 恢复已实测，也尚无硬件地址转换结果。

## 根因与来源

此前仅根据 `qcom,qsmmuv500-tbu` 采用主线 Linux 的 ARM TBU debug 接口，是错误的设备接口选择。
同一节点还含 `qcom,qtb500`；匹配 SM8850 厂商源码的 `qsmmuv500_tbu_impl_init()` 对此 compatible
明确选择 `qtb500_impl`，不是 `arm_tbu_impl`。两者寄存器布局和完成状态极性都不同。
旧0x0/0x18/0x20读数不能用来判断QTB是否忙，照片也未捕获旧control/trigger来区分原返回14的分支。

来源：OnePlusOSS/android_kernel_oneplus_sm8850，分支 `oneplus/sm8850_b_16.0.0_oneplus_15`，
固定提交 `fc30e54174d254ff7f33622a9278e4435f6718d2`。
已联网核对 HEAD 与固定提交的原文一致，完整文件和哈希见 `patches/run122/qtb500-source.json`。
厂商原文只作参考、不编译；实际源码适配在 `QcomQtb500.h`，旧 ARM TBU 路径不再编入本轮。

## 专用序列

| 寄存器 | QTB窗口内偏移 | 本轮语义 |
| --- | --- | --- |
| FENCEREQ / FENCEACK | 0x410 / 0x418 | 请求bit0、应答bit0；先halt后临时路由 |
| ECATS_INFLD0 | 0x430 | SID5、AP域、coherent |
| ECATS_INFLD1 | 0x438 | 0x2408：特权、非安全、数据读、cacheable/shareable、无TLB分配 |
| ECATS_INFLD2 | 0x440 | owned IOVA |
| ECATS_TRIGGER | 0x448 | 写1开始、写0复位本次事务 |
| ECATS_STATUS | 0x450 | DONE bit0置1完成，区别于旧接口的running清零 |
| ECATS_OUTFLD0 | 0x458 | fault bit0；PA位63:12，与owned PA全宽比较 |

所有访问均64位，窗口仍为DTB的0x03de8000/0x1000。
预检拒绝已有fence请求/应答或非零trigger，不抢占其他调试操作；只读DONE残留不是正在运行的证据。
有界等待halt后才临时安装精确SID5路由，逐页核对142页，随后恢复原SMR/S2CR、三个输入和fence请求。
确认trigger=0、fence应答撤回、输入/路由回读正确，再关闭context并同步TLB。
错误现场不被清理覆盖；不能确认恢复时off=0且不释放/复用内存。
不重置全局SMMU、不修改SCR0或apps SMMU，不访问GPU引擎寄存器，CM3保持复位。

## HUD

仍为六行。成功预期：

```text
GPU A840 gmu-qtb500 fw=4/4
GMUM E=3 n=7 pg=142 cb=<bank> hw=142/142 off=1
```

E=3明确区分QTB500，不能把旧E=2模型通过算作本板实测。
失败行保留 `s=主阶段/细节 cb=bank e=接口阶段 f=请求/应答 t=触发值 st=状态 p=原始输出 off=清理结果`。
f/t/st/p是清理前错误现场；即使t=1，也可能随后已清零，须结合off读取。
1..17错误码沿用前驱：14=本接口预检忙、15=fence halt超时、8=ECATS超时、9=fault/PA不符、11=清理未确认。
只需拍完整GMUM行，无需密集录像；无需重刷根盘。

## 验收与边界

已执行build/test/hardware-audit/gpu-reference、两次early-alignment、verify、snapshot。
ASan/UBSan模型覆盖旧接口误拒绝空闲QTB的复现、新接口全142页、禁止任何旧0x0..0x30访问或32位QTB写入、
fence/trigger占用保护、DONE置1、超时、fault、PA高位不符及输入/路由/fence恢复。
保留前轮非零停用SCTLR、已路由/启用bank保护、clear-first、触控恢复、UFS首错、HUD与完整panic回归。
匹配DTB和参考哈希、正确Run36 shim/UEFI/DTB链、ADT/trust/208项var以及显示/按键/密钥库archive均已核验。

离线通过、实机待测；没有启动GMU、HFI或GPU加速，五项运行资格仍为false。
21H461根盘、4GiB RAM/1GiB RAM Data、cpus=1和禁用物理盘写入不变；未操作手机或修改旧产物/快照。

## 产物

```text
artifacts/current/run122/UniXNU-fairlady-run122-gmu-qtb500-boot.img
90,497,024 bytes
SHA256 cd4fc09a878da0430ed61cd9b7641a9d8990d1e90efd1ff932f2e46db31afa6a
```

根盘仍为 `artifacts/current/run92/unixnu-root-21H461.img`，本轮只换boot。

## 后续实机结果与修正

`patches/run122/hardware-20261102-2346.json`：`s=4/9 cb=14 e=6 f=1/1 t=1 st=1 p=8cc967000000 off=1`。
QTB500的fence、临时SID5路由、DONE置1和无fault输出已越过，路由/TBU/context清理通过。
但OUTFLD0的PA不是直接掩码后可比较的字节地址：厂商使用FIELD_GET(bits63:12)，还需右移12位。
本轮模型也错误返回未编码PA，所以此前离线通过不证明实际OUTFLD0解码正确。
按上游解码照片结果为0x8cc967000；照片没有expected PA，尚不能确认它等于实际分配的物理地址。
后继[Run123](run123-qtb500-pa.md)修正源码与模型，并保留raw/got/want失败现场；原发布物/快照不变。
