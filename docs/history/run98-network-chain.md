# Run98：profiled下游的nehelper/configd

更新：2026-10-30。Run98实机视频已分析，取得configd的gethostuuid等待；本地未操作手机。

## 依据与边界

Run97取得SB的ManagedConfiguration同步等待，以及profiled的两组完整四页主线程栈：
`NEProfileIngestion loadConfigurationsForceReloadFromDisk`→NEConfigurationManager→
`NEHelper sendRequest:responseHandler:`→dispatch/XPC同步回复等待。
详见[Run97实测补记](run97-profiled-wait.md#实机补记2026-10-30-1100视频)。

原版21H461 plist确认nehelper提供`com.apple.nehelper`，configd提供SystemConfiguration服务。
**还没有从IPC端口证明实际接收PID，也没有证明nehelper正在等待configd。**
configd是下游候选而非既定根因；CFPreferences没有直接阻塞证据。
当日重取13T STAGE6与上轮固定副本完全一致，未发现新的同根因补丁，不整套照搬上游服务停用策略。

## 源码与验收

- 默认关闭的`XNU_FAIRLADY_UI_NETWORK_CHAIN`，本轮显式启用；优先覆盖旧角色宏。
  PD/PW、NE/NW、CD/DW精确匹配profiled/nehelper/configd，UID来自实际进程。
- 保留16线程扫描/16帧上限、try-lock、引用/map生命周期、后台用户映射读取、四pass冻结及非阻塞前端。
  14行HUD、g与b0/4/8/12不变；无新退出hook，既有BB/SB/CM退出和故障/panic优先级不变。
- 仅重编BootProgress.o、UiProcessProbe.o，完整重链接/预链接。Run36固件/BootShim/DTB、trust、
  ADT、参数、4 GiB owned RAM、1 GiB工厂空seed、28原始组件、21H461根盘均不变；cpus=1。
  物理Data写入关闭，RAM Data重启丢失；无SEP、密码/数据加密保护。

没有禁用nehelper/configd、跳过Setup、补写假网络配置、伪造回复或更改签名校验；仍是定位版。
ASan/UBSan直接执行本轮冻结源，验证精确名称/UID隔离、继承宏优先级、四页同代、锁/读失败、
缺样、引用平衡及后台阻塞时1000次前端读取。旧SB/PD/CF、SB/BB/RB、LS/IN模式回归通过。
真实14行renderer在1216/960/360宽度的边界、变化抑制、Data/VAR/IO、异常/退出/panic和三条真实RPC返回通过。
源内核和最终prelink实际ARM64 MMU-off对齐通过；生产命令确认NETWORK_CHAIN/DISPLAY_CHAIN启用。
独立Android/FAT回读核对正确固件、同Run97的trust/seed/ADT/config、28组件及全部复用摘要。
显示archive除UiProcessProbe.o外成员完全一致；源码补丁与前后冻结源双向检查，旧成品不覆盖。

源内核SHA256：`d9d28ed85e3639281e36b32b7cfcff1d7af068c89fde580da58c86420d07c7bb`。
预链接SHA256：`3efe410a4895df64dc7ff48e542ae38479d912f427a6ed93724cd66aa3b342a0`。
报告在`out/current/run98/analysis/`；五项预链接运行资格仍为false，离线通过不代替实测。

## 测试

```text
artifacts/current/run98/UniXNU-fairlady-run98-network-chain-boot.img
90,165,248 bytes
SHA256 de2af16f6f307a0c770dc5f9686dbe8b968cbab408fa799d302f67114c113262
```

仍配`artifacts/current/run92/unixnu-root-21H461.img`，已安装无需重刷unixnu。

```sh
fastboot boot artifacts/current/run98/UniXNU-fairlady-run98-network-chain-boot.img
```

确认RUN98/21H461和RAM=4096/4096M。约90秒后录一分钟完整HUD，角色为PD/NE/CD，
不是SB/PD/CF。同角色/PID/g的b0/4/8/12才可拼接，worker序号也应相同。
NE/CD absent或M=4只代表未取得对应等待现场，不足以断言服务退出或禁用。
panic、EXIT、IOERR或copy/retire/sample变化优先记录完整屏幕；无需补拍旧Run97。

## 实机补记：2026-10-30 11:38视频

输入/home/osilvfe/Downloads/2026-10-30-11-38-02-004.mp4，121.218444秒、306,640,817字节，SHA256
23d0ea03722f591bd5f20dc480984ec59cefb6034f67515271f8f063e474753f。
关键帧在out/current/run98/analysis/video-1138/，人工转录为patches/run98/hardware-20261030-1138.json，
重新核验21H461原始main/symbols的UUID/代码页签名后，符号化输出out/current/run98/analysis/hardware-20261030-1138.json。
本次slide=0x0f24c000，PD131/NE110/CD37，不能沿用前一启动的slide或PID。

- 关键帧alive=0x33至0xa2（51–162秒），RAM=4096/4096M、Data s4/e0/init205/W=OFF；
  末帧850324/1048576 KiB可用、ro0、lsd fail0；copy/retire/sample n仍0，无关键帧panic/非空白UI。
- PD g17四页再次在NEHelper同步回复等待。NE主线程在CFRunLoop，不将主线程循环当作全部worker畅通。
- NW5 g17等SharedWebCredentials的trackingDomainInfoWithDomains同步调用；NW1 g25四页经
  NetworkExtension配置写入进入SystemConfiguration的wait_for_PreferencesMonitor。
  最近邻符号不保证精确函数边界，尚无Mach端口验证的接收PID，不宣称完整跨进程闭环已证实。
- CD g17与g25两组相同八帧、g33再采到相同前四帧，主线程持续t=142；同版表明确是gethostuuid。
  解析实际封装ADT，chosen没有chip-id/unique-chip-id。上游文档及本机原始XNU代码均说明这将阻止生成IOPlatformUUID。
- 同版表也纠正上一轮CF的410名称为sigsuspend_nocancel，不是kevent；不改变无直接CF阻塞证据的判断。

这是具体的平台输入遗漏，不是靠改变gethostuuid返回值绕过。后继[Run99](run99-platform-uuid.md)修复
生成器及打包输入，仍保留PD/NE/CD观察；其效果及图形首帧待实测，无需补拍本轮。
