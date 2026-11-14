# Run131：共享GPLL0投票模式

21:23实机已通过共享vote/lock与GPU export，确认为USER25投票模式；AP vote回读11。
当前停在本地L_VAL冷写回读：s4/57、at3d90010/v00440031。通用写值44440031的高字节未回显，
不是本地PLL启动失锁。Run132修正全字比较及多余高字节前置，证据见`hardware-20261103-2123.json`。

Run130实机s2/53、gp600、at100004/v0、reset1：共享PLL软件OPMODE0在前置被拒绝，未写时钟配置。
162页/SID5仍通过；lock0指本地PLL尚未尝试，不是共享PLL失锁。照片未显示USER_CTL，不能断言实际硬件模式。

本轮按匹配厂商Lucid EVO/GCC源码区分两种模式：
- USER_CTL bit25为1：只OR GCC0x52020 bit0，读回并有界等待MODE LOCK_DET；不要求软件OPMODE1。
- bit25为0：仍要求软件RUN和MODE lock/OUTCTRL/RESET_N，不把任意OPMODE0都放行。
- 保留600MHz配置推导、even /2输出及后续475/150 PLL/RCG检查，不重置/调频/强写共享PLL。
- 只增加AP GPLL0投票和既有GPU divided-export bit16，保留其他位；失败不清共享投票/降rail。
- 结束时复核共享父lock、L/alpha/USER和自有vote，拒绝消失/变化的父配置。CM3仍reset1，未启动HFI。

镜像：`artifacts/current/run131/UniXNU-fairlady-run131-gpll0-vote-boot.img`
90,501,120 bytes；SHA256 `85d2ec91d55d88ae6712cc6455debd393ee372b7dbefff0eab74002275c89ec6`。

```text
GPU A840 gpll0-vote-ok fw=4/4
GMUM E=3 n=9 pg=162 cb=<bank> hw=162/162 sid=5 on=1
GMUCK s=8/0 lock=1 gv=1 MHz=475/150 g=100201 h=100603 rst=1
```

成功看s8/0、lock1、rst1；gv1为厂商投票路径，gv0为已运行手动路径，均允许。
MHz为配置推导标称值，不是频率计实测；g/h可含保留的其他位。
失败仍一行：`gp=MHz/MODE/OPMODE/USER_CTL/AP_VOTE`，后四项十六进制，`at/v`为最后物理地址/读值。
请拍完整GMUCK与TOUCH；不增加HUD行数，不单发只读探针版。
50–62错误沿用Run130；63为共享vote读回/锁定失败，64为最终父配置/vote变化。
53仍会拒绝USER25关闭的OPMODE0，不会强写共享RUN去绕过。

来源与哈希：`clock-source.json`，新增clk-regmap原文，reference仅证据、不编译。
ASan/UBSan复现Run130在vote模式OPMODE0的错误拒绝，验证手动/投票分流、
位保持/投票失败/延迟锁定/锁定超时/下游失败不撤票/最终父失锁。
实际GMUCK及六行HUD、原触控/ARC/162页/HFI/panic/UFS和counter机器码回归通过。

```sh
python3 patches/run131/build.py
python3 patches/run131/test.py
python3 patches/run131/hardware-audit.py
python3 patches/run131/gpu-reference.py
python3 drivers/BootProgress/Test/early-alignment.py out/current/run131/build/fairlady/kernel/kernel.macho --report out/current/run131/analysis/early-source-alignment.json
python3 drivers/BootProgress/Test/early-alignment.py out/current/run131/prelink/kernel.prelinked.macho --report out/current/run131/analysis/early-prelink-alignment.json
python3 patches/run131/verify.py
python3 patches/run131/snapshot.py
```

源码relink/prelink，无二进制指令patch；只换boot、不重刷21H461根盘。
正确Run36 shim/UEFI/DTB、4GiB/1GiB RAM Data、cpus=1、208项var、显示/触控/按键/密钥库保持。
物理盘写入关闭，无真实SEP/数据加密，运行资格false；尚无GMU固件执行、HFI或GPU加速。
离线通过，实机待测；构建器未操作手机，原镜像与快照不覆盖。
完整记录：`docs/history/run131-gpll0-vote.md`。上述待测是发布时状态；原镜像/快照保持，新结果见开头。
