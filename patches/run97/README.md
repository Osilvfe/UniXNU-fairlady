# Run97：ManagedConfiguration 同步等待的服务端

Run96视频已区分早期Metal初始化与后期MCProfileConnection同步等待。本轮保留4 GiB RAM、
1 GiB RAM Data、正确固件和14行HUD，只将角色选择改为SB/profiled/cfprefsd，已分析实测视频。
详见[本轮记录](../../docs/history/run97-profiled-wait.md)，不是已修好服务或首帧。

11:00视频中SB仍等checkIn，profiled两组完整主栈均等NEHelper同步回复；CF无直接阻塞证据。
人工转录见`hardware-20261030-1100.json`，由`../run93/analyze-hardware.py --input`符号化。
后继`../run98/`转查profiled/nehelper/configd，不将configd认作已确认根因。

```sh
python patches/run97/build.py
python patches/run97/test.py
python drivers/BootProgress/Test/early-alignment.py out/current/run97/build/fairlady/kernel/kernel.macho --report out/current/run97/analysis/early-source-alignment.json
python drivers/BootProgress/Test/early-alignment.py out/current/run97/prelink/kernel.prelinked.macho --report out/current/run97/analysis/early-prelink-alignment.json
python patches/run97/verify.py
```

默认关闭 `XNU_FAIRLADY_UI_PROFILED`，仅本轮与DISPLAY_CHAIN一起显式启用。
SB/PD持续采样，CF按四pass组交替选择uid0或501；同组不混入另一个cfprefsd。
每组仍为身份/主线程/轮选worker三行，g标识同一份已读取的16帧快照，b0/4/8/12分四页。
保持try-lock、引用生命周期、后台读用户映射和非阻塞前端；没有服务禁用、空数据库或虚假回复。

Run96冻结源为直接前驱，复用其全部非probe显示成员和所有其他链接对象。seed/trust/ADT/config
与Run96逐字节相同；原始21H461根盘不变，无需重刷unixnu。源码、报告和命令保存在
`out/current/run97/`，拒绝覆盖已发布镜像。
