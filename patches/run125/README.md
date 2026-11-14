# Run125：安全CX/timer前置与触控AVDD修正

Run124实机已确认全部162页、常驻SID5和HFI/log指针准备通过，CM3仍reset1。
本轮在固件上传前增加匹配15T源码的安全CX/TSENSE初始化（standard64 SCM、flags9），校准并验证CX timer推进。
同时修复照片中的 `AVDD r=ffffffed v=1001`：legacy GPIO subtype1/9必须使用旧式MODE_CTL布局，
不能沿用modern +0x44输出源。GPIOC5/13仍拒绝，owner/唯一APID/回读约束保持。

镜像：`artifacts/current/run125/UniXNU-fairlady-run125-gmu-cx-prereq-boot.img`
90,501,120 bytes；SHA256 `83469dba5a9522bef0602f915ddd8aadfb1b85e0c6aaab99bf4293a29e1bf2ba`。

```text
GMUM E=3 n=9 pg=162 cb=<bank> hw=162/162 sid=5 on=1
GMUCX s=4/0 q=0/1 r=0/<reply> t=1 hz=<frequency> clk=<gmu>/<hub> reset=1
```

成功看s=4/0、t=1、reset1及全部162页；失败拍完整GMUCX FAIL和TOUCH行。
irq是SCM interrupted恢复次数，不是CPU中断状态。TOUCH应越过AVDD，真实触点需看c/x/y，不只看n/f。
HUD保持六行，撤掉已完成的GMUH摘要；HFI准备失败仍有原诊断。
本轮**不设置GMU/HUB频率或corner/DDR带宽，不释放CM3、不执行固件/HFI，不启用GPU加速**。

```sh
python3 patches/run125/build.py
python3 patches/run125/test.py
python3 patches/run125/hardware-audit.py
python3 patches/run125/gpu-reference.py
python3 drivers/BootProgress/Test/early-alignment.py out/current/run125/build/fairlady/kernel/kernel.macho --report out/current/run125/analysis/early-source-alignment.json
python3 drivers/BootProgress/Test/early-alignment.py out/current/run125/prelink/kernel.prelinked.macho --report out/current/run125/analysis/early-prelink-alignment.json
python3 patches/run125/verify.py
python3 patches/run125/snapshot.py
```

build和snapshot拒绝覆盖已发布产物。源码固定提交、原文SHA256和适配边界见 `cx-source.json`，
原HFI/QTB来源继续保留。ASan/UBSan覆盖SCM参数/x6恢复/拒绝/32次上限、timer推进/冻结/中断状态恢复、
legacy GPIO布局和保留位，以及原触控/UFS/162页/HFI/HUD/panic回归。
只换boot，无需重刷21H461根盘；保留正确Run36固件链、4GiB RAM/1GiB RAM Data、cpus=1和208项var。
物理盘写入仍关闭，无真实SEP或数据加密；运行资格仍false。离线通过、实机待测，未操作手机。
完整记录：`docs/history/run125-gmu-cx-prereq.md`。

## 2026-11-03 14:41 实机回报

`GMUCX FAIL s=3/26 q=0/1 r=0/0 calls=2 irq=0 reset=1`：安全CX已通过，停在timer软件检查。
实际Run125 GmuCx.o没有CNTPCT MRS；Mach-O把 `isb; mrs` 的分号之后当作注释，输出寄存器未赋值。
这不是已证实的硬件计数器倒退。Run126使用换行分隔，并将真实机器码和负/正编译探针纳入回归。
触控为 `AVDD r=ffffffed v=115`，与Run124的v1001不一致，不能再断言物理GPIO为legacy subtype1。
Run126改成两字节身份burst、连续两次一致后再按原白名单配置；不一致/无效仍拒绝写入。
证据见 `hardware-20261103-1441.json`。原镜像/快照不变，本轮没有到TCM/DDR准备，不表示其旧实测退步。
