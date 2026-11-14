# UniXNU-fairlady (OnePlus 15T / SM8850)

2026-11-14 阶段性源码备份：见[截至 Run227 的进度、检查与重建限制](docs/checkpoint-2026-11-14.md)。当前 Metal compute 仍等待调度器提交完成；Run227 阶段摘要待实机反馈。以下逐轮条目保留发布时的假设与结果，当前状态以阶段记录为准。

当前候选：[Run227 每一拍都带上阶段摘要](docs/history/run227-live-digest.md)。Run226 的实时行正常（`r=0 | C2 O=1/0/0 S=0 t=8`），但最终行在显示交接前没被拍到。本轮把阶段环摘要 `ST/SB` 放进每一拍，并让 `publish` 逐条追加 Turnip 的 `Q=进入/内核调用/返回`，任意时刻的画面都能判断卡点。六项回归与全链审计通过，实机待测。只换 boot，见[当前镜像](docs/current-boot.md)。以下为历史记录。

当前候选：[Run226 等待期间的实时进度行](docs/history/run226-live-progress.md)。Run225 在显示交接前始终没出现 `GPUE`，原因是失败行要等 16 秒且交接后 HUD 未必还刷新。本轮让运行时在 `device ready`、`C2 committed` 与每一拍都重写错误文件，HUD 最多一秒后即可看到进度与 `O/S` 计数。六项回归与全链审计通过，实机待测。只换 boot，见[当前镜像](docs/current-boot.md)。以下为历史记录。

当前候选：[Run225 阶段环与提交路径计数](docs/history/run225-stage-trace.md)。Run224 的 `O=1/0/0 L=1/1/0` 表明批次已交给调度器、线程也被唤醒过，却 16 秒没跑完一趟，卡在提交路径。本轮打开 `SHENG_DIAG` 阶段环并导出 `ST=<stage>/<arg>` 与 `SB=<begin>/<end>/<driver returned>`，同时给 Turnip 增加提交入口/内核调用/返回计数 `Q=`，直接指出卡在提交前、驱动调用内还是调用之后。六项回归与全链审计通过，实机待测。只换 boot，见[当前镜像](docs/current-boot.md)。以下为历史记录。

当前候选：[Run224 调度器交接与通道推进计数](docs/history/run224-scheduler-progress.md)。Run223 实测 `r=0 C2 S=0/0/0 H=0/0/0/0/0/0 A=0/1`：`nanosleep` 定义已生效，但完全没有提交、六项持有原因也全为零。本轮失败行改报 `O=handed_off/taken_in/passes`、`L=sleeps/wakes_commit/gpu_waits`、`S=submitted`、`A=arms/parks`、`D=wakes_completion_waiters`，用来区分“commit 没交出批次”“调度器线程没跑”“趟跑了却没提交”。六项回归与全链审计通过，实机待测。只换 boot，见[当前镜像](docs/current-boot.md)。以下为历史记录。

当前候选：[Run223 提交前持有原因与进程内 `nanosleep`](docs/history/run223-completion-holds.md)。Run222 的 `r=16 C2 tl=0 fw=0 ca=0 pw=1 W=17/17/0` 说明围栏等待全部成功、完成跟踪却从未武装：批次根本没进入监视队列。本轮失败行改报 `S=提交/提交时批/等待者批` 与 `H=宿主步骤/门闩/检查/检查信号/事件值/早期提交` 六项持有原因，并把 `nanosleep` 改成探针内直接定义（`__interpose` 已被实机否定）。六项回归与全链审计通过，实机待测。只换 boot，见[当前镜像](docs/current-boot.md)。以下为历史记录。

当前候选：[Run222 完成跟踪轮询计数与围栏等待计数](docs/history/run222-completion-poll.md)。Run221 仍然停在 `Committed`，而且 16 秒等待用的是 `Condvar::wait_timeout`、并不经过 `nanosleep`，说明瓶颈在完成跟踪线程而不是睡眠。本轮让失败行直接携带 Metal 状态码、时间线/围栏等待次数、错过唤醒、武装与停泊计数，并由 Turnip 导出内核 `WaitFence` 调用/成功/超时与同步信号计数，探针把两者合并成一行；任意线程 panic 的摘要移到最前。六项回归与全链审计通过，实机待测。只换 boot，见[当前镜像](docs/current-boot.md)。以下为历史记录。

当前候选：[Run221 进程级 `nanosleep` 剩余时间转接](docs/history/run221-nanosleep-interpose.md)。Run220 实测 `SLP m=0 s=0 r=16 u=0 c=0 t=31`：整秒与 1 ms 形状都成功，只有带剩余时间指针的形状返回 `16=EBUSY`，而 Rust 的 `thread::sleep` 总是传入同一个 `timespec`。本轮在探针进程内用 `__DATA,__interpose` 转接 `nanosleep`，丢弃剩余时间指针，让包括运行时线程在内的所有睡眠走可用路径，完成跟踪线程不再 panic。六项回归、重链与全链审计通过，实机待测。只换 boot，见[当前镜像](docs/current-boot.md)。以下为历史记录。

当前候选：[Run220 nanosleep 参数形状与跨线程 panic 可见性](docs/history/run220-nanosleep-shapes.md)。Run219 自检 `n=0 u=0 c=0 t=31` 证明 Mach 信号量创建与定时等待都正常（`0x31 = KERN_OPERATION_TIMED_OUT`），因此 Run213 的 EINVAL 只可能来自标准库的整秒形状 `{1s, 0ns}`。本轮分别测量 `{0,1ms}`、`{1s,0}`、带剩余时间以及 `usleep` 四种形状，并把任意线程的首个 panic 摘要追加到失败信息，直接暴露完成线程是否已死。测试、重链与审计通过，实机待测。只换 boot，见[当前镜像](docs/current-boot.md)。以下为历史记录。

当前候选：[Run219 完成跟踪停滞与阻塞原语自检](docs/history/run219-sleep-survey.md)。Run218 的内存预算生效，探针跑满 16 秒，但命令缓冲一直停在 `Committed`（`q=1/1` 说明 GPU 提交已退休），即运行时自己的完成跟踪线程没有推进。本轮让 HUD 每次重新读取错误文件，并由探针写入一行 `SLP n/u/c/t` 自检，直接显示 `nanosleep`、`usleep`、`semaphore_create`、`semaphore_timedwait` 各自的返回码。测试、重链与审计通过，实机待测。只换 boot，见[当前镜像](docs/current-boot.md)。以下为历史记录。

