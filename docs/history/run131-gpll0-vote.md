# Run131：按厂商接口处理共享GPLL0

更新：2026-11-03。Run131在21:23实机已越过共享投票/lock，停在本地L_VAL冷写回读，见末节。未操作手机。

## 输入与根因范围

20:53照片为GMUCK s2/53、lock0、gp600、at100004/v0、reset1，GMUM仍162/162/SID5。
详见`patches/run130/hardware-20261103-2053.json`。这是共享GPLL0软件OPMODE0拒绝；本地PLL尚未尝试，
也尚未写时钟配置，不是映射退步或本地PLL校准失败。原MODE mask已通过，照片未包含USER/vote，不能直接证明硬件投票模式。

匹配厂商提交fc30e54174d254ff7f33622a9278e4435f6718d2中：
`clk_alpha_pll_fixed_taycan_eko_t_ops`是fixed Lucid EVO alias，其enable使用`_alpha_pll_lucid_evo_enable()`。
该函数先检查USER_CTL LUCID_EVO_ENABLE_VOTE_RUN bit25，若有则调用clk_enable_regmap并等待LOCK_DET，
不经过手动OPMODE/RESET/OUTCTRL序列。GCC GPLL0注册的enable_reg是0x52020、mask bit0。
clk-regmap.c确认仅在该mask内更新，不是PLL重新配置。Run130无条件要求软件OPMODE1，遗漏此接口。

## 本轮修复

- 先保留原L/alpha推导600MHz、even分频2及输出配置核查。USER25为1时OR AP vote bit0、读回、最多1000次1us延迟等锁。
- USER25为0仍要求软件RUN及MODE lock/RESET_N/OUTCTRL；不盲跳OPMODE检查，不强写共享RUN/复位/调频。
- 保留其他AP客户端vote位，vote路径成功后再进入本地PLL/RCG阶段。任何后续拒绝均保留vote/export/rails，不主动关共享时钟。
- 最终复核共享父lock、USER/L/alpha及自有vote，变化返回64；投票读回或锁定失败63。
- 本地PLL校准/lock、GMU475/HUB150 RCG、CM3 reset1、原ARC/GIC安全前置不改；不增加触控变更或启动GMU固件。

来源固定于`patches/run131/clock-source.json`和reference，新增clk-regmap.c证据；Linux原文不直接编译。
新宿主模型表达vote模式软件OPMODE0，通过原Run130代码复现53；验证手动路径继续拒绝无RUN、vote读回拒绝、
延迟锁定/超时、其他vote位保持、下游失败不撤票、最终父失锁。实际HUD和全部原触控/ARC/162页/HFI/panic/UFS/counter回归保持。
未重写Run113–130原快照或Run124–130镜像；所有新构建/日志在项目out/，没有新增大/tmp副本。

## 产物与观察

```text
artifacts/current/run131/UniXNU-fairlady-run131-gpll0-vote-boot.img
90,501,120 bytes
SHA256 85d2ec91d55d88ae6712cc6455debd393ee372b7dbefff0eab74002275c89ec6

GPU A840 gpll0-vote-ok fw=4/4
GMUCK s=8/0 lock=1 gv=1 MHz=475/150 g=100201 h=100603 rst=1
```

gv1表示vendor vote路径，gv0表示已运行manual路径；成功均须s8/0、local lock1及reset1。
保留无关CFG位时g/h可有额外位。MHz是标称配置推导，不是测量。
失败gp字段为MHz/MODE/OPMODE/USER_CTL/AP_VOTE，后四项hex；at/v是最后物理地址及读值。
请拍完整GMUCK/TOUCH，仍六行HUD，不增加滚屏或独立诊断轮次。53若再次出现也会保留足够原值，不放行未知模式。

只换boot，不重刷根盘。正确Run36 shim/UEFI/DTB、21H461、4GiB/1GiB RAM Data、cpus=1、208项var保持。
物理盘写入关闭，无真实SEP/数据加密；运行资格仍false，没有GMU固件执行/HFI握手/GPU加速。

## 21:23 实机结果

照片SHA256 `0d205b00b2c03d58c65b8b13410d377af700f1150c02a99fd5461de9989b7671`，证据为
`patches/run131/hardware-20261103-2123.json`。s4/57、gp600/e0000005/0/200040b/11、at3d90010/v440031、reset1。
USER25明确置位，AP vote回读11，源锁定与GPU export阶段已越过；软件OPMODE0在该路径并非停止证据。
GMUM仍162/162/SID5，触控仍仅初始化/绑定通过。

本地冷写L_VAL通用值44440031后只读回00440031，旧全字相等检查误拒绝；lock0表示尚未尝试本地enable。
这不同于已初始化分支多余的process高字节非零检查，但两处都把通用字段强加给实际Taycan。
厂商configure不做全字回显比较，prepare只从23:16取校准值。Run132保留原始写值、核验有效字段，
opaque analog不虚构逐位写回mask，继续强制实际校准/锁定与RCG完成；原镜像/快照不改。
