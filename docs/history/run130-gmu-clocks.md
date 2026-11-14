# Run130：GMU/HUB时钟主线

更新：2026-11-03。Run129实机供电完成通过；Run130在20:53实机停在共享OPMODE判据，见末节。构建器未操作手机。

## 输入与实际推进

19:15照片确认gmu-rails-ok、GMUV s5/0、CX30000/MX30010、index8、common0x180、a3、h1/1、TCS0、reset1。
全162页、常驻SID5也通过。证据为`patches/run129/hardware-20261103-1915.json`；不是测得384mV。
触控ATTN/r0/b1f仅初始化/绑定通过，没有新的实际触点证据。本轮触控源码不变。

按用户要求不再单出诊断轮次，在rails成功后直接执行475MHz GMU / 150MHz HUB配置。
匹配内核提交fc30e54174d254ff7f33622a9278e4435f6718d2的gpucc/gcc/alpha-pll/rcg2原文与哈希保留于
`patches/run130/reference/`及`clock-source.json`，不把Linux原文直接编译进XNU。

## 厂商语义与安全边界

Taycan EKO-T是Taycan ELU寄存器/Lucid EVO接口的alias，不缺一份专用Taycan驱动。
只映射DT核对的GPUCC0x03d90000/0x9800、GCC0x00100000/0x1f4200；GMU仍用于reset只读检查。
先读共享GPLL0的MODE、OPMODE、L、alpha和USER_CTL，必须锁定、RUN、OUTCTRL/RESET_N、标称600MHz及even /2输出。
不写共享PLL配置、不复位/调频/改PLL投票；只OR 0x52000 bit16导出GPU divided parent，保留其余vote。
若前置不符直接拒绝，不尝试猜测频率或强制接管共享资源。

本地GPU PLL0遇FSM/vote模式、错误live频率、半开状态或未知RCG来源时拒绝。
仅在停止且无RCG选中本地PLL时复位内配置；cold值对应厂商950MHz及analog/user/test配置，
两个LVAL校准字段按configure()取0x44，不取未使用的config.cal_l0x48。缺失的TEST_U1/U2不写。
已有停止PLL保留analog及有效校准字段，在RESET_N清零后更新L/alpha/输出/even分频，无需live latch。
PCAL_NOT_DONE需要enable/lock、standby/reset后再次enable/lock；Run129的0x180 rail floor覆盖校准频率要求。
已运行的预期950MHz/outputs/even档只复用，不写其PLL寄存器。所有路径不释放CM3。

GMU RCG0x9318/1c：source2/HID1/HW_CLK_CTRL -> mask下0x100201；HUB0x93f0/4：source6/HID3 -> 0x100603。
父准备完成后force ROOT_EN、等待ROOT_OFF清零、按mask0x10371f更新CFG、触发并等待UPDATE清零，恢复原force状态。
保留无关位，检查GMU/HUB分支未halt、最终配置和reset1。每wait最多1000次1us延迟，加MMIO开销，非严格1ms。
失败保留可能在用的PLL/export/rail/force，停止下游，不盲目切回XO/关电，不释放162页/HFI准备内存。

## 产物与验收

```text
artifacts/current/run130/UniXNU-fairlady-run130-gmu-clocks-boot.img
90,501,120 bytes
SHA256 cc57b353f543247bb7595d6645a416e865ff54a834257c8d75c028a05c0ef0f7

GPU A840 gmu-clocks-ok fw=4/4
GMUM E=3 n=9 pg=162 cb=<bank> hw=162/162 sid=5 on=1
GMUCK s=8/0 lock=1 MHz=475/150 g=100201 h=100603 rst=1
```

只换boot，根盘不变。仍六行HUD，成功GMUV让位给GMUCK；ARC失败摘要保留。
成功为s8/0、lock1及rst1，CFG可能包含保留的其他位。MHz是父PLL配置推导的标称值，不是实测。
失败拍GMUCK和TOUCH完整行；错误50–62及at/v/gp解释见`patches/run130/README.md`。

新增ASan/UBSan模型覆盖校准、已配置停止PLL及live复用、禁止共享PLL写入、无关位/force保留、
前置/所有权/错误parent拒绝、lock/root/update/branch超时与实际GMUCK格式；原六行HUD、panic、触控、
机器码counter、162页/QTB500/SID5/HFI和UFS回归通过。构建、硬件来源审计、early alignment、镜像校验及快照随产物保留。
原Run113–129快照和Run124–129镜像哈希核验，未覆盖旧发布物。

正确Run36 shim/UEFI/DTB、21H461用户态、4GiB RAM/1GiB RAM Data、cpus=1、208项var、按键/显示/密钥库不改。
物理盘写入关闭，无真实SEP/数据加密；ABI/运行资格false不提升。
尚无GMU固件执行、HFI握手、GPU提交或加速。时钟实测通过后才能进入Gen8 GMU启动/RSC和HFI首握手。

## 20:53 实机结果与Run131

照片SHA256 `76c871f8b18eb79df68edf4f145675f6d815c5c8dda41b6958b39b02f80f135c`，详见
`patches/run130/hardware-20261103-2053.json`。GMUCK s2/53、gp600、at100004/v0、reset1；162页/SID5仍正常。
这是共享GPLL0软件OPMODE0触发的前置拒绝，尚无时钟写入；lock0指本地PLL尚未尝试，不能当共享PLL失锁。
旧MODE lock/OUTCTRL/RESET_N mask已越过，但照片没有USER_CTL/vote值，投票模式仍需运行时确认。

厂商`_alpha_pll_lucid_evo_enable()`首先检查USER_CTL bit25；投票模式调用clk_enable_regmap再等LOCK_DET，
不要求软件OPMODE1。GCC GPLL0固定该接口和52020 bit0。旧代码把手动模式判据无条件套给共享PLL。
Run131按实际USER25分支，仅加匹配的AP vote并有界等锁，非投票模式仍要求软件RUN；不强写共享OPMODE/PLL配置。
保留原镜像/快照，补充新实测记录，不将来源分支存在等同于已证实硬件模式。