当前候选：[Run218 每进程内存上限与受控预算](docs/history/run218-jetsam-budget.md)。Run217 的 `R=1/7` 已确定是 jetsam 的 `JETSAM_REASON_MEMORY_PERPROCESSLIMIT`：探针在提交后越过自身每进程内存上限被 SIGKILL，与等待方式无关。本轮让探针通过 `memorystatus_control` 申请 1536 MiB 有界预算（仅本进程），并在退出行显示 `FP=<峰值>/<上限>M`，以区分“预算没设上”和“真的吃了这么多内存”。测试、重链与审计通过，实机待测。只换 boot，见[当前镜像](docs/current-boot.md)。以下为历史记录。

当前候选：[Run217 读取内核退出原因](docs/history/run217-exit-reason.md)。Run216 用阻塞的 `Condvar` 等待仍在 `65bc` 被 `SIGKILL`，说明“自旋触发 CPU 上限”的解释不充分，且内核尾部状态变为 `op=4`(BoFree)/`kg=f`。本轮直接读取 `p_exit_reason` 的命名空间与代码，用 `GPUE X=<xstat> R=<ns>/<code>` 一次区分内存击杀、CPU 上限、端口空间、guard 与 JIT 违约。测试、重链与审计通过，实机待测。只换 boot，见[当前镜像](docs/current-boot.md)。以下为历史记录。

当前候选：[Run216 CPU 上限击杀与阻塞等待](docs/history/run216-cpulimit-blocking-wait.md)。Run215 的 `X=9` 按 `W_EXITCODE(ret,sig)=(ret<<8)|sig` 解出“SIGKILL、退出码 0”，对应内核 `JETSAM_REASON_CPULIMIT`：100% CPU 自旋触发了 launchd 作业的线程 CPU 上限。本轮改用 `Condvar::wait_timeout` 阻塞（不走 `__semwait_signal`），若平台不阻塞则改为纯轮询而不再自旋。测试、重链与审计通过，实机待测。只换 boot，见[当前镜像](docs/current-boot.md)。以下为历史记录。

当前候选：[Run215 探针存活性的内核确证](docs/history/run215-probe-liveness.md)。Run214 停在 `65bc` 后既无 panic 文本也无 `CRASH` 记录，旧存活检测却直接宣称 “exited”。本轮改为在首次看到探针时保留 proc 引用，直接读 `p_stat`/`p_xstat`，只在真正僵尸时报告退出状态（`X=900` 即 SIGKILL）；同时自旋等待去掉 `yield_now`。测试、重链与审计通过，实机待测。只换 boot，见[当前镜像](docs/current-boot.md)。以下为历史记录。

当前候选：[Run214 睡眠 EINVAL 与无阻塞等待](docs/history/run214-sleep-einval.md)。Run213 的 panic 定位到 `std::thread::sleep`：Darwin 的 `nanosleep` 经 `__semwait_signal` 落到 Mach 信号量等待，失败后内核统一返回 EINVAL(22)，标准库却断言必须是 EINTR(4)。本轮把探针的 tick 间隔改成带迭代上限的自旋等待，不再触碰该路径；若 `M` 能推进到 `6504` 即说明计算完成链路可用。测试、重链与审计通过，实机待测。只换 boot，见[当前镜像](docs/current-boot.md)。以下为历史记录。

当前候选：[Run213 panic 首因捕获与逐秒细分](docs/history/run213-panic-cause.md)。Run212的`M=65fe`证明panic已被`catch_unwind`捕获、探针不再消失，但payload与位置被丢弃。本轮加入固定缓冲的panic首因记录（payload+`文件:行`+最后检查点，首个panic胜出、原hook仍写stderr），并把提交后的等待细分为`65b0..65bb`与`65bc`。宿主Rust用例、真实ARM64归档与全量回归通过，实机待测。只换boot，见[当前镜像](docs/current-boot.md)。以下为历史记录。

当前候选：[Run212完成等待分段观测与崩溃自证](docs/history/run212-wait-crash-probe.md)。Run211的`M=65ac`证明`commit()`已成功、失败点在等待完成；`op=13`说明此后没有发出fence等待，`q=1/1`说明提交已退休，探针却被直接终止且未留错误文件。本轮为探针加六个致命信号的备用栈处理（写`CRASH s=.. m=.. pc/lr/sp/fp`）、把compute等待改为每秒tick，并在无错误文件时回显stderr末行。构建与审计通过，实机待测。只换boot，见[当前镜像](docs/current-boot.md)。以下为历史记录。

当前候选：[Run211运行期同步与全阶段进度](docs/history/run211-runtime-sync-progress.md)。Run210的`6503`同时是compute入口与失败标记，原轮询只在status非零时读`metal-error.txt`，无法区分挂起、未报告失败与探针退出。本轮修复Turnip PENDING/ANY/零数量/有限超时同步语义，在compute/render/import/IOSurface内部加入有序检查点，并显示探针退出或真实Metal错误；构建、真实签名探针反汇编与同步/运行时回归通过，实机待测。只换boot，见[当前镜像](docs/current-boot.md)，观察M与GPUE。以下为历史记录。

当前候选：[Run210原生上下文与IB入口](docs/history/run210-native-context-entry.md)。Run209已定位为RAW/ACK成功后idle等待失败；按myron A8xx与13T将BOTH选择移到进入IB前，并补一次上下文/双SRAM初始化与IFPC边界。构建、参考逐词/生产回归及封装审计通过，实机待测。只换boot，见[当前镜像](docs/current-boot.md)，失败拍完整GPUE/GPUR。以下为历史记录。

当前候选：[Run209原生IB层级与运行期闭环](docs/history/run209-native-ib-runtime.md)。修复额外封装将Turnip降到IB2/IB3的问题，按序拼合私有IB1、保留子IB2，补缓存入口和分阶段失败报告。13对象源码重编译与本地回归/封装审计通过，具体实机IOError原因与shader/Metal仍待验收。只换boot，见[当前镜像](docs/current-boot.md)；失败拍完整GPUE/GPUR，不需等待Hello。以下为历史发布记录。

当前候选：[Run199真实Turnip／Metal离屏渲染](docs/history/run199-turnip-metal.md)。固定源码编译用户态驱动与Metal runtime，Native ABI2接入HWSCHED／BO／导入／快照／栅栏，增加真实IOSurface绘制与像素验收。只换boot，目标`GPUR M=650f b=0 q=N/N`；硬件待测，未注册系统Metal插件，不等于Hello GPU合成。Run198已实测缓存命中、扫描worker样本10ms。以下为历史发布记录。

当前待测：[Run198三源驻留缓存／上游优化对照](docs/history/run198-surface-cache.md)。已核对最新AdrenoMetal/Adreno740/GopFramebuffer：多源保留、完整pin/PA/bias/属性核实后的新descriptor复用与缓存维护去重；GPU低VA扩为64MiB容纳3源＋GOP，未扩公开用户权限/放宽审计/提前退休。Run197实机worker23ms（t13/5/4、r0），新性能硬件待测。

