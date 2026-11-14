# Run101：ChronoServices服务端与相近依赖定位

更新：2026-10-30。源码构建和离线验收通过；16:34实机视频已分析，仍无首帧。分析/构建端未操作手机。

## 依据与范围

[Run100视频](run100-post-uuid-ui.md#实机补记2026-10-30-1559视频)后期两组SB完整16帧相同，
等待CHSChronoServicesConnection的_subscribeToExtensions同步调用；BB/LS主线程已在RunLoop，仍无首帧。
同版原始com.apple.chronod.plist发布com.apple.chronoservices；运行时接收PID尚未确认。
13T上游记录相近的SB/chronod/liveactivitiesd等待链，但不是本机禁用identityservicesd/locationd的充分证据。
因此本轮直接跟进服务端，保留SB对照；liveactivitiesd为上游支持的候选，不预设已证明这一跳。

## 源码变更

- 默认关闭XNU_FAIRLADY_UI_CHRONO_CHAIN，本轮显式启用，优先于POST_UUID/NETWORK_CHAIN/PROFILED等旧模式。
  精确匹配SpringBoard、chronod、liveactivitiesd，显示SB/SW、CH/CW、LA/LW，UID来自实际进程。
- 保持三个角色的主线程/候选worker、16线程扫描上限、16帧、四pass冻结和b0/4/8/12四页，HUD仍14行。
  不暂停进程；task/scheduler try-lock、引用平衡和后台读用户映射沿用，前端不等待采集。
- 只重编BootProgress.o与UiProcessProbe.o并完整链接/预链接；原28组件、所有复用输入及其他显示archive成员保持。
  既有BB/SB/CM异常/退出优先级不改变，不把新增CH/LA标签当新退出探针。
- 正确Run36固件链、原生UUID字段及开发身份种子、4 GiB owned RAM/1 GiB RAM Data、cpus=1、21H461根盘均不变。
  最终FAT的ADT/trust/seed/config与Run100逐字节相同；没有服务禁用、假RPC、Setup标记、Apple指令fixup或签名放宽。
  物理Data写入关闭，重启丢失，无SEP/密码/数据加密保护；开发ECID不是真实硬件读值或跨设备唯一身份。

## 离线验收

ASan/UBSan直接执行冻结probe，覆盖三角色精确选择、排除旧角色及相似名字、所有继承角色宏同时启用时的优先级，
同g四页、引用平衡、读失败、busy/try-lock失败和缺样；后台阻塞时1000次前端读取不等待。
全部旧角色模式、原生UUID ARM源码分支、ADT参数及真实renderer/RPC返回回归通过。
14行、宽度边界、真实RAM行和故障/退出/panic优先级通过；源内核和最终prelink的实际ARM64 MMU-off对齐通过。
独立Android/FAT回读确认原固件/DTB/封装、平台UUID字段、trust/seed/ADT/config、28原组件和复用输入摘要。
源码patch对冻结前后probe双向检查通过；Run100旧成品验证回归通过。五项预链接运行资格仍false。

源内核SHA256：41c3213d25380918ed6f939a0ead4111c8321151119e3248c00b31241397b4e8。
预链接SHA256：5ff157c1e8b4d2b1a9c51b05f76389dbc1dd57ac507cf89f0a775e7f4059a9fb。
冻结源码、实际命令、对象和报告在out/current/run101/，不是仅修改旧内核字节。

## 产物与观察

```text
artifacts/current/run101/UniXNU-fairlady-run101-chrono-chain-boot.img
90,165,248 bytes
SHA256 1d5958ceea95c171903701e011ff808bf32af7c12d48ae8284ee88463cb2a649
```

仍配Run92的unixnu-root-21H461.img，已安装**无需重刷unixnu**。

```sh
fastboot boot artifacts/current/run101/UniXNU-fairlady-run101-chrono-chain-boot.img
```

确认RUN101/21H461、RAM=4096/4096M。启动约90秒后录一分钟完整HUD，重点SB、CH、LA三组及copy/retire/sample。
同角色/PID/g的b0/4/8/12才能拼栈，worker序号也需一致；不同角色不是原子采样。
absent/M=4/pc0不能单独解释成退出或崩溃；candidate worker不一定就是处理该请求的线程。
出现EXIT、panic、copy变化或非空白图像优先记录全屏；不需再补拍Run100。
本轮只是缩小服务等待链，不承诺已解决首帧或即将出现Hello。

## 实机补记：2026-10-30 16:34视频

输入/home/osilvfe/Downloads/2026-10-30-16-34-15-860.mp4，121.364812秒、307,096,323字节，SHA256
2b63259baac9e507aeff5989dd8e0bc6dfe61524f2e2ef42c13c1f223f77d16f。
fps=1/5提取24个编号样本，frame编号不是精确原视频秒数。关键帧及放大图在out/current/run101/analysis/video-1634/，
转录patches/run101/hardware-20261030-1634.json，符号化out/current/run101/analysis/hardware-20261030-1634.json。
原版21H461 main/symbols UUID和代码页签名重新核对。本次slide=0x01c34000，SB27/CH96/LA100，均uid501。

- 索引帧alive=0x2d至0x9d（45–157秒），4 GiB/1 GiB、Data s4/e0/init205/W=OFF。
  末尾可用850080/1048576 KiB、ro0，lsd写3835次/0x185fe7c字节/同步24次/fail0。
  copy/retire/sample n仍0，索引帧未见panic或非空白图像。
- g25（frame17–20）与g29（frame21–24）的SB、CH、LA各自主栈分别完全相同，均有同代16帧。
  SB在NSXPC同步等待 → MCProfileConnection checkIn/checkInIfNeeded/userMode → PBUIWallpaperConfigurationManager init →
  SpringBoard _completeStartupAfterMainSceneConnect。不是本次已确认仍在ChronoServices订阅的证据。
- CH主线程在BSXPCServiceConnectionMessage同步调用，深层地址归属ActivityKit。
  Swift局部符号很稀疏，若只有远距离block_copy_helper/memcpy近邻符号或没有符号，不能当成实际阻塞函数名。
  ActivityKit归属支持跟进Session服务，但仍未由本次样本证明实际IPC接收PID或CH→LA。
- LA主线程在NSXPC同步等待 → _CDClientContext objectForContextualKeyPath:synchronous:responseQueue:withCompletion: →
  objectForContextualKeyPath，后续归属SessionPushNotifications/SessionCore；这是CoreDuetContext请求等待的证据，
  不是已证明coreduetd、identityservicesd或locationd某个进程为根因。
- CH的CW3 g29候选worker也在同步请求；候选worker不一定正在处理观察到的主线程请求。
  g9是较早BKS显示初始化样本，不能把它说成后期固定等待或已经进入服务RunLoop。

Run99的CD/PD RunLoop只证明那次采样越过旧等待，不证明所有后续启动或后来发起的MC请求都已完成。
本次不撤销已核对的UUID输入，也不据此认定UUID修复回退；需要真实IPC接收者来区分依赖链与启动时序。
所有角色非原子采样，重复栈不证明永久死锁。原始主程序帧继续未解析，不伪造LS完成或Setup状态。

放大原图纠正初次转录中CH和LA各漏一位的地址。共用分析器现在拒绝低于4 GiB、超过39位用户范围或未4字节对齐的LR，
避免错误转录默默落成未解析地址；全部既有21H461转录通过新范围检查。

## 后继

Sheng固定08cde20edc3254ed6f7df8d0f5384fb887786e8f的BootUiTraceProbe.c已有Mach2接收者查询方案。
[Run102](run102-mach-peers.md)沿此设计，在相同SB/CH/LA样本中增加接收PID/名称和明确失败码，
只读查询、保留14行，不继续凭框架名猜daemon或照搬整套服务禁用。当前视频足够，不需重拍Run101。
