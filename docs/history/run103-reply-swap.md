# Run103：原生reply关联和原生17显示提交闭环定位

更新：2026-10-30。源码构建与离线验收通过；19:21视频已分析，仍无首帧。分析端未连接、重启或刷写手机。

## 为什么这次不只追服务

Run102两组SB栈均等待Chrono订阅，CH等待ActivityKit/BSXPC，LA等待CoreDuetContext；后期主要为receive-only/e5，
未能可靠恢复完整下游。另一方面旧20H392的Run90确实取得copy/retire=3/3和最近sample=B:0，
新21H461组合还没有重新验证空白呈现小闭环。版本对齐不是显示正确性的证明，不能只沿服务依赖无限增加探针。

因此本轮保留SB/CH/LA对照，同时直接区分SwapEnd是否进入、是否越过锁/原方法，以及是否被后端验证。
不以主动填黑、假提交或成功替身来恢复copy计数；没有为此回退混版根盘或旧ABI桥。

## 原生Mach关联

原计划考虑发送时记录，但匹配XNU本身已在special-reply端口保留服务PID和目标关联，优先复用它，避免全系统发送热路径hook。
依据为固定XNU的ipc_port.c、ipc_port.h、mach_msg.c及mach/message.h，摘要在analysis/native-reply-api-evidence.json。
原生mach_msg2的rcv_name是x5高32位，MACH_RCV_SYNC_WAIT为0x4000，原接收路径用remote作为sync-send boosting目标。

新默认关闭宏XNU_FAIRLADY_UI_REPLY_PEER，本轮显式启用；原e0–5含义保留，新增来源码而非失败码：

| e | 来源 |
| --- | --- |
| 6 | 当前接收端口为special-reply、绑定线程匹配，取得内核保存的已接收send-once权利的服务PID |
| 7 | 同一绑定reply仍链接目标端口，取得该目标的接收任务PID |
| 8 | 具有RCV_MSG和RCV_SYNC_WAIT原生语义，查询sync-send目标的接收任务 |
| 5 | 仍只是普通receive-only参数候选；不因新版本而自动提升可信度 |

主/候选worker另持有线程引用，保证绑定检查使用的线程对象存活；IPC space仍独立引用。
translate_receive成功后检查special-reply标志和owner线程；读取保存PID，或在reply锁内引用链接目标。
先释放reply锁，再查询目标接收任务并归还目标引用，不嵌套端口锁；随后释放线程/space引用，端口解锁后才查名称。
非special端口、owner不匹配、查找失败、无记录PID、非法或已断开的链接均回到明确的旧状态，不猜daemon。
全部查询仍只在独立低频worker中；前端不查询IPC、不暂停线程或改变消息/服务返回。

这些是比残留参数更有依据的内核关联，但仍不是多角色原子快照或永久死锁证明；PID转发、重用、端口状态变化仍需结合栈判断。

## SW5行：验证空白/普通呈现共同的前半段

默认关闭XNU_FAIRLADY_SWAP_PATH，本轮显式开启；原ABI17摘要行改为：

```text
SW5 c/l/d/e=0/0/0/0 rc=NA/NA V=0/0 why=0
```

- c：匹配自有显示客户端的selector 5进入callExternalMethod，发生在IPC锁之前。
- l：通过IPC锁、即将调用原externalMethod；d：原externalMethod已返回。
- e：三种真实IOKit RPC入口的既有最终返回hook观察到selector 5，包括filter拒绝、不进入wrapper的情况。
  rc依次为最近原externalMethod返回、最近RPC入口返回；NA只表示尚无记录，不伪造0。
- V：后端实际validateSwap接受次数/总次数；why为最近原后端验证原因。
  顶部copy/retire/sample继续观察后续真实transfer和回收，未改空白填黑、表面复制或所有权路径。

c增长而l不增长指向锁前后，l增长而d不增长指向原方法内；e增长但c不增长需查filter/未分派路径。
V拒绝计数或d/rc错误支持方法/后端问题；V接受但无transfer则再查验证之后的队列/执行路径，不能直接等同已提交画面。
全部为0只代表这些观察点没有记录，不排除更早MIG/参数检查拒绝，也不能凭此宣称用户态从未发请求。
方法trace原本最多16个槽，溢出可能缺少l/d记录；各原子计数不是同一请求账本，不用相减伪造并发请求状态。

