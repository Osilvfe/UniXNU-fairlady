# Run102：直接显示Mach2 IPC接收者

Run101已实测SB的MCProfileConnection、CH的ActivityKit/BSXPC、LA的CoreDuetContext同步等待，仍无首帧。
框架名称不能独立确认接收daemon或完整死锁链。本轮沿固定Sheng BootUiTraceProbe.c的lookup_peer设计，
在原SB/CH/LA三组直接观察Mach2端口接收者，减少后续逐个猜进程的轮次。
见[本轮记录](../../docs/history/run102-mach-peers.md)及[Run101实测](../../docs/history/run101-chrono-chain.md)。

```sh
python patches/run102/build.py
python patches/run102/test.py
python drivers/BootProgress/Test/early-alignment.py out/current/run102/build/fairlady/kernel/kernel.macho --report out/current/run102/analysis/early-source-alignment.json
python drivers/BootProgress/Test/early-alignment.py out/current/run102/prelink/kernel.prelinked.macho --report out/current/run102/analysis/early-prelink-alignment.json
python patches/run102/verify.py
```

默认关闭XNU_FAIRLADY_UI_MACH_PEER，本轮显式启用；mach-peers.patch记录相对Run101冻结probe的源码差异。
保持精确SB/CH/LA选择、16帧/16线程、同g四页、try-lock、引用/map生命周期和14行HUD。
主行to=PID/名称后的e是IPC查询状态；worker为to=PID/状态，名称最多15字符。e5只是receive-only参数候选，不能当发送因果边。
查询及名称解析只在独立采集worker中，持有引用的IPC space在查询后归还，端口解锁后才查进程名；前端不遍历IPC。

原生Mach2 ABI、查询函数条件已与匹配XNU源码核对；ASan/UBSan覆盖六种状态、引用、端口锁及阻塞隔离。
正确Run36固件、UUID修复、4 GiB/1 GiB和同一21H461根盘不变，最终FAT的ADT/trust/seed/config等于Run101。
无需重刷unixnu；没有禁用服务、假回复、用户态指令fixup或签名放宽。

ADB取得17:08视频，实测仍无首帧：SB两组完整栈在Chrono订阅，CH在ActivityKit/BSXPC，LA在CoreDuetContext。
早期SB/CH的to=1/launchd e0有效；后期SB为to=97/chronod e5，CH/LA为-1/e5，不能据此确认完整发送链。
仅采等待寄存器的方式不足以恢复接收阶段的下游目标；下一步应在原生发送时记录目标/关联，不把e5改当e0。
证据hardware-20261030-1708.json及同轮文档已补记；本次未修改镜像或操作15T测试机。