当前待测：[Run197整帧驻留与单次提交](docs/history/run197-resident-scanout.md)。整帧IB/设备fence、GOP常驻与源导入缓存，替代逐band的44次页表变更/11次同步提交；原安全审计/未知DMA保留/CPU回退保持。Run196实测n127/v127但worker318ms，持续输出通过不等于性能达标；本轮性能硬件待测，尚非Metal系统合成。

当前待测：[Run196持续GPU扫描输出](docs/history/run196-continuous-scanout.md)。Run195已实测64帧/704band通过，本轮取消64帧限制、处理HFI合法回绕与32位显示fence，保留严格队列/ACK/未知DMA保护；健康看`n>64 v=n s=9/0 h=0`，w回绕、ms为worker耗时。只换boot，尚非Metal层合成。以下保留历史记录。

当前待测：[Run195系统Surface导入修正](docs/history/run195-system-surface.md)。Run194首真实offer后参数无效，CPU回退正常；本轮规范化原只读map/标准pin，区分WB与NC缓存，保留bias并使用源RO PTE。成功看`GPUD n>0 v=n s=9/0/0 h=0`，只换boot；仍64帧试跑、尚非Metal层合成。以下为历史发布记录。

当前待测：[Run194真实系统帧GPU扫描输出](docs/history/run194-gpu-scanout.md)。接入显示后端的真实Surface→分band GPU COPY→GOP→原swap退休；成功路径CPU不复制像素。观察`GPUD n>0 v=n s=9/0 hold=0`，首次最多64帧后回原CPU。只换boot，未操作手机/根盘/分区；这不是Metal/Turnip层合成已接入。原Run193纹理/Alpha已实测通过，原发布物保持。以下保留历史发布记录。

当前待测：[Run193 GPU纹理与分层Alpha合成](docs/history/run193-gpu-compose.md)。真实IOSurface输入，GPU执行纹理复制/裁剪和1–3层透明叠加，512×384输出BO逐像素核对；成功`C4/4 L7/7 g36/54/36 v24/<正数> m3 a4 ok1 p0 e0 u57/0`。Run192的资源/映射阶段已实测通过；只换boot，尚未切换Hello/Metal系统路由。

当前待测版：[Run192 多资源驻留／MB级BO／用户态只读映射](docs/history/run192-resource-vm.md)。一次验证4资源稳定独立GPU地址、约1MiB BO及720×1280 Surface、8程序交错12帧、全部同伴内存检查与映射释放；成功`L4/4 R12/12 g26/44/26 m2 a4 v20/<正数> ok1 p0 e0 u48/0`。只换boot，原Run191实测基线不动；仍受控2D/CPU复制，非系统GPU加速。