原ABI17的rpc和sel由%u输出，都是十进制，只有rc是十六进制。此前Run97/100/101/102转录中*_hex字段名误导，
现改为*_decimal并重做符号化，数值字符未改；原sel=50不是0x50，也不是SwapEnd的5。
新SW5计数同样十进制、rc十六进制，四页地址/slide与alive仍按旧规则。

HUD仍14行，保留Data/VAR/IO及三组16帧四页；既有BB/SB/CM退出、fault和panic优先级不变。

## 离线验收

- ASan/UBSan执行实际冻结probe，覆盖e6已接收服务、e7链接目标、e8原生SYNC_WAIT、错误owner、普通端口、
  receive查找失败、非法链接、旧e0–5、线程/space/目标引用平衡、不嵌套端口锁及后台阻塞隔离。
- 实际IOUserClient wrapper＋本轮adapter/header/wire宿主测试覆盖filter拒绝、原方法失败/成功、锁/分派计数、
  非显示客户端/notification排除、验证接受/拒绝、输出边界；原错误、输出和方法路径保持。
- 对本轮最终prelink执行原始MobileGraphics和源内核通用dispatch的ARM64指令：selector 5的0x46c输入拒绝，
  原生0x508输入抵达原provider；selector 74旧单scalar输出拒绝，双scalar抵达原provider。
  provider回调是明确的宿主替身，返回Busy/Unsupported，不冒充手机实际提交成功。
- 修改前冻结adapter源的控制编译与Run102发布对象__text逐字节相同；新宏关闭后的控制编译仅差panic源码行号
  从258变成281的一条MOV，另外所有__text字节相同，已严格检查opcode/寄存器/立即数及唯一差异位置。
  比较只在验证内存中进行，不改对象字节；实际新编译命令与可重放配方精确相等。
  显示archive只替换UiProcessProbe/FairladyDisplay/Native17Wire三成员，原GOP后端、bindings及IOUserClient93对象不变。
- 旧模式/原生UUID源码分支/真实renderer/RPC回归、源内核和最终prelink实际ARM64 MMU-off对齐、
  Android/FAT独立回读、源码patch双向校验及Run102旧成品验证通过；28原版组件与所有复用摘要保持。

正确Run36 Shim/UEFI/DTB、平台UUID输入及开发种子、4 GiB真实owned RAM/1 GiB RAM Data、cpus=1和21H461根盘均不变。
最终FAT的ADT/trust/seed/config与Run102逐字节相同。没有服务禁用、签名放宽、Setup标记、用户态指令fixup或新增假返回。
Data物理写入关闭，重启丢失，无SEP/密码/数据加密保护；开发种子不是真实读出的ECID或跨设备唯一标识。
五项预链接运行资格仍false，离线通过不是UI、实际reply关联或非空白首帧的实机资格。

源内核SHA256：8c693391230411468dbb7427cfaf457f2474a34fb78ef1c35a11c963bc4f8169。
预链接SHA256：fca5d047400b33b4a83b078102f5869d25f9e0360f794f3eb077877c36480570。

## 镜像和观察

```text
artifacts/current/run103/UniXNU-fairlady-run103-reply-swap-boot.img
90,169,344 bytes
SHA256 095f99034b432d688b91e06ce28ae6871ce6ad8963fdf5a85301ae992ff34d7b
```

继续配Run92同一份unixnu-root-21H461.img，已安装**无需重刷unixnu**。

```sh
fastboot boot artifacts/current/run103/UniXNU-fairlady-run103-reply-swap-boot.img
```

确认RUN103、RAM=4096/4096M。启动约90秒后录一分钟完整HUD，保留SW5、copy/retire/sample和SB/CH/LA的to/e及四页栈。
e6/7/8不是错误；e5或-1也照录，不需自行筛选关键帧。出现panic/EXIT或图像变化优先记录全屏。
这是同时定位服务关联和原生17呈现回退的版本，不承诺Hello或自动恢复空白帧。

## 实机补记：2026-10-30 19:21视频

输入/home/osilvfe/Downloads/2026-10-30-19-21-38-711.mp4，120.592021秒、305,172,847字节，SHA256
017fbaf35974ed5bf66a1bbd2634267e9f59c7713f5dc797354254657ff4d5be。
fps=1/5取得24个编号样本，编号不是精确原视频秒数；关键帧与联系表在analysis/video-1921/。
转录为patches/run103/hardware-20261030-1921.json，符号化为out/current/run103/analysis/同名文件。
重新验证原21H461缓存代码页签名、cache/symbols UUID和LR减4。本次slide=0x1ad80000，SB27/CH95/LA112，均uid501。

