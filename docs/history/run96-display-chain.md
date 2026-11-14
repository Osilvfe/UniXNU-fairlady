# Run96：转回SpringBoard／backboardd首帧链路

## 依据与范围

Run95十一图已确认真实4 GiB RAM、1 GiB可写Data，约353秒仍有815 MiB可用、无已观察的lsd
fd写入错误。主线程已进入 `runServerMainRunLoop`，不再是之前初始化等待；SettingsStore ENOENT
是旧ACT。仍未验收全部seeding，且copy/retire/sample均0，因此不再把HUD留在LS/IN旧现场。

本轮是**定位版，不是首帧修复成功版**。保留4 GiB/1 GiB、cpus=1与真实安全策略，
将现有线程/进程采样器转向SpringBoard、backboardd、runningboardd，查当前真实等待依赖。
不创建数据库、不伪造服务成功、不把selector50的Unsupported改成成功。

## 源码变化

- `UiProcessProbe.c` 新增默认关闭的 `XNU_FAIRLADY_UI_DISPLAY_CHAIN`。仅本轮明确启用，
  在继承LSD_ACTIVITY配置时优先选择SB/BB/RB，不再错误落回LS/IN。仍按既有生命周期读取：
  try-lock采等待线程状态、引用线程/map、离开进程回调后读用户栈，保持16线程扫描上限与16帧上限。
- 前端保留一份已读取的六槽快照四个发布pass，标记 `g`，b0/4/8/12分别显示四帧。
  后台仍每约5秒尝试新采样；仅在下一组切换可见快照，避免每页来自不同瞬间/worker。
  worker轮选、非等待态不读栈、锁/读失败如实保留、线程/map释放不变。
  同一g表示同一份有界采样结果，不代表不同进程/线程被同时暂停或具备原子系统快照。
- 控制台应用Run95上的源码patch，更新RUN96及14行布局，保留顶部实际RAM行。
  常态为：copy摘要、ABI17、Data初始化、VAR容量、IO、SB三行、BB三行、RB三行。
  不再显示旧LS路径/ACT；lsd syscall/长时/I/O记录仍在内核，I/O首错可见，独立VFS查询线程不变。
- BB/SB/CM任一既有退出记录出现时，Data行优先换成真实UI退出次数/失败数；第三槽是CM，
  不误标为RB。捕获用户fault时切换到故障详情，panic仍冻结画面。RB本轮有进程/线程状态采样，
  没有新增或伪造RB专用退出hook。

内核只重编BootProgress.o、UiProcessProbe.o并完整链接/预链接。所有其他显示archive成员、
修正后的RPC对象、LsdStorageProbe、RamBlock及28个原始21H461组件原样复用。
正确Run36固件、trust、ADT、启动参数与1 GiB空白初始seed逐字节同Run95；根盘不重建。
复用的是初始seed，不是手机运行后的Data；每次仍重新在RAM完成205项初始var。

## 离线验收

- 实际冻结控制台ASan/UBSan：1216/960/360宽，首帧前14行可见，Data/VAR/IO/三组角色行，
  绘制区域边界、无变化不重画、copy门、BB/SB/CM退出标识、用户fault优先和panic冻结。
  真实RAM行像素解码分别验证4096/3584、4096/4096，非目标值硬编码。
- 实际冻结角色源ASan/UBSan：在LSD宏同时启用时只选SB/BB/RB，lsd/installd/helper不混入；
  六槽16帧、g1四页固定、g5更新、阻塞后台时1000次前端读取不阻塞/不新增用户内存读取，
  锁忙/读失败/角色消失、map/thread引用归还与启动幂等。
- 原SB/BB/RB及LS/IN模式回归通过，默认关闭新开关时行为兼容。三个真实RPC尾部仍观察并保留
  方法失败、过滤拒绝和成功原值。没有仅因诊断而修改设备方法返回值。
- 源内核与最终prelink MMU-off实际指令对齐通过。最终Android/FAT独立回读、正确固件链和签名尾、
  trust/seed/ADT/config与Run95相同、28原始组件不变、冻结源及复用对象摘要、archive成员均核验。

报告在 `out/current/run96/analysis/`，复跑入口见 `patches/run96/README.md`。
源内核SHA：`d960f9589a918ace39f74f71191656d81f06b76037b959a85b66c01118db085b`。
预链接SHA：`e74ce5063fb3c1b9c539bb0dcafe39b2e338dfe210c4afc4df86d2c0c724b71e`。
预链接五项运行资格仍未通过；离线结果不证明手机已启动UI、服务正常或新镜像已实测。

## 产物与采集

```text
artifacts/current/run96/UniXNU-fairlady-run96-display-chain-boot.img
90,165,248 bytes
SHA256 743450fb9a39375db51435bd4abe092c6ff0144268b257e630ea73ca212811dc
```

继续使用 `artifacts/current/run92/unixnu-root-21H461.img`，SHA256
`fd43ee7035ce185ce4215ac93fdc006fd784a54b3b7442e21457c226cbe03093`。
已安装时无需重刷unixnu，只有用户手动临时启动；本轮未操作手机：

```sh
fastboot boot artifacts/current/run96/UniXNU-fairlady-run96-display-chain-boot.img
```

1. 确认顶部 `RUN96 / 21H461`、`RAM=4096/4096M`，Data/VAR仍应是可写1 GiB、初始化205项。
2. 本轮HUD应有 `SB`、`BB`、`RB` 三组，而不是LS/IN/ACT。每组三行：PID/uid/映像基址/slide/g/状态/PC，
   主线程trap与帧，轮选worker的ordinal/trap与帧。`absent`仅表示这组冻结采样没找到，不直接判启动失败；
   状态字段里的0或n=0也可能是采样锁忙、运行态或无合适worker，不能解释为正常成功。
3. 三组出现并稳定后，最省事是录30–40秒完整HUD；约每5秒换b0/4/8/12，同角色同g才拼栈。
   g会周期更新；不要把不同g、不同启动的PID/slide或不同worker页混合。
4. 约两分钟仍有角色缺失，补一张完整HUD即可；若copy/retire/sample改变、出现EXIT/fault/panic，
   优先拍完整屏幕，不需再次盲等十几分钟。copy非零也不等于已出现非空白UI。

无SEP、无密码/数据加密保护、RAM Data重启丢失、物理持久写入关闭；签名/根认证/Sandbox不放宽。

## 实测补充：23:41视频

2026-10-29视频已取得g13和g17关键栈。早期SB等BKS显示连接、BB处于CAMetalContextCreate；
后期BB已到服务RunLoop，SB转入MCProfileConnection checkIn同步等待，仍无首帧。
因此不把Metal初始化当作持续瓶颈。输入、同版符号化、上游核对与下一版见
[Run97记录](run97-profiled-wait.md)，人工转录为 `patches/run96/hardware-20261029-2341.json`。
复跑 `python patches/run93/analyze-hardware.py --input patches/run96/hardware-20261029-2341.json`。