OnePlus 15T（一加 15T，fairlady / PLZ110，SM8850）的 Darwin / XNU 早期移植。
当前实测基线：[Run191 可变BO／Surface布局与用户渲染接口通过](docs/history/run191-resource-layout.md)。23:16照片alive61秒、`L4/4 R12/12 g42/68/42 v20/8 ok1 p0 e0 u48/0`及四块2×2四色格，4布局/8程序/12帧48新IB、真实pitch/XY/offset、全像素/保护区/fence/分段读回/CPU呈现与释放关闭通过。最大实测Surface为256×256/73页，129页仍为主机测试；原boot/冻结源码/归档保持，证据`patches/run191/hardware-20261107-2316.json`，尚非系统GPU合成/Metal/3D或长期稳定资格。
当前实测基线：[Run190 持久GPU命令直接取指通过](docs/history/run190-command-bo.md)。21:06照片alive65秒、`n16/16 i2/8 b8/8 g10/20/10 v8/1 ok1 p0 e0 u21/0`及4/3/2/1色带，10次GPU命令发布/20个持久地址IB/10次释放、设备fence、共享面像素/CPU呈现与关闭通过。原实测boot/native字节和Run189基线保持，归档包含实测证据；尚非通用BO/异步NativeAdreno/Turnip/Metal/3D或长期稳定证明。
当前实测基线：[Run189 命令资源/多IB分区批次通过](docs/history/run189-multi-ib.md)。20:43照片alive59秒、`n16/16 i2/8 b8/8 q20/10/10 v8/1 ok1 p0 e0 u21/0`，四图块4/3/2/1色带实际可见；8批20个IB、10份命令资源创建/复用/释放、分区像素与显式fence、CPU呈现及关闭通过。当时系统未显示交接，非Hello/Turnip/Metal/3D或长期稳定证明；原boot/冻结源码/归档保持，证据`patches/run189/hardware-20261107-2043.json`。
当前IB实测基线：[Run188 IB/设备fence/可见测试通过](docs/history/run188-ib-framing.md)。19:16照片四块实际可见，`n16/16 i2/8 b8/8 v8/1 ok1 p0 e0 u21/0`，alive60秒；8轮IB、设备完成、共享页/保护区/回读、CPU呈现及释放/关闭通过，Run187的e212已越过。原发布物保留，尚非系统GPU合成/Metal/3D或长期稳定证明。
Run187实测BO8/8、导入2个通过，但首IB在RAW返回后的gpuIdle失败e212，没有IB完成证明；旧版未区分busy与健康失败，不能直接宣称死锁或唯一根因。原发布物/归档保留。
当前可见测试实测基线：[Run186 GPU产物可见测试带](docs/history/run186-gpu-visible.md)。18:03照片四块蓝/浅蓝/棕/深蓝实际可见，`n16/16 i2/8 v8/1 ok1 u21/0`，alive71秒；GPU→真实IOSurface→内核完成快照→CPU复制显示通过。当时系统copy0、未交接，不代表交接后补绘、零拷贝、Hello/Metal/3D或长期稳定通过；原发布物保留。
当前实测基线：[Run185 IOSurface导入与直接GPU写入通过](docs/history/run185-iosurface-lock.md)，14:27照片确认 `c=1 n=16/16 i=2/8 ok=1 u=21/0 x=4/0`：两张真实surface、八轮GPU写入/直接共享页与保护区检查、交叉回读、释放及关闭全部通过，原BO八轮自检保留。
尚非Metal/3D/Hello GPU合成，不据43秒照片认定长期稳定或UFS故障已修复。原Run185 boot/冻结源码保留，下一步转向GPU产物呈现链，不再重复导入探针。见 `patches/run185/hardware-20261107-1427.json`。
前驱实测基线：[Run181 用户态有界GPU 2D通过](docs/history/run181-gpu-open.md)，原IOKit/八轮私有BO/释放/关闭已通过，Run185在此基础上扩展真实surface。
Run184实测surface创建/布局已通过，但初始锁或解锁KERN_DENIED（u13/35）、未导入。另一次panic为UFS读超时，CPU copy147/0；Run185支线放宽过短读期限，原panic渲染和失败隔离保持。
Run183实测原BO八轮仍通过，但第一张makeSurface返回空（u12/1、i0/0），未进入导入；1不是系统错误码，不据此断定Sandbox根因。旧发布物/源码快照保持。
Run181解决自定义GPU端口的Sandbox兼容门控，并按用户要求撤回Run179 panic画布；Run184照片已确认原panic正文正常显示，UFS超时另行记录。
用户后续确认Run181较慢后仍发生显示交接。[IOSurface接入说明](docs/gpu-iosurface-next.md)记录Run182准备与Run183集成，旧准备快照保留；尚未接通CoreAnimation/Metal/3D呈现。
Run180实测已到用户程序IOServiceOpen（u3/e00002e2），CPU显示交接恢复（copy6/0）；用户GPU连接/绘制尚未成功。Run181保留原签名/信任/只读执行视图，只对固定签名、root、原PID/uniqueid和文本vnode匹配的自有GPU端口授权。
Run179实测alive206秒仍x12/1、无用户GPU调用且无显示交接；原版AMFI此钩子实跑返回0，当前组合指向Sandbox，不把缺ad-hoc继续当作根因。
Run178实测定向入口已触发，但exec返回EPERM、未进入GPU用户调用；另有一次模糊panic，根因未读出，不宣称已根治。
Run177 实测服务/addon 就绪，但用户确认连接和绘制计数不变；`job=5/0` 只证明目录可见，不证明 launchd 执行。不能把此版说成用户态 GPU 已通过。
当前实测基线：[Run176 动态 BO / 双 context 换页绘制通过](docs/history/run176-live-vm.md)，20:32照片确认 `GPUVM s=10/0 n=8/8 A=8da0f6000 B=8da0fa000 ok=1 p=0`，alive=7秒。
两个不同物理 BO 在相同 IOVA 上绘制、双 context 同步及回收通过；不认定长期稳定或用户态 GPU/3D/呈现已完成。
前驱实测基线：[Run175 A2D离屏填充通过](docs/history/run175-2d-chunks.md)。19:46照片确认`GPU2D s=36/0 n=4/4 t=2 h=0/0 f=47320004 px=ff20c0e0 ok=1 p=0`，alive=8秒。
真实像素引擎四轮填充、4096像素结果及CACHE_CLEAN设备完成戳通过，不再只是CP写常量；尚未接动态BO/VM、系统GPU加速或屏幕呈现。
Run174的46词RAW超过固定固件32词上限，Run175按PM4边界拆30/17词并实测通过；原产物保持，不重测旧失败版。
前驱：[Run173串行提交](docs/history/run173-serial-submit.md)，19:11照片`n=256/256 f=47510100 ok=1 p=0`，alive=31秒。
前驱：[Run172真实CP执行与写回](docs/history/run172-lpac-nsh.md)，`s=30/0 cp=1 zap=1 fence=47505538`。
用户随后确认alive继续增长、未进入900e；首CP/签名ZAP/安全退出/设备写回通过，尚无2D/3D或系统GPU呈现证明。
后续主线为[提交/VM/用户态和呈现闭环](docs/gpu-render-next.md)，不要求重测旧900e版本。
Run172根据新Shad0w23333的13T参考及SM8850原厂合同，
补独立SID1/CB1首取指前置与S2CR NSH位；不开LPAC队列，不改PTE/owner/签名/频点。
新内存/RAW入口/四stream watch/33种安全后端及原回归、真实重链/Run36拆包通过。
SID1与NSH同版联合修改，不能独立断定哪一项是900e唯一根因；短时存活不等于长期稳定。
已完成[原厂GPU只读对照](docs/stock-gpu-reference.md)：222MHz在实际频表内，不能据当前191MHz改频。
[Run165 trusted CSW](docs/history/run165-trusted-csw.md)修复保护CSW地址在当前TSB窗口之外的源码合同错误，地址移入既有窗口，不扩大trusted范围；RAW提交前读回验收。
纠正此前ZAP注册判断：厂商PAS明确禁止主动注册SHM bridge，元数据使用独立非缓存页，不改签名/TRUST。
本地真实安全后端/START/CP/ZAP回归及真实XNU重链通过不等于硬件执行成功。[首取指复查](docs/history/run165-cp-first-fetch-review.md)已固定固件RAW处理次序，不建议重复测试Run164/165。
[Run169异步故障](docs/history/run169-async-fault.md)的软件反例及回归通过，但实机仍900e，未捕获到可见首错。
[全链路复盘](docs/history/run169-full-chain-review.md)新增九组原固件指令实验、53次冻结回归与原厂/myron/13T核对；
据此构建[Run170内存前置验收](docs/history/run170-memory-preflight.md)：真实CPU AT/PAR与物理同一性、SID2 319页转换门控，未通过则停在CP前。
新PAR/内存/33种安全后端及原回归、真实重链和正确Run36拆包通过；后续实测两项通过但仍900e，不改缓存策略/权限/频点/签名。
原末行新增C/S计数，不新增HUD行；C/S通过不证明secure DMA或CP/GPU渲染，不要求重测失败版。
根盘、CPU显示/触控和六行HUD不变；原镜像和源码归档保持，见[当前boot](docs/current-boot.md)。
Run104视频确认非空白密码页；Run105用户反馈持续显示，Run106用户反馈已显示Hello但无输入响应、动画很卡。
Run107补原生HID与15T实体键并停用旧采样；实机报告计数增长，用户反馈能触发部分关机页。触控及正常重启未通过，不是日常可用系统。
Run108实测收到触控损坏包0xfe，n=1可能仅为空释放；用户另报panic冻屏，原因未捕获。
Run109已实测真实单点，后续损坏包触发停轮询；Run110改为限速恢复，实机报告绑定/坏包计数。
Run112补真实触点计数与坐标、A8xx固件接入位；Run111 panic 只画出三色条与半个标题，Run113 把 panic 输出改为先捕获再重绘（每秒重绘、条带内进度标记、报告含fb现场），实机确认完整渲染。
Run114 修 UFS 首错被后续 NotReady 覆盖，并嵌入四项 GPU 固件、对 GPUCC 做只读探测；
实机确认 fw=4/4 与 GPUCC 可读；Run115 上电 CX GDSC（gd=1、hw bit31=1）后卡在 AHB 判据，
Run116 按上游 clk-branch 语义修正 AHB，但 GCC 页基址算错导致 data abort；
Run117 改为从 DTB 推导地址并让 GCC memnoc 先只读，实机全绿
（`GPUP g=1 m=1 x=1 h=1 n=1 gm=88000003 a=8000000 cx=fa22f800 hw=82000202`）。
Run118 的 ITCM/DTCM 写入及版本回读已于 2026-11-02 实机通过（`m=3`）。
Run119 已确认 SMMU 可读与 4K 支持，但 ATOSNS=1，标准 ATS 不可用。
Run120 改用上游 Qcom TBU ECATS，临时连接 SID5 路由逐页核对 142 页，结束后恢复；GMU 保持复位。
实机停在空闲 bank 筛选（s=4/3）；Run121 修正 SCTLR.M 判据后已选中bank20并通过context配置/清理，
停在旧ARM TBU预检。Run122改用QTB500后已实机取得DONE/非fault结果及清理通过；
Run123已实机通过142/142页和完整清理；Run124已实机通过162页、常驻SID5和HFI/log指针回读。
Run125实机已通过安全CX调用，timer检查失败源于Mach-O分号注释使MRS未生成；触控身份读数前后不一致。
Run126实机已越过触控AVDD并完成绑定，timer停在错误27；厂商区分播种和实时AO寄存器。
Run127已实机通过安全CX、实时AO推进和162页/SID5/HFI准备；触控仍初始化/绑定通过，实际触点未证实。
Run128已读到CX/MX真实地址/index及双命令完成位，但最终完成条件超时；其通知屏蔽逻辑与上游不一致。
Run129实机已通过TCS门控、双ACK/ready/fresh及清理，s5/0/h1/1；CM3仍复位。
Run130实机停在共享GPLL0软件OPMODE0判据；162页/SID5不变，未写时钟。
Run131实机已通过共享GPLL0投票/lock，停在本地L_VAL高字节未回显导致的全字比较。
Run132实机已通过有效字段核验、PLL lock与475/150时钟配置（s8/0、lock1、gv1）。
Run133合并了Gen8冷启动/HFI，但实机在非缓存arena的bzero/DC ZVA中panic，尚未执行固件。
Run134的NC访存和167页/SID5已实测通过，停在AO屏蔽寄存器读回7f却被要求全32位回显。
Run135实测通过AO屏蔽与冷配置、CM3释放回读0，FW ready超时后重新复位；根因未确认，未到HFI。
Run136已证明CM3执行至bootstrap完成；IOVA4000出现特权指令权限故障，fs408/sy70063。
Run139已实测PERF/BW双成功ACK且不复位。Run140合并HWSCHED队列、真实SQE/实时slice的VRB上下文准备及HWSCHED/KPROF/CORE三步；离线通过待实测，尚无H2F_START/GPU渲染。

