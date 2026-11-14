# Run96：显示服务等待栈，保留4 GiB RAM／1 GiB Data

本轮视频已实测三组角色与阶段变化：BB越过早期Metal初始化，SB后期等MCProfileConnection，仍无首帧。复用Run95内存/稀疏seed，
只重编控制台与现有角色探针；详见[本轮记录](../../docs/history/run96-display-chain.md)。

```sh
python patches/run96/build.py
python patches/run96/test.py
python drivers/BootProgress/Test/early-alignment.py out/current/run96/build/fairlady/kernel/kernel.macho --report out/current/run96/analysis/early-source-alignment.json
python drivers/BootProgress/Test/early-alignment.py out/current/run96/prelink/kernel.prelinked.macho --report out/current/run96/analysis/early-prelink-alignment.json
python patches/run96/verify.py
```

默认关闭 `XNU_FAIRLADY_UI_DISPLAY_CHAIN`，本轮仅显式启用；它优先选择SB/BB/RB，
不因继承LSD_ACTIVITY宏又选回LS/IN。保留真实lsd I/O观察、独立Data空间线程、
故障/退出/panic优先级，HUD仍14行。三角色各显示身份、主线程、轮选worker。
同一已读取的栈快照保留四个发布pass，约20秒；`g`标识快照，b0/4/8/12分页，
只有同角色、同PID/slide/g的栈页才拼接，不能把跨代变化误认为同一条完整调用链。

格式化输入seed与Run95逐字节相同，未保存手机上一次运行的RAM内容。正确UEFI、
BootShim、DTB、trust、ADT、参数和根盘都不变；仍cpus=1、物理持久写入关闭。
无需重刷已安装的21H461 unixnu根盘。没有Apple用户态修改、返回值替身或seeding绕过。
