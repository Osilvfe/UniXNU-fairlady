# Run102：从等待框架转到实际Mach2端口接收者

更新：2026-10-30。源码构建、宿主和封装验收通过；17:08实机视频已分析，接收阶段查询受限，仍无首帧。
本次经ADB只读连接录像手机PECM30并拉取视频，未重启、刷写或操作15T测试机；发布时离线报告与资格保持原样。

## 依据

[Run101视频](run101-chrono-chain.md#实机补记2026-10-30-1634视频)取得两组分别重复的SB/CH/LA完整16帧：
SB等MCProfileConnection checkIn，CH等ActivityKit的BSXPC请求，LA等CoreDuetContext同步查询。
Swift稀疏符号只支持映像归属，不应把远距离helper近邻名当函数；也未确认实际接收PID或完整依赖链。
因此不盲目增加profiled/coreduetd/identityservicesd/locationd禁用，而先直接记录接收者。

上游来源为UniXNU-sheng固定08cde20edc3254ed6f7df8d0f5384fb887786e8f的package/BootUiTraceProbe.c中lookup_peer。
匹配XNU的Mach trap表47和mach_msg2_trap明确x1为options、x3低32位为remote name，不能套旧mach_msg_trap参数。
ipc_port_get_receiver_task_locked要求端口锁；本轮使用原生ipc_port_translate_send取得锁并查询，随后ip_mq_unlock。
来源摘要及ABI核对在out/current/run102/analysis/peer-api-evidence.json，不复制上游板级地址或私有用户态偏移。

## 源码实现与边界

- 默认关闭XNU_FAIRLADY_UI_MACH_PEER，本轮显式启用；仍精确选择SB/CH/LA，保持16线程/16帧、同g四页和14行HUD。
  主行以to=PID/名称 e=状态替换重复PC；worker行以to=PID/状态替换状态位，保留trap、帧数/错误和四个LR。
- 只在合格waiting/non-runnable线程的scheduler try-lock内复制x1/x3；不改寄存器、调用返回、服务行为或调度。
  在task try-lock内引用itk_space，主/候选worker各自持有一个引用；保留到独立worker读阶段，查询后全部释放。
  IPC查询发生在proc_iterate回调和task/scheduler锁之外，端口锁释放后才查名称；前端只读完整发布快照，不调用IPC或进程名查询。
- 名称最多15字符、PID/端口归属可能在采样后变化；同g只保证本角色分页一致，不保证多个角色原子快照。
  即使e0也只是当时端口接收者，不证明服务正在处理该请求、请求必将完成或存在永久死锁。
  e4可由端口/权限已变化造成，不证明daemon退出；不把receive-only留下的remote参数当作明确发送链。
- 共用照片分析器增加原探针所用的native LR范围/对齐拒绝检查，防止漏抄十六进制位默默进入符号化。
  Run101两处漏位已从原图放大核对，全部既有21H461转录通过；未知主程序帧继续保持未解析。

主行的e、worker的to后状态定义相同；第二行原e=image/frame不变：

| 值 | 含义 |
| --- | --- |
| 0 | 查询成功；PID为当时接收任务，-1表示没有可识别普通接收任务，不是成功服务回复 |
| 1 | 未取得合格Mach2现场，包括无pc、非-47或缺样 |
| 2 | remote name为0 |
| 3 | 未取得IPC space引用，例如task忙 |
| 4 | send-right查询失败，不据此认定服务退出 |
| 5 | 查询有结果但没有MACH_SEND_MSG位，仅receive-only参数候选 |

正确Run36固件链、平台UUID字段/开发种子、4 GiB真实owned RAM/1 GiB RAM Data、cpus=1、21H461根盘均不变。
最终FAT的ADT/trust/seed/config与Run101逐字节相同；只重编BootProgress.o/UiProcessProbe.o并完整重链接/预链接，
28原组件、其他显示archive成员和复用摘要均保持。没有服务禁用、假成功、Setup标记、Apple指令fixup或签名放宽。
物理Data写入关闭，重启丢失；无SEP/密码/数据加密保护，开发身份种子不是真实ECID或跨设备唯一标识。

## 验收与产物

ASan/UBSan执行实际冻结probe，覆盖所有六种查询状态、x3只取低32位、64位options、非Mach2、无接收PID、
查询失败、无space、task/scheduler忙、映射失败、缺进程、所有引用平衡和端口解锁后名称读取。
四页冻结仍一致；阻塞后台时1000次前端读取不新增IPC/映射读取。三组典型行完整长度小于96字符。
全部旧模式、原生UUID ARM源码分支及ADT测试、实际renderer/RPC、14行和panic/退出优先级回归通过。
源内核/最终prelink的实际ARM64 MMU-off对齐、独立Android/FAT回读、冻结patch双向检查及Run101旧成品验证通过。
五项预链接运行资格仍false，离线验收不等于UI或实际接收者实测通过。

源内核SHA256：091b5469ed24d46e570d69846248e497e42a47e4547a92a0704258c65cd69c7d。
预链接SHA256：9ebeb3d7548ebbddd8322e1dd7b6351469ff8234407d2dbd311406443a321943。

```text
artifacts/current/run102/UniXNU-fairlady-run102-mach-peers-boot.img
90,169,344 bytes
SHA256 783be3b82d8ff2f0afdbd307f723fa511c58d2f4d7db108233626a10b1377ade
```

已安装同一Run92的unixnu-root-21H461.img时**无需重刷unixnu**。

```sh
fastboot boot artifacts/current/run102/UniXNU-fairlady-run102-mach-peers-boot.img
```

确认RUN102/21H461、RAM=4096/4096M，启动约90秒后录一分钟完整HUD，保留SB/CH/LA的to=和四页b0/4/8/12。
to=-1或e非零也照录，不需自行判断关键帧；若出现EXIT、panic或画面变化优先记录全屏。
无需继续补拍Run101，本轮是消除IPC接收者不确定性的定位候选，不承诺Hello或首帧已修好。

## 实机补记：ADB拉取的2026-10-30 17:08视频

用户要求从ADB拉取DCIM最后一个视频。只读枚举录像手机7DAEZPOFMZJZ9XKJ（PECM30）的DCIM媒体，
排除已删除条目后，最新修改时间为1793351458的文件是/sdcard/DCIM/Camera/2026-10-30-17-08-43-862.mp4。
adb pull -a取得338,952,279字节；拉取前后远端大小/修改时间相同，没有删除、重命名或写入手机文件。
本地保存out/current/run102/analysis/video-1708/2026-10-30-17-08-43-862.mp4，133.981756秒，SHA256
88aa63b36c9cefc6f398883be3b7bdacbf470ab2da7cdbfd0e2a1fd70b9bdb56。

fps=1/5提取27个编号样本，编号不等于精确视频秒数。转录为patches/run102/hardware-20261030-1708.json，
符号化为out/current/run102/analysis/hardware-20261030-1708.json；再次核对21H461原始页面签名、cache/symbols UUID和LR减4。
本次slide=0x171ec000，SB27/CH97/LA100，均uid501，不复用旧启动PID或slide。

- 索引帧alive=0x2d至0xab（45–171秒），真实RAM仍4096/4096M，Data s4/e0/init205/W=OFF。
  最后可用834280/1048576 KiB、ro0，lsd写3838次/0x1e57e7c字节/同步25次/fail0。
  copy/retire/sample n仍0，索引帧未见panic或非空白UI；ABI17旧sel50/e00002c7不是单独的根因证据。
- g25（frame17–20）和g29（frame21–24）分别取得SB、CH、LA的完整同代16帧，三者各自两组完全相同。
  SB回到CHSChronoServicesConnection _subscribeToExtensions/CHSServerSubscription同步等待，不是本次持续MCProfileConnection的证据。
  CH仍为ActivityKit归属的BSXPC同步请求；LA仍为CoreDuetContext objectForContextualKeyPath同步查询。
  CH Swift符号稀疏，不能把远距离helper近邻名解释成准确阻塞函数。
- 早期g9的SB/CH显示to=1/launchd e=0，证明查询能取得部分原生发送现场，但不代表所有后期请求的目标都能恢复。
  后期g25/g29/g33的SB均为to=97/chronod e=5，CH/LA均为to=-1/- e=5。
  此结果与SB的Chrono订阅栈一致，但e5只有receive-only参数候选，不能升级为发送因果边或完整闭环死锁证明。
- CH的CW2 g29为to=97/5，LA的LW1 g29为to=-1/5；二者栈相同，但仍是候选worker。
  不能把CH的候选自PID解释成已证明自锁，也不能由LA/CH的-1判断服务不存在或已退出。

**本轮诊断能力边界已由实机确认：仅在等待时读取Mach2寄存器，不能可靠补齐chronod和liveactivitiesd的下游接收者。**
主要限制是后期样本已进入不带MACH_SEND_MSG的接收阶段；保留的remote字段不保证仍代表有效发送目标。
这不是e5所代表的系统错误，也不能简单把e5改成e0或把-1替换成猜测的daemon。
下一步应在原生Mach发送路径记录当时目标并与线程/请求关联，或验证原生special-reply关联，避免继续只更换服务名。
本次仅拉取、分析和补记，不修改运行内核或构建下一镜像；视频已有两组完整栈，无需重新拍摄Run102。
