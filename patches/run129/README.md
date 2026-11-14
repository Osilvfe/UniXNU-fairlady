# Run129：TCS完成门控修正

2026-11-03 19:15实机通过：s5/0、a3、h1/1、TCS0、reset1；CX30000/MX30010、index8、common0x180。
162/162页、常驻SID5保持，触控初始化/绑定通过但无真实触点证据。原镜像与源码快照不改。
证据：`hardware-20261103-1915.json`；下一版Run130直接配置GMU475/HUB150，不再单出诊断版。

Run128已读到CX30000/MX30010、硬件index8与双命令完成位a3，却在最终组合条件超时37。
旧代码屏蔽TCS通知后等待其IRQ_STATUS；上游wait_for_compl会使能门控，宿主模型也缺少门控语义。
照片缺少ready/IRQ原值，不能由a3唯一断定缺项或认定整体成功。

新版只读确认父GIC SPI37关闭，再使能自有TCS的控制器通知并轮询；不注册handler、不改GIC/CPU IRQ状态。
保持双ACK+ready+fresh事件条件，clear在门控仍开启时验证，成功恢复旧mask，失败mask自有门控。
未知在途超时不清slot、不降票。触控代码与Run128逐字节一致。

镜像：`artifacts/current/run129/UniXNU-fairlady-run129-arc-completion-boot.img`
90,501,120 bytes；SHA256 `2f770359b3d81b77941643c33801f4a28fccbc878e255c7a63cf94a96c3fc928`。

```text
GMUM E=3 n=9 pg=162 cb=<bank> hw=162/162 sid=5 on=1
GMUV s=5/0 cx=<address>/<index> mx=<address>/<index> v=180/180 a=3 h=1/<IRQ> tcs=<0..2> rst=1
```

成功看s5/0、a3、h第一项1、第二项含所选TCS bit、rst1。h为完成时快照，不是清理后的live状态。
失败拍完整GMUV和TOUCH；s3/41是GIC线未关闭，拒绝发请求，不能绕过。
仍六行HUD。**不升频、不释放CM3/启动HFI，无GPU加速。**

```sh
python3 patches/run129/build.py
python3 patches/run129/test.py
python3 patches/run129/hardware-audit.py
python3 patches/run129/gpu-reference.py
python3 drivers/BootProgress/Test/early-alignment.py out/current/run129/build/fairlady/kernel/kernel.macho --report out/current/run129/analysis/early-source-alignment.json
python3 drivers/BootProgress/Test/early-alignment.py out/current/run129/prelink/kernel.prelinked.macho --report out/current/run129/analysis/early-prelink-alignment.json
python3 patches/run129/verify.py
python3 patches/run129/snapshot.py
```

ASan/UBSan复现旧Run128的mask假超时，验证GIC已使能时零请求写入、延后ready、缺事件/partial/stuck clear拒绝，
并继续执行实际锁/GMUV/六行HUD及原机器码/触控/162页/HFI/UFS/panic回归。
轮询最多100000次并逐次1us延迟，墙钟另含MMIO开销，非严格100ms。
来源与范围见 `arc-source.json`；共享AP默认请求并非实测毫伏或完整旧AP投票/DVFS服务。
只换boot，无需重刷根盘。正确Run36固件链、21H461、4GiB/1GiB RAM Data、cpus=1及208项var保持；
物理盘写入关闭，无真实SEP/数据加密；资格仍false。旧发布物不改，build/snapshot拒绝覆盖。
离线与上述实机阶段通过，未由本机构建器操作手机。完整记录：`docs/history/run129-arc-completion.md`。
