# Run104：按上游做两项临时服务隔离对照

更新：2026-10-31。两段视频确认非空白系统画面；13:49片段进一步拍到成功blank后退回HUD，持续显示未通过。
分析端未连接、重启或刷写手机；发布镜像及冻结源码不变。

## 先核对上游，再决定改动

- [Sheng BootWatchdogPolicy.c，08cde20e](https://github.com/UniXNU/UniXNU-sheng/blob/08cde20edc3254ed6f7df8d0f5384fb887786e8f/package/BootWatchdogPolicy.c)
  明确记录identityservicesd/contextstored/locationd同步等待，使用launchd临时override使有关服务查询失败而非一直等待。
  同版21H461参考实现同时创建disabled.plist及空disabled.migrated，后者选择现代override加载路径。
  只写disabled.plist而遗漏此标记，不是完整等价实现。
- [13T STAGE6，第39次，cdd273d7](https://github.com/IssacL04/UniXNU-Pagani_SM8750/blob/cdd273d72a1e3a08f118e1fb69b39ed18c3bc929/STAGE6.md)
  将identityservicesd/locationd两项与同版SpringBoard/chronod/liveactivitiesd等待链关联；
  该轮还同时做了扩容、显示时钟、其他服务隔离及用户态指令兼容，后来用户反馈进入系统画面。
  因多项改动同时发生，不能声称单独停用两项已经被13T证明足够，也不能将系统画面等同完成Setup或Hello。
- 只读查询得到Sheng HEAD仍为08cde20e、Pagani HEAD仍为cdd273d7；未发现新的端口转交查询修复。
  同时下载核对oneplus13t设备页、bring-up及patch-reference；原文路径/哈希与解释保存在analysis/upstream-evidence.json。

Run103已有SB等Chrono订阅、CH等ActivityKit、LA等CoreDuetContext的重复完整栈，与参考等待阶段相近。
CH/LA的-1/e8依然没有证明实际下游进程或具体根因。因此本轮不是宣布确认两项服务有错，
而是用上游有依据的最小隔离对照，检查是否越过当前等待、是否开始真正SwapEnd。
它替代本轮继续增加端口探针的安排，不撤销Run103的观测边界。

## 范围严格限定为两项

仅在本轮RAM Data初始化时生成：

```text
/private/var/db/com.apple.xpc.launchd/disabled.plist
  com.apple.identityservicesd = true
  com.apple.locationd = true
/private/var/db/com.apple.xpc.launchd/disabled.migrated
  空文件
```

两个文件都是root:wheel、0644，沿用原版已存在的0755目录。标记不是Setup完成标记。
没有停用contextstored、coreduetd、chronod、liveactivitiesd、iconservicesagent、watchdogd或整套lite列表。
不修改系统LaunchDaemons plist，不伪造服务回复，不导入Apple用户态指令fixup，不跳过Setup。
定位与身份功能被有意隔离，本候选不提供相应服务能力，也不是长期运行配置。

构建前从原版21H461 OS提取并逐字节核对任务：

| Label | ProgramArguments | 原plist SHA256 |
| --- | --- | --- |
| com.apple.identityservicesd | /System/Library/PrivateFrameworks/IDS.framework/identityservicesd.app/identityservicesd | 4b8e0cc764f49d92968883b0debafb7c915254c5f2c0f1dd76adb2cffb52e6fb |
| com.apple.locationd | /usr/libexec/locationd | 61b778ecb5219048963d913867ade61226baf1f82a0439fd337eba9036573bc2 |

任务Label、完整ProgramArguments或固定输入哈希不符即拒绝，不接受任意禁用标签。

## 源码路径与保留项

policy.py核对原205项initial-var源码头的固定哈希，保留原有条目、权限和611715字节内容，
仅在源码输入末尾追加策略和空标记两项，计数变为207；initial-var-policy.patch保留可双向检查的源码差异。
沿用原InitialVarSeed.h的父目录/挂载检查、O_EXCL/O_NOFOLLOW、元数据设置、fsync和逐字节读回。
挂载、任一原条目或追加策略失败必须返回原错误，不能显示Data stage4。
init=207且s4/e0证明初始化写入和验证完成，但还不能单独证明launchd已经消费override。

只重编BootProgress.o（Run104标签）与kern_exec.o（新的源码数据输入），完整链接/预链接。
kern_exec.c本身与固定Run92源码逐字节相同，未改签名、Sandbox、VFS或exec行为。
整个显示archive与Run103逐字节相同：SW5、SB/CH/LA及候选worker、14行HUD、GOP后端、
原生17接线与IOUserClient93均保留。不以主动blank、假copy或强改返回值制造显示进展。

正确Run36 Shim/UEFI/DTB、chip-id/unique-chip-id及开发种子、4 GiB真实owned RAM/1 GiB RAM Data、
cpus=1和同一21H461根盘不变。最终FAT的ADT/trust/seed/config与Run103逐字节相同。
Data仍只在RAM中，物理Data写入关闭、重启丢失；无SEP、密码/数据加密保护。
换回Run103并重启即可回到无这两项隔离的RAM环境，无需改动或重刷unixnu。

## 离线验收

- ASan/UBSan实际执行207项初始化，检查每个文件/目录/链接、全部内容和权限、拒绝覆盖、
  错误挂载/类型、短写/读回破坏、分配失败及15类VFS故障，引用与分配平衡。
- 原任务身份、固定原205项输入、策略仅含两项、空迁移标记及错误输入拒绝通过。
- 从实际链接内核读回207项表的路径、target、mode、owner/group、offset/size/kind，并核对实际payload字节，
  不仅检查源码或在内核里搜索孤立字符串；报告为analysis/compiled-policy-validation.json。
- 继承的角色/reply/实际wrapper和原生17分派指令、真实renderer、14行、RAM行和异常优先级回归通过。
  显示provider仍是离线明确替身，不冒充实机提交成功。
- 源内核与最终prelink实际ARM64 MMU-off对齐、独立Android/FAT回读、源码patch双向检查、
  所有复用输入摘要、28原版组件/安全初始化保持、Run103旧成品回归通过。
  五项预链接运行资格仍false，离线通过不是服务隔离已被launchd采用或图形启动的实机资格。

源内核SHA256：03faba2738ef7e45177d8a0462e4314c0dbe7f07972c18cab694b1caab9539a9。
预链接SHA256：3bf1cb18113c768d349b53bb60126f63b1d62dd4299e88aa328c64266d3e75b8。

## 镜像与观察

```text
artifacts/current/run104/UniXNU-fairlady-run104-service-isolation-boot.img
90,169,344 bytes
SHA256 28e79243ac914a7dba5ea7a98c6b32d9713c8810fff2565c317199f70606c39f
```

已安装Run92同一份unixnu-root-21H461.img时**无需重刷unixnu**。

```sh
fastboot boot artifacts/current/run104/UniXNU-fairlady-run104-service-isolation-boot.img
```

先确认RUN104、RAM=4096/4096M及Data s4/e0/init207/W=OFF。
重点保留SW5 c/l/d/e、rc、V及copy/retire/sample；SB/CH/LA四页栈用于对照等待是否变化。
约90秒后仍无图像，录一分钟完整HUD即可，不必等待十几分钟或筛选特定一页。
出现非空白画面、EXIT或panic优先拍全屏。SW5仍全零或等待栈变化都应原样记录，不据此宣称隔离无条件成功。
本轮是可回退的最小服务隔离实验，不保证Hello，也未修复缺少硬件后端的服务。

## 实机补记：2026-10-31 13:01视频，首次非空白系统画面

输入/home/osilvfe/Downloads/2026-10-31-13-01-25-591.mp4，67.3925秒、170824288字节，SHA256
a276d9c7e467df235925f8d55f1ddaa5ef33939475cf28ad00a46bf5fc3a24a0。
提取13个fps=1/5样本，再从54秒起按fps=1提取13帧；编号不是精确原视频秒数。
证据在analysis/video-20261031-1301/，转录patches/run104/hardware-20261031-1301.json，
符号化为analysis/hardware-20261031-1301.json。重新核对原21H461缓存页面签名、symbols UUID及LR减4。
本次slide=0x07614000，SB26/CH95/LA97；不能沿用Run103的PID或slide。

### 首帧已经由画面和实际提交共同确认

视频末段清楚显示Enter Passcode及iPad requires your passcode after restarting，
并有状态栏、锁图标和红色电量图标。这是系统用户态绘制的非空白画面，不是HUD、Logo或单靠copy非零推断。

| 样本 | copy/retire | 最近源采样 | SW5 c/l/d/e | rc | V |
| --- | --- | --- | --- | --- | --- |
| frame01，早期 | 0/0 | ?:0，n0 | 0/0/0/0 | NA/NA | 0/0 |
| tail05 | 1/1 | S:41650，n1 | 1/1/1/1 | 0/0 | 1/1 |
| tail09，系统文字可见 | 2/2 | S:3210240，n2 | 2/2/2/2 | 0/0 | 2/2 |
| tail13，系统文字可见 | 3/3 | S:3210240，n3 | 3/3/3/3 | 0/0 | 3/3 |

最近copy返回0、方法及RPC返回0、validateSwap三次接受且why0，三次原完成回调已到达。
新21H461组合因此已经越过“从未记录SwapEnd、从未出现非空白帧”的旧阶段。
S值是有预算的源表面非黑RGB像素统计，不是持续当前屏幕扫描；不是GPU加速、完整栅栏或持续帧率验收。

Data实际为s4/e0/init207/W=OFF，4096/4096M；最后可用970924/1048576 KiB、ro0。
lsd写3835次、0x185fe7c字节、同步8次、fail0。索引帧未见panic或UI退出提示。
SB g17在LSContext/LaunchServices同步调用，原生reply目标为lsd96/e7，不是仍停在原Chrono订阅的证据。
画面出现时CH/LA g21的前四帧已在CFRunLoopServiceMachPort/CFRunLoopRun，与旧同步请求栈不同；
SB M4/1属于不可取得等待现场，不能解释成退出。仅有部分栈页，不拼造完整16帧或完整依赖闭环。

两项隔离后的本次启动取得突破，支持保留该组合继续定位；没有单项撤销/重复对照，
仍不能唯一归因identityservicesd或locationd，也未直接跟踪launchd加载override的时刻。

### 后续退回HUD：已记录，但原因尚未取得

用户补充“后面又不显示该画面了，只有HUD”。这发生在现有视频之外；视频末尾仍有系统文字，
不能将录像开头的HUD或首帧前一次黑画面误当成此后的回退。
已请求一张当前完整HUD照片，保留copy/retire/sample、SW5及UI/EXIT/fault，无需重启。

当前需要区分：

- 后续成功blank或黑源表面：检查新copy与对应样本，可能涉及系统闲置/熄屏，但尚未证实。
- copy错误、SW5错误或UI退出：分别跟进复制/原方法/服务，不由“只有HUD”直接断言合成器崩溃。
- HUD自身遮挡：视频里14行黑底确实盖住了部分锁屏文字；它按行覆盖固定矩形，不是零侵入。
  仍不能据此认定它抹掉整幅图，下一显示候选应收缩或按需显示，而不是隐藏异常证据。

Enter Passcode文案本身不证明配置了真实密码、继承Android密码、具备SEP或持久加密存储。
本环境仍是无SEP、RAM Data，锁状态需单独核对；不为去掉提示伪造解锁成功。
状态栏日期Wed Dec 31及电量图标也不能当成RTC或实际电池状态已适配的证明。

本轮里程碑记录为“非空白系统画面已确认；持续显示失败/待定位”，不是Hello、Setup完成、触控、解锁或稳定启动成功。
发布boot SHA256不变，原源码快照和五项预链接资格均保持；新增实机证据另存，不覆盖发布时hardware_tested=false报告。
本次仅分析和维护记录，没有构建Run105或操作手机。

## 实机补记：2026-10-31 13:49视频，成功blank已拍到

这是对上节未知回退原因的后继证据，不改写13:01视频当时的观测。
输入/home/osilvfe/Downloads/2026-10-31-13-49-46-918.mp4，60.647666秒、153696441字节，SHA256
6be76554233290c241f30ad551415481db4c61fcf98a12b66293917d99d5e43a。
每5秒提取样本并额外逆时针旋转90度，证据在analysis/video-20261031-1349/upright-*.png。
转录为patches/run104/hardware-20261031-1349.json，符号化在analysis/同名报告。
本次slide=0x0f904000，SB26/CH92/LA95，与13:01不是同次启动，不跨片拼接栈或计数。

- upright06可见原生锁屏，07的copy/retire=3/3，08为4/4。
- upright09–12仅剩HUD，copy/retire=7/7、sample=B:0/n7、SW5=7/7/7/7、rc0/0、V7/7、why5。
- 固定NativeLegacyDisplay.cpp中reason5接受无surface且各层disabled的blank；后端实际填黑并记录B。
  源码SHA256 09d7811db8fc6b659e12a05690867326e851f0d11bec7ffbb36b72c33ea035ca，与Run65固定清单相同。
  因此why5不是错误，也不是copy失败；这是成功执行blank清除画面。
- SB/CH/LA后期栈前部在CFRunLoop，索引样本没有panic/UI退出证据；有界观察不证明所有服务健康。
  早期copy1/retire0及方法尚未返回属于非原子执行中现场，不据此判死锁。
- Data s4/e0/init207/W=OFF，RAM4096/4096M；最后可用831044/1048576 KiB，
  lsd写3835次、0x185fe7c字节、同步24次、fail0；没有观察到存储失败。

回退如何发生已经确认，但上层为何请求blank仍未知，闲置熄屏只是下一最小对照方向。
后继[Run105](run105-idle-display.md)仅引入固定13T上游三项防闲置熄屏偏好，
不修改合法blank处理或伪造解锁；无需再为Run104补拍旧启动。
发布boot、原源码快照及五项资格仍不变，新证据独立保存。
