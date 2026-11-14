# Run103：原生reply关联＋SwapEnd提交路径

Run102后期大多是receive-only/e5，单看残留remote字段不能确认CH/LA的下游；同时新版尚未重现旧版的空白提交闭环。
本轮同时解决这两个观测缺口，不停服务、不恢复iOS16转换桥，也不伪造空白帧来增加计数。
见[本轮记录与HUD字段](../../docs/history/run103-reply-swap.md)。

```sh
python patches/run103/build.py
python patches/run103/test.py
python drivers/BootProgress/Test/early-alignment.py out/current/run103/build/fairlady/kernel/kernel.macho --report out/current/run103/analysis/early-source-alignment.json
python drivers/BootProgress/Test/early-alignment.py out/current/run103/prelink/kernel.prelinked.macho --report out/current/run103/analysis/early-prelink-alignment.json
python patches/run103/verify.py
```

默认关闭XNU_FAIRLADY_UI_REPLY_PEER和XNU_FAIRLADY_SWAP_PATH，仅本轮显式启用。
reply-peers.patch相对Run102冻结probe；swap-path.patch相对before/FairladyDisplay.cpp，
native-wire.patch相对原Native17Wire.cpp。SwapPathTrace.h为新纯观察头，设备源码与冻结副本均保留。

匹配XNU已有special-reply PID及端口关联，因此优先复用，不给全系统Mach发送热路径加hook。
e6/e7/e8分别是原生reply服务PID、reply链接目标、SYNC_WAIT目标，仍保留e5候选，不把它强改成功。
原SB/CH/LA三组、16帧四页和14行HUD不变；第二行改为SW5的c/l/d/e、两处rc和验证计数。

只重编BootProgress/UiProcessProbe/FairladyDisplay/Native17Wire四对象并完整链接/预链接。
新adapter宏关闭的控制编译与Run102发布adapter仅差panic源码行号的一条MOV，其余__text字节相同；
修改前冻结源的控制编译则与旧对象完全相同。实际原生17显示分派指令测试通过，没有为比较修改任何对象字节。
原GOP后端、bindings、IOUserClient93对象和28原版组件保持；正确Run36固件、UUID输入、4 GiB/1 GiB、
最终ADT/trust/seed/config及同一21H461根盘保持，无需重刷unixnu。
19:21视频已实测：SW5四阶段和验证计数均0，仍无首帧；SB取得chronod/e8，CH/LA仍无可识别普通接收PID。
两组完整主栈分别重复，后续应区分端口转交/服务check-in；不声称修好首帧或进入Hello，构建器拒绝覆盖发布镜像。

```sh
python patches/run93/analyze-hardware.py --input patches/run103/hardware-20261030-1921.json
```

hardware-20261030-1921.json保留人工转录，analysis/同名报告保留原缓存签名、UUID、帧哈希及符号化结果。
本次仅分析，无Run104，无需继续补拍Run103；原发布源码快照与boot不变。
