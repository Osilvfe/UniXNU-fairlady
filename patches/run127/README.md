# Run127：实时GMUCX AO读回修正

Run126实机触控已越过AVDD、初始化并绑定（T1/05、ATTN/r0/b1f），但实际触点尚未验收；本轮触控源码不改。
GPU停在timer错误27。厂商gen8_cx_timer_init用GPU_CX_MISC寄存器播种，
gen8_read_alwayson则要求读GMUCX_AO_COUNTER；旧代码与宿主模型混淆两接口。

本轮只改读回为GMU相对0x47100/0x47104，写入仍0x67200/0x67204，不放宽推进检查。
来源/头文件/固定提交及哈希见 `timer-readback-source.json`。

镜像：`artifacts/current/run127/UniXNU-fairlady-run127-timer-readback-boot.img`
90,501,120 bytes；SHA256 `bed0425f66b4459b5d6a295c2650f8b13f1218f506b4be0d517cf11841d6e924`。

```text
GMUM E=3 n=9 pg=162 cb=<bank> hw=162/162 sid=5 on=1
GMUCX s=4/0 q=0/1 r=0/<reply> t=1 hz=<frequency> clk=<gmu>/<hub> reset=1
```

成功看s=4/0、t1/reset1和全162页；失败拍完整GMUCX。触控轻点后可看c/x/y，不把b1f当触控完成。
HUD仍六行。**仍不释放CM3、不执行固件/HFI，不编程频率/corner/DDR带宽，无GPU加速。**

```sh
python3 patches/run127/build.py
python3 patches/run127/test.py
python3 patches/run127/hardware-audit.py
python3 patches/run127/gpu-reference.py
python3 drivers/BootProgress/Test/early-alignment.py out/current/run127/build/fairlady/kernel/kernel.macho --report out/current/run127/analysis/early-source-alignment.json
python3 drivers/BootProgress/Test/early-alignment.py out/current/run127/prelink/kernel.prelinked.macho --report out/current/run127/analysis/early-prelink-alignment.json
python3 patches/run127/verify.py
python3 patches/run127/snapshot.py
```

build和snapshot拒绝覆盖旧产物。模型区分静止seed读回和推进live，复现Run126假失败并验证真正冻结仍拒绝；
原机器码探针及SCM/触控/UFS/162页/HFI/HUD/panic回归继续通过，来源、对齐和镜像校验通过。
只换boot，无需重刷根盘；正确Run36固件链、21H461、4GiB RAM/1GiB RAM Data、cpus=1及208项var不变。
物理盘写入关闭，无真实SEP/数据加密；运行资格仍false。离线通过、实机待测，未操作手机。
完整记录：`docs/history/run127-timer-readback.md`。

## 2026-11-03 15:14 实机回报

`GMUCX s=4/0 q=0/1 r=0/0 t=1 hz=19200000 clk=100000/100000 reset=1`，
并恢复 `hw=162/162 sid=5 on=1`：安全CX、真实AO推进、内存/HFI准备闭环通过。
触控仍ATTN/r0/b1f，尚无实际触点。RCG配置选择XO，不是所需GMU475MHz/HUB150MHz。
Run128先建立板级默认CX/MX ARC请求，保留reset1，频率/PLL、DDR带宽仍待移植。
证据：`hardware-20261103-1514.json`。原镜像与原源码快照不变。
