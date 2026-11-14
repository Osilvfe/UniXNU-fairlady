# Run130：GMU475 / HUB150 时钟配置

20:53实机停在s2/53，gp600、at100004/v0、reset1：共享GPLL0软件OPMODE为0，尚未写时钟配置。
162页/SID5仍通过，lock0是本地PLL未尝试，不代表共享PLL没锁。照片未显示USER_CTL，尚不能认定硬件一定处于投票模式。
匹配厂商存在USER25投票分支；Run131按此区分模式并加有界投票/锁定验证。证据见`hardware-20261103-2053.json`。

Run129实机已通过CX/MX投票、双ACK+ready+fresh完成及清理，162页/SID5仍通过。
本轮直接在成功前置后配置时钟，不另发只读探针版。触控与Run129逐字节一致。

镜像：`artifacts/current/run130/UniXNU-fairlady-run130-gmu-clocks-boot.img`
90,501,120 bytes；SHA256 `cc57b353f543247bb7595d6645a416e865ff54a834257c8d75c028a05c0ef0f7`。

按匹配Canoe厂商源码，Taycan EKO-T实际复用Lucid EVO实现和Taycan ELU布局：
- 先核对共享GCC GPLL0真实L/alpha、RUN/RESET_N/OUTCTRL/lock、600MHz推导与even /2输出。
  不重置、调频或更改共享PLL投票，仅OR其GPU divided-export bit16，保留其他vote。
- 本地GPU PLL0仅在停止、无选中消费者时初始化/复位内调到标称950MHz，支持预期档位live复用。
  拒绝FSM/vote所有权、半开或错误live档，不强行接管。
- 使用厂商analog/user/test值，只写Taycan实际存在的寄存器；LVAL两项校准字段取configure()的0x44。
  如PCAL_NOT_DONE置位，先enable/lock、standby/reset，再最终enable/lock。
- 父时钟就绪后强制ROOT_EN，等待ROOT_OFF清零，更新GMU/HUB RCG并等待UPDATE清零；
  保留其他CFG/CMD位和原ROOT_EN状态，确认分支未halt和CM3仍reset1。
- GMU选择PLL0 even /2，HID1；HUB选择GPLL0 divided，HID3。六行HUD最后一行替代GMUV成功摘要，
  原ARC失败仍保留GMUV。未知状态或超时停止，不降rail/关可能在用的PLL或推测回滚。

```text
GPU A840 gmu-clocks-ok fw=4/4
GMUM E=3 n=9 pg=162 cb=<bank> hw=162/162 sid=5 on=1
GMUCK s=8/0 lock=1 MHz=475/150 g=100201 h=100603 rst=1
```

成功看s8/0、lock1、两个CFG及rst1；保留其他位时g/h可不完全等于示例。
MHz是按已验证父配置推导的**标称频率**，不是频率计实测。
失败拍完整GMUCK和TOUCH；`gp`为共享父PLL推导MHz，`at/v`是最后寄存器物理地址/读值。
错误50映射、51reset/rail前置、52不可读、53共享父不符、54所有权/live不符、55RCG初始来源不符、
56export、57本地配置、58校准、59锁定、60GMU RCG、61HUB RCG、62分支。
每次wait最多1000次/1us延迟外加MMIO开销，不声称严格1ms墙钟上限。

```sh
python3 patches/run130/build.py
python3 patches/run130/test.py
python3 patches/run130/hardware-audit.py
python3 patches/run130/gpu-reference.py
python3 drivers/BootProgress/Test/early-alignment.py out/current/run130/build/fairlady/kernel/kernel.macho --report out/current/run130/analysis/early-source-alignment.json
python3 drivers/BootProgress/Test/early-alignment.py out/current/run130/prelink/kernel.prelinked.macho --report out/current/run130/analysis/early-prelink-alignment.json
python3 patches/run130/verify.py
python3 patches/run130/snapshot.py
```

ASan/UBSan覆盖cold calibration、已初始化停止PLL、live复用、不碰共享PLL、
保留RCG无关位/已有ROOT_EN、rail/reset/所有权/错误父/未知来源拒绝及超时；实际GMUCK格式和六行HUD同测。
原机器码/触控/162页/HFI/UFS/panic回归保持，来源见`clock-source.json`，reference仅证据不编译。
源码relink/prelink，无二进制指令补丁。只换boot、不重刷21H461根盘，正确Run36固件链、
4GiB/1GiB RAM Data、cpus=1、208项var、物理盘写入关闭保持，无真实SEP/数据加密，运行资格false。
**尚未释放CM3、执行GMU固件或启动HFI，没有GPU加速。** 离线通过，实机待测，未操作手机。
完整记录：`docs/history/run130-gmu-clocks.md`。上述待测为发布时状态；新实机结果见开头，不改原镜像或快照。