## 当前入口

- [当前状态与文档导航](docs/README.md)：先读此页，历史单轮结论不代表当前配置。
- [目录、保留策略与清理记录](docs/workspace-layout.md)：产物、源码、依赖与历史证据分开存放。
- [补丁状态总表](patches/README.md)：包括已撤回、停用、被替代及仍在源码链中的历史修改。
- [组件源码与发布准备](docs/component-repositories.md)：NativeUfs-fairlady、NativeAdreno-fairlady及A8xx适配边界，未推送。

## 当前与回归组合

| 角色 | 目录 | 根盘与状态 |
| --- | --- | --- |
| 当前待测 | `artifacts/current/run189/` | 21H461；命令资源复用/释放、8批20个IB及独立像素分区验收，待实机 |
| IB/可见测试实测基线 | `artifacts/current/run188/` | 21H461；8轮IB/设备fence与共享面/CPU可见呈现通过，b8/8、v8/1；非系统GPU合成 |
| 首IB实测失败 | `artifacts/current/run187/` | 21H461；n8/8、i2/0、e212，空闲检查失败，IB完成未通过 |
| 可见测试实测基线 | `artifacts/current/run186/` | 21H461；GPU产物经CPU复制显示四块色块、v8/1；交接后补绘未验收 |
| GPU导入实测基线 | `artifacts/current/run185/` | 21H461；真实surface/直接GPU共享页/释放关闭通过，原发布物保留 |
| 唯一实测回归基准 | `artifacts/baseline/run90/` | 20H392；一次强制重启恢复 Data 已实测，显示仍空白 |
| 最新实测失败 | `artifacts/current/run149/` | 已越过START，s26/W后再次崩溃；安全参考核查见docs |
| 最新实测失败 | `artifacts/current/run150/` | s25/W=3d02054后报告900e，尚无CP完成证明 |
| 最新实测对照 | `artifacts/current/run160/` | OBS2/117、n582/fs400，真实短观察通过；CP/渲染未验证 |
| 实测受控拒绝 | `artifacts/current/run159/` | ret1/ctl0/0/n0/fs400，116后复位GMU，用户确认继续计时 |
| 实测存活对照 | `artifacts/current/run158/` | PRE、原值0、wp0、B2、fs0，用户确认后续仍计时 |
| 实测失败 | `artifacts/current/run157/` | 暂停值3仍900e，无写后返回/读回标记；故障PC未明 |
| 实测失败 | `artifacts/current/run156/` | 无CP_INIT/非0 WPTR仍900e，无SQE-RET |
| 实测失败 | `artifacts/current/run155/` | B=2后同一s26/W附近仍900e，无CP完成证明 |
| 最新反馈 | `artifacts/current/run154/` | 同一s26/W，无CP完成证据；复盘后转向总线合同 |
| 实测失败 | `artifacts/current/run153/` | 同一s26/W后确认900e，无CP完成证明 |
| 实测失败 | `artifacts/current/run151/` | s25/W后确认900e，CP执行未证明 |
| RAW发送前驱 Run145 | `artifacts/current/run145/` | 最后s26/TX83，随后900e；无ACK或CP完成证明 |
| CP入口前驱 Run144 | `artifacts/current/run144/` | 最后s26，随后报告崩溃；CP完成未证实 |
| 900e前驱 Run143 | `artifacts/current/run143/` | 已完整保存67项dump，未解密崩溃PC；不建议重复启动 |
| Run141 实测前驱 | `artifacts/current/run141/` | START成功、5项分配/80KiB、ack6、rst0 |
| Run140 实测前驱 | `artifacts/current/run140/` | 五步ACK全通过；三slice/ctx吻合，rst0 |
| 特权取指故障前驱 | `artifacts/current/run136/` | b01141516证明固件执行；fs408/va4000/sy70063，未到HFI |
| FW ready超时前驱 | `artifacts/current/run135/` | AO/冷配置/CM3释放回读通过；s4/75/fw0后重新复位，根因未确认 |
| NC/167页实测前驱 | `artifacts/current/run134/` | NC/SID5通过；s2/74停在AO读回7f误拒绝，未释放CM3 |
| CPU访存失败前驱 | `artifacts/current/run133/` | bzero+44/DC ZVA实测panic；未到CM3/HFI；原镜像保留 |
| 时钟实测组合 | `artifacts/current/run132/` | s8/0、lock1、gv1、g100201/h100603；原产物保留 |
| 共享父投票实测 | `artifacts/current/run131/` | USER25、AP vote11与lock通过；s4/57停在L_VAL全字比较 |
| 时钟前置实测 | `artifacts/current/run130/` | s2/53、gp600、软件OPMODE0，尚无时钟写入 |
| ARC完成实测 | `artifacts/current/run129/` | s5/0、a3、h1/1、reset1；162页/SID5保持 |
| ARC实测前驱 | `artifacts/current/run128/` | CX30000/MX30010、index8、a3；最终完成超时，未确认整体成功 |
| CX/timer/内存实测 | `artifacts/current/run127/` | s4/0、t1、hz19200000；162页/SID5准备通过，RCG仍XO |
| 触控初始化实测 | `artifacts/current/run126/` | T1/05、ATTN/r0、b1f；实际触点未证实；timer检查误读播种口 |
| 安全CX实测 | `artifacts/current/run125/` | SCM查询/init9成功；timer软件检查26，旧代码实际缺少MRS；触控身份未证实 |
| HFI准备实测 | `artifacts/current/run124/` | 162/162页、常驻SID5及HFI/log指针回读通过；触控停在AVDD |
| DDR/QTB实测 | `artifacts/current/run123/` | 142/142页匹配真实owned PA，路由/QTB/context清理通过 |
| QTB500实测 | `artifacts/current/run122/` | fence/DONE/非fault输出与清理通过；软件PA解码错误，完整比较未通过 |
| Context实测 | `artifacts/current/run121/` | bank20配置/使能/清理通过；旧ARM TBU预检返回14，未执行转换 |
| ECATS前驱实测 | `artifacts/current/run120/` | 空闲bank筛选失败，尚未编程context或执行ECATS |
| SMMU实测 | `artifacts/current/run119/` | SMMU可读/4K支持，因ATOSNS=1拒绝通用ATS测试；context未改 |
| TCM实测 | `artifacts/current/run118/` | ITCM/DTCM写入及版本回读实测通过（m=3）；DDR块跳过 |
| GPU 供电实测 | `artifacts/current/run117/` | CX域+三分支+GCC memnoc 全绿；不做TCM写入 |
| 触控恢复实测 | `artifacts/current/run111/` | 照片n=f=161、b=1f、e=7后仍持续解码；空帧与真实触点未区分 |
| 触控恢复实测 | `artifacts/current/run110/` | 用户照片n/f=25、b=1f、e=2；全零未复现，持续触控未通过 |
| 单点实测对照 | `artifacts/current/run109/` | 用户确认真实单点，f/n2736后因损坏包停轮询；持续触控未通过 |
| 触控实测前驱 | `artifacts/current/run108/` | 运行轮询0xfe、有效触点未证明，用户报panic正文未显示；原发布物保留 |
| 按键实测对照 | `artifacts/current/run107/` | 报告提交已观察，用户反馈电源界面部分显示；原发布物保留 |
| Hello反馈对照 | `artifacts/current/run106/` | 用户报告Hello、无输入响应及动画卡；保留原发布物 |
| 持续显示对照 | `artifacts/current/run105/` | 用户反馈不再退回HUD；时长、持续刷新及输入未验收 |
| 首帧实测组合 | `artifacts/current/run104/` | 视频确认非空白锁屏，后续成功blank；原发布物保留 |

