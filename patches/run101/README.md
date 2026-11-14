# Run101：跟进ChronoServices服务端

Run100视频已取得两组完全相同的SB主线程16帧：CHSChronoServicesConnection订阅同步等待。
BB与LS主线程在RunLoop，仍无首帧，不能据此认定所有数据库seeding完成。
同版原始plist确认com.apple.chronoservices归属chronod；上游另有SB/chronod/liveactivitiesd等待链记录，
但本机运行时接收PID及chronod→liveactivitiesd尚未确认。见[Run100实测](../../docs/history/run100-post-uuid-ui.md)
及[本轮记录](../../docs/history/run101-chrono-chain.md)。

```sh
python patches/run101/build.py
python patches/run101/test.py
python drivers/BootProgress/Test/early-alignment.py out/current/run101/build/fairlady/kernel/kernel.macho --report out/current/run101/analysis/early-source-alignment.json
python drivers/BootProgress/Test/early-alignment.py out/current/run101/prelink/kernel.prelinked.macho --report out/current/run101/analysis/early-prelink-alignment.json
python patches/run101/verify.py
```

chrono-chain.patch记录相对Run100冻结probe的源码修改。默认关闭XNU_FAIRLADY_UI_CHRONO_CHAIN，
本轮显式启用，优先于POST_UUID等旧模式；精确选择SpringBoard/chronod/liveactivitiesd，HUD为SB/SW、CH/CW、LA/LW。
16线程/16帧、同g四页、try-lock、引用/map生命周期、后台读取和14行显示不变。
既有BB/SB/CM退出优先级不改，不把CH/CW或LA/LW误叫作这些退出角色。

只重编BootProgress.o/UiProcessProbe.o并完整重链接/预链接。正确Run36固件、4 GiB/1 GiB、21H461根盘、
平台UUID修复与开发种子保持；最终FAT的ADT/trust/seed/config和Run100逐字节相同，无需重刷unixnu。
没有停用identityservicesd/locationd/chronod、假服务成功、Setup标记、Apple指令fixup或签名放宽。
构建器拒绝覆盖发布产物。16:34视频已实测，仍无首帧：SB后期在MCProfileConnection checkIn，CH在ActivityKit的BSXPC请求，
LA在CoreDuetContext同步查询。转录hardware-20261030-1634.json；框架归属不等于确认IPC接收者。
后继../run102/沿上游Mach2查询设计增加真实接收PID/名称，保留三组，不盲禁用服务。