### 显示：未记录到SwapEnd进入，不是方法内部卡死的证据

24个样本的SW5始终为c/l/d/e=0/0/0/0、rc=NA/NA、V=0/0、why=0；copy/retire/sample n也始终为0。
这次没有观察到进入后卡在IPC锁、原externalMethod或后端validateSwap的情形，也没有被这些点记录的selector5拒绝。
全零不能证明用户态完全没有请求：更早的MIG/参数拒绝、尚未创建合成器等仍不在这组观察点的判别范围。
因此不能改SwapEnd返回值、主动送blank或把NA当错误；新版空白呈现小闭环仍未恢复。

### 服务：确认SB的原生sync-send目标，但CH/LA下游仍有盲区

- 早期g9/g13的SB、CH取得to=1/launchd e7，证明special-reply链接目标查询实际工作，不是整项探针失效。
- g21/g25/g29的SB取得to=95/chronod e8，结合Chrono订阅栈，确认本次等待时原生RCV_SYNC_WAIT的sync-send目标归属chronod。
  比Run102的普通receive-only/e5更有依据，但仍不是服务已接收/处理/完成该请求的证明。
- 后期CH、LA均为to=-1/- e8。e8是原生目标来源，不是错误8，也不表示已经找到普通服务接收者。
  匹配XNU的ipc_port_get_receiver_task_locked仅在端口位于普通IPC space时返回PID；不覆盖kernel/reply space、
  receive right转交途中或limbo等情况。本次没有采集具体端口类别，不能据此选择某一类别、声称服务不存在或已退出。
- g17的SB M=4/1、pc/栈缺样随后在g21恢复；不能把一次不可采样状态解释成SpringBoard退出或崩溃。

g25（frame17–20）和g29（frame21–24）三角色各自两组完整16帧完全相同：
SB在BSXPC同步调用→CHSChronoServicesConnection _subscribeToExtensions→CHSServerSubscription；
CH在BSXPC同步调用，深层归属ActivityKit，稀疏Swift符号不提供准确函数边界；
LA在NSXPC→_CDClientContext objectForContextualKeyPath，深层归属SessionPushNotifications/SessionCore。
LA的LW3 g25候选worker也在同步等待，但不证明它在处理主线程的请求。
与Run102比较，SB/CH全部16个shared-cache LR、LA的15个shared-cache LR去slide后相同；
LA的另一个主程序帧受独立ASLR影响，仍未解析，不跨启动硬比地址。比较报告为analysis/stack-comparison.json。
不同角色不是原子快照；相同栈不能证明永久死锁或完整SB→CH→LA→其他服务闭环。

### 内存、存储和后续决策

索引帧alive=0x2d至0x9d（45–157秒），真实RAM仍4096/4096M；Data s4/e0/init205/W=OFF。
最后可用835340/1048576 KiB、ro0，lsd写3838次/0x1e57e7c字节/同步25次/fail0。
这些数据没有提供RAM Data写入失败/耗尽的证据，也不等于所有数据库seeding已完成。
索引帧未见panic、EXIT或非空白UI；不能把读秒增长当作图形启动进展。

再次只读核对上游Sheng HEAD仍为08cde20edc3254ed6f7df8d0f5384fb887786e8f，未发现新的同功能reply查询修复。
其现有isolation/lite策略停用identityservicesd/locationd等服务，但本次证据不足以照搬或认定某项停用是本机根因修复。
下一步应区分CH/LA目标端口的普通接收、转交、limbo或内核类别，并核对相应服务check-in，
而不是继续只等读秒、盲换服务名或把-1改为猜测PID。若扩展观察，应保留原生状态、引用/锁规则和SW5对照。

本次仅分析、更新共用符号化器和文档，没有构建Run104、改变发布boot字节或修改冻结源码快照；
发布时的离线报告和五项运行资格保持不变，实机无首帧不能升级为图形运行资格。当前视频已经足够，无需补拍Run103。

## 后继

[Run104](run104-service-isolation.md)按用户要求先查上游，同版Sheng/13T已有临时服务隔离记录。
下一轮不继续增加端口探针，而以identityservicesd/locationd两项RAM隔离作对照；保留本轮全部显示观测。
这是可回退实验，不将本轮-1/e8提升为具体服务根因证明。