Run92保留同版根盘/构建输入，Run93保留实测对照与必要源码输入，不新增实测回归基准。
Run93已确认Data初始化和应用扫描，但约12分钟仍无首帧；新诊断见
[Run94记录](docs/history/run94-longrun-seeding.md)。Run95先扩大内存与Data，
见[本轮记录](docs/history/run95-expanded-memory.md)；Run94保留为冻结诊断前驱，不新增实测基准。
Run95已实测扩容且LS到服务RunLoop，仍无首帧；当前[Run96记录](docs/history/run96-display-chain.md)
转向显示服务，不改固件、根盘或容量。
Run96视频已确认早期显示等待被越过，SB后期等MCProfileConnection同步回复；
[Run97视频](docs/history/run97-profiled-wait.md)进一步取得profiled的NEHelper同步等待；
[Run98](docs/history/run98-network-chain.md)进一步取得configd的gethostuuid等待及实际ADT字段缺失；
[Run99](docs/history/run99-platform-uuid.md)补齐原生UUID输入，实测CD/PD已越过旧等待点；
[Run100](docs/history/run100-post-uuid-ui.md)确认SB后期等待ChronoServices订阅，BB/LS主线程在RunLoop；
[Run101](docs/history/run101-chrono-chain.md)进一步采到MCProfileConnection/ActivityKit/CoreDuetContext同步等待；
[Run102](docs/history/run102-mach-peers.md)直接观察Mach2接收进程，不盲禁用服务或假造Setup状态。
17:08视频已实测SB等Chrono订阅、CH等ActivityKit、LA等CoreDuetContext；后期e5不能确认完整发送链，需改进发送时关联。
当前[Run103](docs/history/run103-reply-swap.md)复用匹配XNU已有的special-reply关联，并加入原生17 SwapEnd阶段计数，
同时检查服务依赖和新版尚未重现的空白呈现闭环；不在发送热路径加hook或伪造blank计数。
19:21视频已取得两组重复完整主栈，SB为chronod/e8，CH/LA仍无普通接收PID；SW5各阶段仍0。
Run103视频分析时仅补记端口/服务check-in方向，无需继续补拍Run103。
后继[Run104](docs/history/run104-service-isolation.md)核对同版上游后，最小隔离identityservicesd/locationd作对照；
原205项var保留，仅增加策略及空迁移标记，init207，显示archive/根盘/容量不变，不导入用户态指令fixup或跳过Setup。
10月31日视频确认Enter Passcode系统画面；13:49视频进一步拍到成功blank后退回HUD：
copy/retire=7/7、sample=B:0/n7、SW5七次成功，why5是合法blank原因，不是错误。
后继[Run105](docs/history/run105-idle-display.md)仅新增上游三项防闲置熄屏偏好，init208，
不修改合法blank或解锁；用户反馈画面持续显示，支持熄屏方向，但未隔离单项偏好或验收持续刷新。
后继[Run106](docs/history/run106-ram-keystore.md)核对同版上游，补上显式开启、严格限于RAM环境的状态接口，
保留防熄屏及208项var；旧常驻诊断从14行缩为4行，不提供真实密钥操作，也不同时跳过Setup。
用户已反馈Hello，但输入无响应且动画很卡；文本证据已保存，不代表Setup完成或GPU加速。
后继[Run107](docs/history/run107-hid-buttons.md)补此前缺失的原生IOHIDFamily及事件驱动，按15T实际SPMI v8适配实体键，
停用旧等待栈/空间worker，以KEYS替代SW5，仍四行HUD；不改呈现后端，触控未启用，动画流畅度不保证。
实机报告已增长，用户反馈可触发部分关机页。[Run108](docs/history/run108-touch-start.md)转入S3910触控启动和原生13/4触点报告，
按实际SID3 GPIO9/L4B_E0适配供电，不使用13T/小米接线。GPU取得A840v2/Gen8.2.1及明确固件配置，仍未启用加速。
Run108实测运行轮询收到0xfe，旧n=1不能排除错误释放；另报panic冻屏但无正文。
[Run109](docs/history/run109-touch-protocol-panic.md)修复已重现的v1协商读长缺陷、有界处理损坏包，区分f/n/e，
先绘panic caller/原始格式再格式化；不宣称已确认实机FE或panic唯一根因，无需重刷同版根盘。
用户已确认真实单点，但之后f/n/e固定且显示仍活动；[Run110](docs/history/run110-touch-recovery.md)
修正连续三次损坏便永久停轮询的策略，改为8–250ms限速恢复。Run110照片显示绑定已建立、
坏包累计e=2，但“最初点击全零”重启后未复现；当前[Run111](docs/history/run111-gpu-preflight.md)
补启动阶段与inactive事件重绑定诊断，并首次把A8xx四组件预检编译进内核（只读清单，不碰硬件）。

