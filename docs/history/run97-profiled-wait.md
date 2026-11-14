# Run97：沿SpringBoard的ManagedConfiguration同步等待查服务端

更新：2026-10-30。本轮根据Run96视频构建，现已分析Run97实测视频，仍无首帧；本地未操作手机。

## Run96视频结论

输入 `/home/osilvfe/Downloads/2026-10-29-23-41-14-995.mp4`，SHA256
`df5b41369b8f801497f16fd15ca488cfa14bf150e268a3b428768fd72e36d4e1`。
按时间提取关键帧并处理旋转元数据，原视频未改动；独立符号化记录在
`out/current/run96/analysis/hardware-20261029-2341.json`，人工转录在 `patches/run96/`。
使用本次slide=`0x0f080000`、SB27/BB57/RB26，重新核验原始main/symbols UUID与签名代码页。

- 约18至104 alive秒一直4 GiB RAM、Data初始化205项成功；末尾VAR仍862096/1048576 KiB可用，
  ro=0、e=0，已观察lsd I/O fail=0。copy/retire/sample仍0，没有可见panic或首帧。
- g13四页：SB主线程经BKSSystemShellService激活/FBSystemShell初始化，等待显示服务；
  BB主线程栈包含 `CAMetalContextCreate`、`CA::WindowServer::AccelServer::renderer()`、
  `CAWindowServer _detectDisplays`。这是本次早期状态，不能只看这一组就判断永久GPU阻塞。
- g17四页：BB已在CFRunLoop消息接收，RB也在服务循环。**后半段已越过前述Metal初始化采样点。**
- SB后期栈明确包含 `NSXPCCONNECTION_IS_WAITING_FOR_A_SYNCHRONOUS_REPLY`、
  `MCProfileConnection checkIn +0x38`、`checkInIfNeeded +0x3c`、`userMode +0xc`。
  更深处有SpringBoard场景连接/配置相关近邻符号，但本工具不保证精确函数边界，
  不据此宣称场景连接完成或图像已提交。g17第12帧无法可靠辨读，明确缺项而不猜地址。

当前应查ManagedConfiguration服务端及其实际依赖，而不是回到LS旧SettingsStore错误、
禁用Metal或伪造GPU。原版LaunchDaemon plist核对为：

```text
Label: com.apple.managedconfiguration.profiled
ProgramArguments: /usr/libexec/profiled
UserName: mobile
MachServices: com.apple.managedconfiguration.profiled / ...profiled.public
```

这支持选择profiled作为下一观察对象，不等于已经从IPC端口确认接收PID，也没有证明CFPreferences
就是本次服务端根因。90秒视频只是早期过程，不将一个同步调用样本当作永久死锁。

## 上游核对与取舍

