# Run105：保留合法blank，按上游核对闲置熄屏

更新：2026-10-31。离线构建和验收通过；用户反馈画面持续显示，未提供时长或新录像。分析端未操作手机。
Run104发布物及其首次非空白首帧证据保留，不覆盖发布镜像或原源码快照。

## 录像已确定什么

最新13:49视频拍到非空白Enter Passcode锁屏，随后画面消失，只剩HUD。
消失后copy/retire=7/7、sample=B:0/n7、SW5 c/l/d/e=7/7/7/7、rc=0/0、V=7/7、why=5。
固定GOP后端源码中reason5接受无surface且各层disabled的blank；后端确实填黑，B表示该路径。
所以这次不是copy失败，why5也不是错误码。它解释画面如何被清除，但尚未证明为什么用户态请求blank。
未观察到panic/UI退出；不能仅凭这些有界观测认定所有服务正常，也不回追旧Chrono永久等待。
原视频、独立启动的PID/slide、转录和符号化见[Run104实机补记](run104-service-isolation.md#实机补记2026-10-31-1349视频成功blank已拍到)。

## 只引入三项上游偏好

来源：[13T prepare-ram-data.py，cdd273d7](https://github.com/IssacL04/UniXNU-Pagani_SM8750/blob/cdd273d72a1e3a08f118e1fb69b39ed18c3bc929/scripts/prepare-ram-data.py)。
固定下载的SHA256为fddf9fa5157d8f1eb9e0608eb052b9b2af030acd2b30aaabaae5f9d1b5881136；
副本在out/current/run104/analysis/upstream/pagani-prepare-ram-data.py。

在原207项输入后新增一个源码数据文件：

```text
/private/var/mobile/Library/Preferences/com.apple.springboard.plist
mobile:mobile (501:501), 0600
SBDisableAutoDim = true
SBDontDimOrLockOnAC = true
SBDisableIdleSleep = true
```

新计数208，plist为307字节，SHA256 e3533c87b24f1a6fcb077d9bc20ffcbe49e20945c73224afcf678fd76ed43a98。
原Preferences父目录必须为501:501、0755，原输入不得已含同名文件；不符即拒绝生成。
原205项、disabled.plist及空disabled.migrated的内容和权限全部保留。
VFS初始化仍执行原有挂载检查、禁止覆盖/跟随链接、元数据设置、fsync和逐字节读回，失败不宣告Data stage4。

不导入同函数内的BKNoWatchdogs、FBLaunchWatchdogExceptions、Setup完成标记、migration或managedconfiguration配置。
不拦截合法blank、不保留旧图冒充新帧、不假造解锁/服务回复；锁状态与SEP支持没有改变。
这三项只是有上游依据的实验，不能保证当前SpringBoard已读取或支持所有偏好。

## 构建与离线验收

- 只重编BootProgress.o的Run105标签及kern_exec.o中的initial-var源码数据，完整链接/预链接；
  kern_exec.c程序不变，整个显示archive与Run104逐字节相同，无二进制指令patch。
- ASan/UBSan实际执行208项初始化，逐项检查文件/目录/链接、内容/权限及失败路径；
  额外解析偏好plist，严格限定三项布尔值及mobile权限，不增加Setup或解锁标记。
- 读回实际链接内核的208项路径、target、mode、owner/group、offset/size/kind和payload；
  三项偏好也从内核符号指向的数据中解析，不以源码字符串存在代替实际编译验证。
- 原生17真实分派指令、renderer、14行HUD、异常优先级与既有探针回归通过。
  源内核/最终预链接的实际ARM64 MMU-off对齐、源码patch双向检查、Android/FAT回读和输入哈希通过。
- Run104旧成品验收通过；同一28个原版组件、早期安全初始化、ADT/trust/seed/config均保留。
  五项预链接运行资格仍false；离线通过不是偏好采用、持续显示或Hello的实机资格。

源码内核SHA256：3dccf319a607bb10871379a9cdde379d28419065efae6a8a155c1127e556383f。
预链接SHA256：b0debaf9780523f2114689da89b7a96652ba384bbb65b6a88572b32b6cd407d3。
源码、配方、补丁与依据归档到analysis/source-snapshot.tar.gz，带逐文件回读报告，不含私钥。
入口和完整离线命令见[patch说明](../../patches/run105/README.md)。

## 镜像与观察

```text
artifacts/current/run105/UniXNU-fairlady-run105-idle-display-boot.img
90,169,344 bytes
SHA256 ae6b8ee70a16e03140c8f61844b8ca5eac76bfad6036c07abb684df43bbdbf00
```

在设备仓库目录执行：

```sh
fastboot boot artifacts/current/run105/UniXNU-fairlady-run105-idle-display-boot.img
```

沿用artifacts/current/run92/unixnu-root-21H461.img，SHA256
fd43ee7035ce185ce4215ac93fdc006fd784a54b3b7442e21457c226cbe03093；已装同版根盘则无需重刷unixnu。
正确固件仍来自固定Run36，cpus=1、4 GiB真实owned RAM及1 GiB稀疏RAM Data不变。
Data只在RAM、物理写入关闭、重启丢失；无SEP、密码/数据加密保护。

先核对RUN105、RAM=4096/4096M、Data s4/e0/init208/W=OFF。
出现锁屏后至少观察60秒；若再次只剩HUD，拍完整SW5、copy/retire/sample与异常行即可。
若一直无图，约90秒后录一分钟完整HUD；无需再补拍Run104或等十几分钟。
init208只证明源码数据初始化，不直接证明偏好被采用；维持锁屏也不等于Hello、触控或解锁成功。
如仍成功blank，后续查具体上层熄屏/锁定请求，不通过吞掉blank掩盖问题。
重启换回保留的Run104即可撤销这三项RAM偏好；无需重刷根盘。

## 后继实机反馈

用户反馈“好像确实是熄屏问题，现在就是一直在显示”，支持上游防闲置熄屏偏好的方向。
文本证据见patches/run105/hardware-20261031-user-feedback.json；没有时长、完整新HUD或分钟刷新验证，
不能提升为长期稳定运行、触控或Hello验收。原发布报告、源码快照与五项预链接资格不改写。
后继[Run106](run106-ram-keystore.md)保留显示配置，核对无SEP状态接口，并按用户要求将HUD缩至4行。