二者不能混搭根盘或 boot。刷写 `unixnu` 可能擦除整个分区及旧 Data，不能因镜像长度不重叠
就声称旧数据会保留。本次目录清理不连接或操作手机。

`artifacts/firmware/run36-boot.img` 只作为固定 BootShim / UEFI / DTB 的打包输入，
不是第三个推荐回归版本。Run37/38 已撤回，其他旧 boot 和重复构建中间产物不再保留。

## 目录

```text
artifacts/               实测基准、当前候选、固定固件输入
docs/                   当前交接与维护说明
docs/history/           历史逐轮记录，保留当时结论和原始路径
patches/run112/         触点计数/坐标与A8xx固件接入位
patches/run137/         实测FW/HFI/ACK通过、GPUCLK查询NO_ENTRY
patches/run138/         PERF三字ACK被本地误拒绝的历史证据
patches/run139/         PERF/BW双ACK实测、协议合同及启动风险审查
patches/run143/         GX状态/写窗口修复前驱，已报告900e
patches/run144/         GX租约/AHB保护前驱，CP入口后报告崩溃
patches/run145/         微码权限/CP隔离前驱，RAW阶段再次900e
patches/run151/         当前AP SQE前置修复候选
patches/run141/         START/受限RAM服务已实测
patches/run140/         已实测五步控制核前缀
patches/run136/         固件已执行、特权取指故障前驱及实机证据
patches/run135/         AO门槛通过、FW ready超时前驱及实机证据
patches/run134/         NC/167页实测通过、AO误拒绝前驱及实机证据
patches/run133/         DC ZVA panic前驱、原源码及实机证据
patches/run132/         PLL/475/150配置实测前驱
patches/run131/         共享父投票通过、L_VAL回读拒绝前驱
patches/run130/         时钟前驱，共享OPMODE0前置拒绝实测
patches/run129/         ARC完整完成与清理实测前驱
patches/run128/         CX/MX ARC实测前驱；通知门控错误保留
patches/run127/         实时AO读回修正（实机通过）
patches/run126/         计数器机器码修复、PMIC身份与触控初始化实测
patches/run125/         安全CX实测前驱；timer内联汇编错误保留
patches/run124/         Gen8 HFI/log准备及常驻SID5（实机通过）
patches/run123/         全142页QTB硬件验证与清理已实测
patches/run122/         QTB500实测前驱；旧PA比较错误保留
patches/run121/         Context配置/清理实测；旧ARM TBU接口前驱
patches/run120/         ECATS前驱；实机停在bank筛选，证据保留
patches/run119/         GMU DDR/SMMU能力实测，标准ATS不可用
patches/run118/         GMU ITCM/DTCM上传与版本回读（实机确认）
patches/run117/         GCC地址推导修正与memnoc只读采样（实机确认）
patches/run116/         GPU分支时钟修正（AHB延时型）与错误的GCC页基址
patches/run115/         GPU CX域上电序列、回滚与宿主模型
patches/run114/         GPUCC只读探针、GPU固件嵌入与UFS首错保留
patches/run113/         panic捕获重绘增量（实机渲染已确认）
patches/run111/         触控阶段/重绑定诊断、A8xx预检与无硬件动作边界
patches/run110/         触控限速恢复、真实timer模型及SB退出原因
patches/run109/         v1读长/计数/panic源码与真实单点后停轮询证据
patches/run108/         触控启动/0xfe实测、A840核查与只读采集入口
patches/run107/         原生HID、15T实体键、用户电源界面反馈
patches/run106/         上游RAM状态适配、4行HUD和Hello文本反馈
patches/run105/         三项防闲置熄屏偏好及用户持续显示反馈
patches/run104/         两项RAM服务隔离、首次非空白UI及成功blank证据
patches/run103/         原生reply＋SwapEnd定位及实机视频证据
patches/run102/         Mach2接收者定位及ADB视频转录
patches/run101/         SB/chronod/liveactivitiesd定位及实机视频转录
patches/run100/         UUID修复后的SB/BB/LS定位及实机视频转录
patches/run99/          平台UUID输入源码修复及实机视频转录
patches/run98/          NetworkExtension依赖定位和实机视频转录
patches/run97/          profiled/CF定位及实机视频转录
patches/run96/          显示链路定位及视频转录
patches/run95/          已实测扩容及硬件证据
patches/run94/          长时采样、Data空间诊断前驱
patches/run93/          上轮HUD/RPC修正和实测对照
patches/run92/          同版基础及共用打包/验证
patches/archive/        旧补丁、构建器和单测；仅供追溯，不直接重放
drivers/                设备源码与共用测试
scripts/                共用构建、校验与目录迁移工具
out/current/run92/      当前源码快照、对象、内核、预链接、报告
out/current/run94/      新版冻结诊断源、增量对象和离线验收
out/current/run95/      扩容seed、控制台增量、内核和验证报告
out/current/run96/      显示服务冻结采样、增量对象和验证报告
out/current/run97/      服务端/CF双uid冻结采样、增量对象和验证报告
out/current/run98/      profiled/nehelper/configd采样增量及验证报告
out/current/run99/      原生平台UUID输入、冻结ADT生成器及验收报告
out/current/run100/     UUID修复后的显示/LS采样、增量对象和报告
out/current/run101/     ChronoServices服务链采样、增量对象和报告
out/current/run102/     Mach2接收者采样、增量对象和报告
out/current/run103/     原生reply/SwapEnd采样、四对象增量和报告
out/current/run104/     上游依据、207项initial-var源码、两对象增量和报告
out/current/run105/     上游偏好依据、208项initial-var源码、两对象增量和报告
out/current/run106/     RAM状态源码、同版ARM64查询验证、4行HUD及报告
out/current/run107/     HID ABI、SPMI实体键源码、DTB事实及验收报告
out/current/run108/     触控增量、Canoe/vendor依据、A840核查与验收报告
out/current/run109/     协商尾部/损坏包与panic源码增量、模型及验收报告
out/current/run112/     触点计数增量、GPU固件三态、四行HUD与验收报告
out/current/run137/     权限修复实测、查询NO_ENTRY历史证据
out/current/run138/     PERF/BW前驱与三字ACK误拒绝证据
out/current/run139/     PERF/BW双ACK实测前驱
out/current/run143/     原发布镜像和验收报告，900e dump另存crash
out/current/run144/     原发布报告，实机CP入口后崩溃
out/current/run145/     原发布报告，实机s26/TX后900e
out/current/run151/     当前AP SQE前置候选与验收报告
out/current/run136/     特权取指故障前驱与发布时快照（不覆盖）
out/current/run135/     FW ready超时前驱与发布时快照（不覆盖）
out/current/run134/     NC/167页实测前驱与发布时快照（不覆盖）
out/current/run133/     DC ZVA panic前驱与发布时快照（不覆盖）
out/current/run128/     ARC实测前驱、镜像与验收报告
out/current/run127/     CX/timer/内存实测前驱、镜像与验收报告
out/current/run126/     计数器/身份实测前驱、镜像与验收报告
out/current/run125/     安全CX实测前驱、镜像与验收报告
out/current/run124/     HFI/log准备实测前驱、镜像与验收报告
out/current/run123/     142页QTB实测前驱、镜像与验收报告
out/current/run122/     QTB500实测前驱、镜像与验收报告
out/current/run121/     Context实测前驱、镜像与验收报告
out/current/run120/     ECATS前驱构建、镜像与验收报告
out/current/run119/     GMU DDR/SMMU实机停点与能力记录
out/current/run118/     GMU TCM增量与实机回读证据
out/current/run117/     GCC修正增量与实机全绿证据
out/current/run116/     GPU时钟增量与panic证据
out/current/run115/     GPU上电增量与实机证据
out/current/run114/     GPUCC探针/UFS首错增量与实机证据
out/current/run113/     panic重绘增量与实机渲染证据
out/current/run111/     触控诊断增量、GPU预检对象、四行HUD与验收报告
out/current/run110/     触控恢复增量、500包真实timer模型与验收报告
out/build-support/      唯一共享 XNU SDK、必需链接对象、冻结配方
out/ipsw/21H461/        已校验的 Apple 原始输入，不重复保存下载分块
out/inputs/21H461/      BuildManifest、trust、用户态校验报告
out/private/            既有 owner key；不进入历史归档
out/linux-toolchain/    用户目录工具链
out/linux-controller/   当前上游 controller，不是设备补丁目录
archive/evidence/       旧构建的小型报告、日志和镜像元信息
archive/maintenance/    迁移映射、源文件归档、保留哈希与清理清单
```

