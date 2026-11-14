# Run98：沿profiled的NetworkExtension请求查nehelper/configd

Run97视频取得profiled两组相同NEHelper同步等待栈，SB仍等ManagedConfiguration。
Run98的11:38视频进一步确认configd持续t=142/gethostuuid，实际ADT缺UUID输入；
转录见hardware-20261030-1138.json，后继../run99/补齐生成器和打包字段，保留同一组HUD。
本轮仅改三个观察角色为profiled/nehelper/configd，不宣称已修复服务或首帧。
保留正确Run36固件、4 GiB RAM/1 GiB RAM Data、21H461根盘和14行HUD；无需重刷unixnu。
见[Run97实测补记](../../docs/history/run97-profiled-wait.md)及[本轮记录](../../docs/history/run98-network-chain.md)。

```sh
python patches/run98/build.py
python patches/run98/test.py
python drivers/BootProgress/Test/early-alignment.py out/current/run98/build/fairlady/kernel/kernel.macho --report out/current/run98/analysis/early-source-alignment.json
python drivers/BootProgress/Test/early-alignment.py out/current/run98/prelink/kernel.prelinked.macho --report out/current/run98/analysis/early-prelink-alignment.json
python patches/run98/verify.py
```

`network-chain.patch`记录相对Run97冻结probe的源码差异。默认关闭的
`XNU_FAIRLADY_UI_NETWORK_CHAIN`仅本轮启用，优先于旧PROFILED、DISPLAY_CHAIN、LSD选择器。
PD/PW、NE/NW、CD/DW按精确进程名匹配，UID来自实际进程。保留16线程/16帧上限、try-lock、
引用/map生命周期、后台读取、四pass冻结和非阻塞前端。没有服务禁用、假回复或配置、签名放宽、Setup跳过。

冻结源/实际命令/对象/重链接/28组件预链接和报告在`out/current/run98/`。
仅重编BootProgress.o、UiProcessProbe.o；其余输入、根盘及工厂空seed复用，拒绝覆盖成品。
工厂seed复用不保留上次手机的RAM Data；本轮仍仅RAM可写、重启丢失。
