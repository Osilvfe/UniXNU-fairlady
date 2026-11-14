# Run100：保留UUID修复，回到SB/BB并观察lsd

Run99实测configd已在RunLoop、不再是gethostuuid；profiled主线程也离开NEHelper同步等待。
nehelper的g17 worker取得LSCopyServerStore等待，但尚未证明持续LS阻塞或所有服务请求完成。
因此保留原生UUID输入修复，改为SB/BB/LS三组，不退回缺少平台字段的Run96。
见[Run99实测](../../docs/history/run99-platform-uuid.md)及[Run100记录](../../docs/history/run100-post-uuid-ui.md)。

```sh
python patches/run100/build.py
python patches/run100/test.py
python drivers/BootProgress/Test/early-alignment.py out/current/run100/build/fairlady/kernel/kernel.macho --report out/current/run100/analysis/early-source-alignment.json
python drivers/BootProgress/Test/early-alignment.py out/current/run100/prelink/kernel.prelinked.macho --report out/current/run100/analysis/early-prelink-alignment.json
python patches/run100/verify.py
```

post-uuid.patch记录相对Run99冻结probe的源码差异。默认关闭的XNU_FAIRLADY_UI_POST_UUID仅本轮启用，
优先于继承的NETWORK_CHAIN、PROFILED和LSD模式。角色SB/SW、BB/BW、LS/LW精确匹配进程名，UID仍来自实际进程。
同代四页、16线程/16帧、try-lock、引用/map生命周期、后台读映射和非阻塞前端均不变，HUD仍14行。
实际生产命令与冻结源码、对象及报告在out/current/run100/；构建器拒绝覆盖内核/boot。

只重编BootProgress.o/UiProcessProbe.o并完整重链接/预链接。ADT、trust、seed、config与Run99最终FAT逐字节一致，
正确Run36固件、4 GiB/1 GiB、21H461根盘和28原始组件保持，无需重刷unixnu。
没有服务禁用、假回复、UUID常量资源、Setup标记、用户态指令fixup或签名放宽。

15:59视频已实测：SB两组完整16帧均在CHSChronoServicesConnection订阅同步等待；BB和LS主线程在RunLoop，
仍无首帧。转录见hardware-20261030-1559.json；不能据此认定全部seeding完成或已确认IPC接收PID。
后继../run101/保留UUID修复，跟进SB/chronod/liveactivitiesd；不照搬上游整套服务禁用。