## 当前验证

```sh
python scripts/test-fairlady-layout.py
python scripts/test-fairlady-matched-userland.py
python patches/run92/test.py
python patches/run92/verify.py
python patches/run93/test.py
python patches/run93/verify.py
python patches/run94/test.py
python patches/run94/verify.py
python patches/run95/test.py
python patches/run95/verify.py
python patches/run96/test.py
python patches/run96/verify.py
python patches/run97/test.py
python patches/run97/verify.py
python patches/run98/test.py
python patches/run98/verify.py
python patches/run99/test.py
python patches/run99/verify.py
python patches/run100/test.py
python patches/run100/verify.py
python patches/run101/test.py
python patches/run101/verify.py
python patches/run102/test.py
python patches/run102/verify.py
python patches/run103/test.py
python patches/run103/verify.py
python patches/run104/test.py
python patches/run104/verify.py
python patches/run105/test.py
python patches/run105/verify.py
python patches/run106/test.py
python patches/run106/qualify-abi.py
python patches/run106/verify.py
python patches/run107/test.py
python patches/run107/board-facts.py
python patches/run107/verify.py
python patches/run108/hardware-audit.py
python patches/run108/test.py
python patches/run108/verify.py
python patches/run109/hardware-audit.py
python patches/run109/test.py
python patches/run109/verify.py
python patches/run110/hardware-audit.py
python patches/run110/test.py
python patches/run110/verify.py
python patches/run111/hardware-audit.py
python patches/run111/gpu-reference.py
python patches/run111/test.py
python patches/run111/verify.py
python patches/run113/test.py
python patches/run113/verify.py
python patches/run114/test.py
python patches/run114/verify.py
python patches/run115/test.py
python patches/run115/verify.py
python patches/run116/test.py
python patches/run116/verify.py
python patches/run117/test.py
python patches/run117/verify.py
python patches/run118/test.py
python patches/run118/verify.py
python patches/run119/test.py
python patches/run119/verify.py
python patches/run124/test.py
python patches/run124/verify.py
python patches/run125/test.py
python patches/run125/verify.py
python patches/run126/test.py
python patches/run126/verify.py
python patches/run127/test.py
python patches/run127/verify.py
python patches/run128/test.py
python patches/run128/verify.py
python patches/run151/test.py
python patches/run151/verify.py
```

当前 Run151 使用 `patches/run151/build.py`，Run92–150 的入口保留为同版基础和前驱；
均拒绝覆盖已发布内核/boot。共享依赖按清理前的链接清单逐项保存，旧绝对路径通过迁移表解析，
不再依赖散落的整套 Run37–90 构建目录。详细复现边界见维护说明。

Run95请求真实分配4 GiB owned memory，Data逻辑1 GiB按需驻留且计入这4 GiB；分配失败必须拒绝启动，
不使用未拥有RAM。原签名/根盘校验及真实Sandbox保留；无SEP、无密码/数据加密保护。
预链接五项资格仍未通过，离线验证不能代替手机实际扩容和全面运行资格。
旧 README 与旧 Actions/打包说明已保存在维护归档，不作为当前启动建议。
