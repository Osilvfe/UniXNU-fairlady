# Run100：UUID修复后的显示与LaunchServices现场

更新：2026-10-30。离线验收通过；15:59视频已分析，SB后期等待ChronoServices。分析/构建端未操作手机。

## 依据

Run99视频已取得configd和profiled的完整RunLoop栈，越过Run98的gethostuuid和NEHelper主线程等待。
仍无copy/retire/sample，不能从这两个主线程RunLoop推断SpringBoard/backboardd已完成启动。
nehelper g17 worker在LSCopyServerStore同步请求中，后续选中worker转为配置文件打开；不将单次LS栈当持续死锁。
见[Run99实测补记](run99-platform-uuid.md#实机补记2026-10-30-1514视频)。

下一步直接采SB/BB及有客户端等待证据的lsd，不继续盲等PD/NE/CD、不重刷同版根盘，
也不因旧样本退回早期Metal初始化、关闭LS或伪造数据库完成。
重新下载的13T STAGE6摘要与上一轮相同，没有新的同根因修复可直接替换。

## 源码和不变项

默认关闭的XNU_FAIRLADY_UI_POST_UUID，精确选择SpringBoard/backboardd/lsd，显示SB/SW、BB/BW、LS/LW。
该模式优先于继承的NETWORK_CHAIN/PROFILED/LSD选择器；只是观察对象变更，不影响服务本身。
仍为14行、同g的b0/4/8/12、16帧上限、16线程扫描、轮选worker、try-lock、引用/map归还与后台读取，前端非阻塞。
既有BB/SB/CM退出/故障/panic优先级不变，不把缺样、M=4或absent解释成退出。

完整继承Run99平台UUID字段及开发种子，不是恢复旧Run96镜像；同版软件身份、物理compatible和原生17接口保持。
最终FAT的ADT、trust、工厂空seed、config逐字节等于Run99，28原始组件及所有复用对象摘要核对。
正确Run36固件/BootShim/DTB、4 GiB owned RAM、1 GiB RAM Data、cpus=1、21H461根盘均不变。
没有用户态指令补丁、禁用服务、假RPC/UUID资源、Setup完成标志或签名放宽。物理Data写入关闭，重启丢失，
无SEP/密码/数据加密保护；沿用开发种子，不声称真实硬件ECID或跨设备唯一身份。

## 离线验收

ASan/UBSan执行本轮冻结probe，验证SB/BB/LS精确角色选择、同代四页、引用平衡、锁/读取失败、缺样，
并同时启用全部旧角色宏检查优先级；后台阻塞时1000次前端读取不阻塞。旧各模式和原生UUID源码分支回归通过。
实际14行renderer/RPC返回、故障/退出/panic、1216/960/360宽度边界和真实RAM显示通过。
源内核与最终prelink的实际ARM64 MMU-off对齐通过；Android/FAT独立回读、原固件链、同Run99的ADT/trust/seed/config，
原始28组件、所有复用摘要、非probe显示archive成员均核对。源码patch对前后冻结probe双向检查通过。
五项预链接运行资格仍false，离线通过不等于UI、LS初始化或本轮硬件验收通过。

源内核SHA256：a30757c659e6d9476a20d8b6c77cb83629d2dfc4ce2a5b560a4bfac831455115。
预链接SHA256：c2729c3f1e8544da134fba8e8b512d9923c36be69b85ae40475859607961d848。
源码、命令、对象与报告位于out/current/run100/。

## 测试

```text
artifacts/current/run100/UniXNU-fairlady-run100-post-uuid-ui-boot.img
90,165,248 bytes
SHA256 66e474e3f243dda9c8085b98ed6c9a830a07f82a4d8d07bf739e8e602be633b3
```

仍配Run92同一份unixnu-root-21H461.img，已安装无需重刷unixnu。

```sh
fastboot boot artifacts/current/run100/UniXNU-fairlady-run100-post-uuid-ui-boot.img
```

确认RUN100/21H461和RAM=4096/4096M。约90秒后录一分钟完整HUD，重点SB/BB/LS三组及copy/retire/sample。
相同角色/PID/g的b0/4/8/12才能拼栈，worker序号也应相同；不同角色不是原子采样。
出现EXIT、panic、copy变化或画面变化优先记录全屏，不需补拍旧Run99，也不只凭计数变化认定非空白UI。

## 实机补记：2026-10-30 15:59视频

输入/home/osilvfe/Downloads/2026-10-30-15-59-32-537.mp4，120.649125秒、305,181,132字节，SHA256
ef09dfd52cf13a4c38ee7a4af7c8b3f3ecdefd40660e3bee208bcad877ebc78f。
每5秒关键帧在out/current/run100/analysis/video-1559/；转录为patches/run100/hardware-20261030-1559.json，
符号化为out/current/run100/analysis/hardware-20261030-1559.json，仍核对21H461原始cache页面签名、UUID和LR减4。
本次slide=0x0fb3c000，SB26/BB57/LS98；不沿用其他启动的slide/PID。

- 索引帧覆盖alive=0x31至0xa0（49–160秒），4 GiB/1 GiB、Data s4/e0/init205/W=OFF。
  末尾可用830856/1048576 KiB、ro0；lsd写3838次/0x1e57e7c字节/同步25次/fail0。
  copy/retire/sample n仍0，索引帧未见panic或非空白UI；ABI17旧sel50/rc=e00002c7不能单独认定根因。
- SB g25（视频80/85/90/95秒）与g29（100/105/110/115秒）均取得同代16帧，且两栈完全相同：
  libdispatch send-and-wait → BSXPCServiceConnectionMessage sendSynchronously →
  CHSChronoServicesConnection _subscribeToExtensions → CHSServerSubscription subscribeWithResult:error:。
  已不同于旧MCProfileConnection checkIn；重复样本支持持续等待，但不证明永久死锁或实际接收PID。
- BB g25主线程7帧在CFRunLoop；BW7的10帧在CA::WindowServer::IOMFBServer::thread_body。
  g9早期BKS/Metal初始化样本不能当后期持续GPU阻塞。
- LS g25主线程9帧在CFRunLoop、_runServerMainRunLoop和LSServerCleanEphemeralMobileContainersForFirstBoot。
  这不是所有数据库seeding完成的证明；LW缺样也不是没有工作线程。主程序帧继续保持未解析。
- M=4/pc0仅为当时runnable、未取得合格等待现场；不同角色不是原子采样，近邻符号不保证精确函数边界。

## 上游与同版服务核对

[13T STAGE6](https://github.com/IssacL04/UniXNU-Pagani_SM8750)固定本地记录
out/current/run99/analysis/video-1514/upstream-STAGE6.md，SHA256
16804ac42ea803cf03ba421249e70b638ba7ebaa4b1a1ba4f8eacd54988237bf，593行记录了同版参考的
SpringBoard/chronod/liveactivitiesd同步等待链，并涉及identityservicesd/locationd临时停用策略。
该文档明确没有在13T捕获相同栈；不能把它当作本机这些服务就是根因的证据，更不整套照搬八项停用。

只读提取21H461原版LaunchDaemon plist，确认com.apple.chronod发布com.apple.chronoservices，
可执行文件为ChronoCore.framework/Support/chronod；liveactivitiesd属于SessionCore，并非另一个Chrono服务别名。
原始文件摘要、Label、完整ProgramArguments和MachServices保存在video-1559/launch-services.json。
静态服务归属不等于运行时IPC接收者确认，也未证明chronod→liveactivitiesd这条边。
Sheng固定08cde20edc3254ed6f7df8d0f5384fb887786e8f的BootProcessProbe.c提供boot-ui-chrono/focus/follow诊断设计；
本机延续已有独立worker实现，不移植私有地址、板级寄存器或服务假回复。

后继[Run101](run101-chrono-chain.md)保留UUID修复和同一根盘，改采SB/CH/LA，直接收集服务端及相近下游现场。
当前视频已有两组完整SB栈，不需重拍或继续长时间等待Run100。