核对[13T记录](https://github.com/IssacL04/UniXNU-Pagani_SM8750/blob/main/STAGE6.md)及同版sheng参考。
13T已进入UI，但其组合还包含额外服务策略、migration/Setup偏好和四项受限定的内存页兼容修改；
本轮没有整套照搬，尤其不跳过Setup、不关闭ManagedConfiguration、不降低签名/数据保护校验。
参考sheng已有configd/nehelper/profiled/SpringBoard的定向观察与等待链跟随入口，提供调查方法，
不是本机缺陷已被同一补丁解决的证据。

下载的13T README、STAGE6、prepare-ram-data脚本Git blob均核对匹配git tree
`cdd273d72a1e3a08f118e1fb69b39ed18c3bc929`，参考副本和摘要保存在Run96分析目录。
现有轻量角色探针继续使用本机已验证的引用/map生命周期，不混入sheng板级设备或原始用户态地址。

## 本轮源码与验收

- 新增默认关闭的 `XNU_FAIRLADY_UI_PROFILED`。仅本轮显式启用，角色为SB/SW、PD/PW、CF/CW。
  SB和profiled持续选择；cfprefsd按四个发布pass的组交替选择uid0和501，身份行显示实际uid，
  不把两个不同服务进程混成同一份栈。profiled的mobile身份来自原版任务配置，不强制假设root。
- 沿用Run96四pass冻结/四页/g代号、16线程扫描与16帧上限、等待态采样、try-lock、引用归还、
  后台用户内存读取和前端非阻塞快照。CF服务选择在一组四页内稳定，不随页面切换。
- 控制台只更新RUN97；保持copy/ABI、Data/VAR/IO、三组角色，共14行。既有BB/SB/CM退出和
  用户fault/panic优先级不变；未新增PD专用退出hook，不将未捕获解释为正常。
- 只重编BootProgress.o/UiProcessProbe.o并完整链接/预链接。正确Run36固件、BootShim/DTB、
  trust、ADT、参数、1 GiB初始seed、28个原始组件及根盘不变，cpus=1、物理持久写入关闭。

ASan/UBSan直接执行本轮冻结源，验证SB/profiled角色、root/mobile CF隔离与交替、四页一致、
锁/读失败、角色消失、引用平衡、阻塞后端期间1000次前端读取不阻塞。原Run96显示模式与旧LS/IN、
14行绘屏/故障/panic/真实RPC返回/独立RAM显示回归通过。源内核与最终prelink MMU-off对齐通过；
最终Android/FAT独立回读、固件/trust/seed/ADT/config同Run96、archive非probe成员和复用摘要均核对。
生产编译命令核验两个显式开关，未只在宿主测试中启用新模式。
历史验证以各轮冻结源和发布时摘要为准，不再要求Run96的冻结probe等于已经演进至Run97的工作源；
冻结源摘要、实际编译命令、archive成员及内核镜像校验没有放宽。

源内核SHA：`94c04cd054a0c07d88db88dfc200b4a529dd6c1552091bd0216ed77eb68a24a6`。
预链接SHA：`21ea07e78dfaf024e9263f0c986372d3ea0b93b1a22b3f577dec8c46f3a77d41`。
报告/冻结源在 `out/current/run97/`；复跑见 `patches/run97/README.md`。
以上为发布时的离线验收，实测补记见下。预链接五项运行资格仍为false，不宣称首帧已修好。

## 产物与测试

```text
artifacts/current/run97/UniXNU-fairlady-run97-profiled-wait-boot.img
90,165,248 bytes
SHA256 864f1c6950f571631e4e1cf16cc42ca6688807071369edb092a293393d04d2af
```

仍配 `artifacts/current/run92/unixnu-root-21H461.img`，SHA256
`fd43ee7035ce185ce4215ac93fdc006fd784a54b3b7442e21457c226cbe03093`；已安装时无需重刷unixnu。

```sh
fastboot boot artifacts/current/run97/UniXNU-fairlady-run97-profiled-wait-boot.img
```

确认RUN97与4096/4096M。**运行约90秒后录约一分钟完整HUD**，重点SB、PD、CF三组；
CF的u=0和u=501交替出现是预期行为，分别保留一组完整g的b0/4/8/12，不拼跨g/uid/worker。
CF absent只是该组选择的uid未找到；PD absent也不是服务不存在/被禁用的充分证据。
若SB已不在checkIn，直接采新栈，不坚持旧结论；EXIT、IOERR、panic或copy变化优先拍全屏。
Data仍仅驻RAM、重启丢失，无SEP/密码/数据加密保护，不写入旧物理overlay。

## 实机补记：2026-10-30 11:00视频

输入`/home/osilvfe/Downloads/2026-10-30-11-00-24-176.mp4`，时长103.8101秒、262,770,675字节，SHA256
`2d76ebe5938f50888aa53f66040459d64e329d12bfecb73af860f793a325a847`。
关键帧在`out/current/run97/analysis/video-1100/`；人工转录为
`patches/run97/hardware-20261030-1100.json`，原版21H461 main/symbols UUID和签名代码页重新校验后，
符号化输出为`out/current/run97/analysis/hardware-20261030-1100.json`。
本次slide=`0x0a704000`、SB27/profiled134/root cfprefsd92，不能沿用Run96的slide。

- 已读关键帧覆盖alive=0x33至0x8f（51–143秒），不是十几分钟的长时死锁证明。
  RAM=4096/4096M、Data s4/e0/init205/W=OFF，末尾可用850012/1048576 KiB、ro=0；
  已观察lsd写3835次、同步24次、fail=0。copy/retire/sample n仍0，关键帧未见panic或非空白首帧。
- SB g21四页再次取得`MCProfileConnection checkIn +0x38`、`checkInIfNeeded +0x3c`、`userMode +0xc`
  和NSXPC同步回复等待。g17的SW8也等checkIn，调用方是FBSProfileManager的managedAppIDs读取。
  M=4/pc=0只代表未采到合格等待现场，不能认定主线程消失或退出。
- PD以uid501/PID134出现。g17和g25两组完整16帧主栈相同：
  `NEProfileIngestion loadConfigurationsForceReloadFromDisk`→`NEConfigurationManager loadConfigurations...`
  →`getCurrentIndexWithCompletionHandler:`→`NEHelper sendRequest:responseHandler: +0x110`
  →dispatch/XPC同步等待。两次采样约隔40秒，支持查NetworkExtension服务端，尚非永久死锁证明。
- PW2 g17有libmis相关同步等待，主程序帧/部分符号缺失，保持未解析，不猜接收服务。
  CF root采到syscall410（同版表为sigsuspend_nocancel，并非kevent），仅一帧、unwind e=3，
  这是回溯终止，不是cfprefsd服务错误；本条在Run98审计中更正系统调用名称。
  uid501组absent不足以认定服务故障，目前没有直接证据将CFPreferences设为主因。
- 同版原始nehelper plist确认Label/MachService=`com.apple.nehelper`、Program=`/usr/libexec/nehelper`；
  configd声明SystemConfiguration服务。三个plist/程序仅抽取到分析目录，未改根盘或任务配置。
  **尚无Mach端口确认的实际接收PID，也没有证明nehelper→configd这一跳。**

近邻符号不保证函数边界；主程序帧保持未解析，场景配置栈不等于首帧或Setup完成。
SW6的一处转录地址已对照视频更正，不用不完整符号推导根因。
当日重取13T STAGE6 SHA256仍为`16804ac42ea803cf03ba421249e70b638ba7ebaa4b1a1ba4f8eacd54988237bf`，
与上轮副本一致。后继[Run98](run98-network-chain.md)转查PD/NE/CD，不改服务行为，无需补拍Run97。
