# Run132：Taycan PLL有效字段回读

23:08实机时钟阶段通过：s8/0、lock1、gv1、g100201/h100603、reset1，162/162页/SID5保持。
证据：`hardware-20261103-2308.json`。475/150是配置推导标称值，不是测量；CM3仍复位，无GMU执行或GPU加速。
原镜像/快照不改，发布时“待测”状态由本补充实测记录更新。

Run131照片s4/57、at3d90010/v00440031已经越过共享vote/lock和GPU export。
本地冷写通用L_VAL44440031后高字节未回显，旧全字比较误拒绝，并未尝试本地PLL enable。
另有已初始化路径多余process高字节非零检查，一并按厂商prepare语义修正。

镜像：`artifacts/current/run132/UniXNU-fairlady-run132-pll-readback-boot.img`
90,501,120 bytes；SHA256 `a09971585c0de720680627357ef6687f4f3091d8f87562d0ed6f8862689bdd0e`。

- 冷配置保持厂商完整写值，L只核验23:0（00ffffff），alpha核验15:0，USER核验输出/even分频/vote控制字段。
- opaque analog/user_hi/test保持厂商常量写入，读全1仍拒绝，但不虚构每位必须回显的mask。
  后续PCAL/LOCK_DET、RCG更新和分支验证仍必须通过，不能以opaque写入本身宣称PLL成功。
- 保留已初始化PLL analog/L高位；不要求31:24非零。仅PCAL_NOT_DONE时读23:16校准字段，
  校验1..104与当前0x180 rail floor/2GHz范围。已校准时按厂商prepare早退，不强求无用校准值。
- 共享GPLL0投票/lock/最终稳定检查和既有CM3 reset1不变，失败不关可能在用的PLL/rail，不启动GMU/HFI。

```text
GPU A840 pll-readback-ok fw=4/4
GMUM E=3 n=9 pg=162 cb=<bank> hw=162/162 sid=5 on=1
GMUCK s=8/0 lock=1 gv=1 MHz=475/150 g=100201 h=100603 rst=1
```

成功看s8/0、lock1、rst1，gv1投票或gv0手动路径均可。MHz为配置推导标称值，非测量。
失败拍完整GMUCK/TOUCH；gp=MHz/MODE/OPMODE/USER_CTL/AP_VOTE，后四项hex，at/v是最后物理地址/读值。
仍六行HUD，无新增刷屏或只读诊断版。50–64错误沿用Run131。

已联网核对NativeAdreno-myron a8xx远端仍为5bbeb3b8d049a637a595090319835a49e58a8b56。
A8xx ring/CP/IRQ/timer继续复用/回归；未发现匹配Canoe/Taycan PLL实现。
其中Pwrup buildA740不能直接替代15T Gen8.2.1启动。本次实际修复依据匹配厂商configure/prepare。
来源及功能mask见`clock-source.json`；reference仅证据不编译。

ASan/UBSan模拟高字节不回显，使用原Run131代码精确复现照片地址/读值及s4/57，
覆盖已初始化top-byte为0/44/ff、无需校准时字段可为0、校准时字段范围拒绝、低位损坏/不可读拒绝、
opaque回读差异后仍必须cal/lock，以及全部原回归。源码relink/prelink，无二进制指令patch。

```sh
python3 patches/run132/build.py
python3 patches/run132/test.py
python3 patches/run132/hardware-audit.py
python3 patches/run132/gpu-reference.py
python3 drivers/BootProgress/Test/early-alignment.py out/current/run132/build/fairlady/kernel/kernel.macho --report out/current/run132/analysis/early-source-alignment.json
python3 drivers/BootProgress/Test/early-alignment.py out/current/run132/prelink/kernel.prelinked.macho --report out/current/run132/analysis/early-prelink-alignment.json
python3 patches/run132/verify.py
python3 patches/run132/snapshot.py
```

只换boot、不重刷21H461根盘。正确Run36链、4GiB/1GiB RAM Data、cpus=1、208项var、触控/按键/显示保持。
物理盘写入关闭，无真实SEP/数据加密，运行资格false；没有GMU固件执行/HFI/GPU加速。
离线通过，实机待测，未操作手机，原发布镜像/快照不覆盖。
完整记录：`docs/history/run132-pll-readback.md`。
