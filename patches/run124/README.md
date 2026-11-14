# Run124：Gen8 HFI/log准备与常驻SID5

Run123已实机通过 `hw=142/142 off=1`，固件DDR、native4K、QTB500及清理形成闭环。
本轮按15T匹配的Gen8源码，增加64KiB日志、16KiB HFI（三个活动队列、17个预留头、数据偏移848字节），
验证全162页后保留自有SID5/context，并在CM3复位时写入HFI/log指针并回读。
CM3仍为reset=1，没有执行固件、启动HFI或发送命令，不代表GPU加速。

镜像：`artifacts/current/run124/UniXNU-fairlady-run124-gmu-hfi-prepare-boot.img`
90,497,024 bytes；SHA256 `7fb4ff7eaccce1f23c4d07fa5fcbc405ba7b26824a333f698378a2cd92b2dbbc`。

```text
GMUM E=3 n=9 pg=162 cb=<bank> hw=162/162 sid=5 on=1
GMUH q=3 tbl=60014000 log=60004000 cfg=1 reset=1
```

on=1只表示SID5/context留在启用状态，不是GMU运行；q=3仅表示队列已初始化，不是收到ACK。
成功不再要求off=1，因为本轮刻意保留映射。失败请拍完整GMUM和GMUH两行。

```sh
python3 patches/run124/build.py
python3 patches/run124/test.py
python3 patches/run124/hardware-audit.py
python3 patches/run124/gpu-reference.py
python3 drivers/BootProgress/Test/early-alignment.py out/current/run124/build/fairlady/kernel/kernel.macho --report out/current/run124/analysis/early-source-alignment.json
python3 drivers/BootProgress/Test/early-alignment.py out/current/run124/prelink/kernel.prelinked.macho --report out/current/run124/analysis/early-prelink-alignment.json
python3 patches/run124/verify.py
python3 patches/run124/snapshot.py
```

来源与固定提交见 `hfi-source.json`。已检查上游AdrenoFirmware组件，其启动器明确排除A8xx、现有HFI布局也不匹配Gen8，不能直接套用。
ASan/UBSan覆盖17-header布局/64KiB日志、162页硬件模型、保留SID5和路由异常回滚、reset门控和寄存器回读，原回归继续执行。
只更换boot，21H461根盘、正确Run36固件链、显示/触控/panic及4GiB RAM/1GiB RAM Data不变。
发布时离线通过、实机待测，运行资格仍false，构建端未操作手机。源码/证据和已知后续前置见 `docs/history/run124-gmu-hfi-prepare.md`。

## 2026-11-03 实机回报

13:56照片确认 `hw=162/162 sid=5 on=1`、`cfg=1 reset=1`，准备阶段通过；未启动固件/HFI。
触控同时停在 `AVDD r=ffffffed v=1001`，是有效legacy GPIO subtype1被拒绝，不是触控包错误。
原镜像和原源码快照不变，证据见 `hardware-20261103-1356.json`。Run125继续安全CX/timer并修旧式GPIO布局。
