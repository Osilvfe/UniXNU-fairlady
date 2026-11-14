# 当前 boot 与根盘配对

2026-11-14：最新镜像仍为 Run227，实机阶段摘要待反馈；本次仅保存源码。当前状态与尺寸修正见[阶段记录](checkpoint-2026-11-14.md)。

## Run227当前候选：每一拍都带上阶段摘要

Run226 的实时行按预期出现（`r=0 | C2 O=1/0/0 S=0 t=8`），但最终行在显示交接前没拍到。本轮把阶段摘要放进每一拍：`ST=<stage>/<arg>`、`SB=<begin>/<end>/<driver returned>`，并让发布函数在 `dlopen` 后逐条追加 Turnip 的 `Q=<进入>/<内核调用>/<返回>`。任意一帧都可判断卡在提交前、内核提交内还是提交之后。

镜像 `artifacts/current/run227/UniXNU-fairlady-run227-turnip-metal-boot.img`，**只换 boot**。100,257,792 字节，SHA256 `9a10e06b43a3aee07ec0bc3300acccebc0a443a248f848f99efe57c731e21947`。预链接 128,131,072 字节，128 MiB 余量 6,086,656。详见[Run227](history/run227-live-digest.md)，以下为历史记录。


## Run226当前候选：等待期间的实时进度行

Run225 在显示交接前始终没有出现 `GPUE`：失败行原本只在 16 秒等待结束时写入，而探针启动可能要 100 秒以上；交接后内核 HUD 是否继续刷新也没有保证。本轮让运行时实时发布：`device ready`（设备建好）、`C2 committed`（提交返回）、以及每秒一条 `C2 O=…/…/… S=… t=秒`，内核每次轮询重读该文件即可跟随。16 秒结束仍写最终失败行（含 `ST/SB/Q/W`）。

镜像 `artifacts/current/run226/UniXNU-fairlady-run226-turnip-metal-boot.img`，**只换 boot**。100,257,792 字节，SHA256 `38315420e33ed9686d0597c57120754f56969b5f9a3cd038deda38c4e939b3be`。预链接 128,131,072 字节，128 MiB 余量 6,086,656。详见[Run226](history/run226-live-progress.md)，以下为历史记录。


## Run225当前候选：阶段环与提交路径计数

Run224 实测 `r=0 | C2 O=1/0/0 L=1/1/0 S=0 A=0/1 D=0 None W=17/17/0`：命令缓冲已交给调度器（`handed_off=1`），调度器线程也睡过并被提交唤醒（`sleeps=1 wakes_commit=1`），但 16 秒内 `taken_in=0`、`passes=0`——卡在“醒来之后、一趟结束之前”的提交路径。

本轮在探针里打开 `SHENG_DIAG` 阶段环并导出 `nmb_stage_digest`：`ST=<stage>/<arg>`（5 已交出、6 已收下、8 提交开始、9 提交返回、16 提交内步骤，`arg=3` 为驱动返回）；`SB=<begin>/<end>/<driver returned>`。Turnip 侧再加 `Q=<queue submit 进入>/<内核 Submit 发起>/<调用返回>`。

镜像 `artifacts/current/run225/UniXNU-fairlady-run225-turnip-metal-boot.img`，**只换 boot**。100,257,792 字节，SHA256 `5597e538285de43bb119f0c6122f3544320cf44bd89aa99003010f950910ad76`。预链接 128,131,072 字节，128 MiB 余量 6,086,656。详见[Run225](history/run225-stage-trace.md)，以下为历史记录。


## Run224当前候选：调度器交接与通道推进计数

Run223 实测 `GPUE r=0 | C2 S=0/0/0 H=0/0/0/0/0/0 A=0/1 None W=17/17/0 X=4/0`：进程内 `nanosleep` 定义已生效，但 `vkQueueSubmit` 从未发生，六项持有原因也全为零，完成跟踪没有武装。问题在“批次交给调度器”之前或其入口。

本轮失败行改为 `C<raw> O=<handed_off>/<taken_in>/<passes> L=<sleeps>/<wakes_commit>/<gpu_waits> S=<submitted> A=<arms>/<parks> D=<wakes_completion_waiters>`：`O=0/0/0` 是 commit 没交出批次，`O=1/0/0` 是调度器线程没跑，`passes>0` 而 `S=0` 是趟跑了却没提交。

镜像 `artifacts/current/run224/UniXNU-fairlady-run224-turnip-metal-boot.img`，**只换 boot**。100,253,696 字节，SHA256 `e9b3dfe92f072c5a66965ff65606f433b6c509821d7c7ed750eb7e4fe54c3979`。预链接 128,131,072 字节，128 MiB 余量 6,086,656。详见[Run224](history/run224-scheduler-progress.md)，以下为历史记录。


## Run223当前候选：提交前持有原因与进程内 `nanosleep`

Run222 实测 `GPUE r=16 | C2 tl=0 fw=0 mw=0 ca=0 pw=1 None W=17/17/0 X=4/0`：内核 `WaitFence` 17 次全部成功、4 次同步置 FENCE，但完成跟踪线程从未武装（`ca=0`，无时间线/围栏等待），只停泊一次。也就是说围栏与 GPU 都正常，批次根本没进入监视队列，停滞在提交/调度器之前。

本轮把失败行改为 `C<raw> S=<submitted>/<at_commit>/<by_waiters> H=<hoststeps>/<gate>/<checks>/<checksignals>/<eventvalues>/<earliercommits> A=<arms>/<parks>`，直接指出队首被哪个门闩按住；同时把 `nanosleep` 由失效的 `__DATA,__interpose` 改为探针内直接定义（链接期覆盖静态链接进来的 Rust 标准库），真实实现经 `dlsym(RTLD_NEXT)` 取得。

镜像 `artifacts/current/run223/UniXNU-fairlady-run223-turnip-metal-boot.img`，**只换 boot**。100,253,696 字节，SHA256 `b5ceb690fb942dc259c65d64f7bbaa7156fde2a1a554b6b2893a6fcf2f57c7b1`。预链接 128,131,072 字节，128 MiB 余量 6,086,656。详见[Run223](history/run223-completion-holds.md)，以下为历史记录。


## Run222当前候选：完成跟踪轮询计数与围栏等待计数

Run221 实机仍停在 `GPUE Committed after 16 s None`，`q=1/1` 说明内核提交已退休。中途拍到的 `SLP r=16` 是持久 Data 里上一轮留下的旧文件，不能作为转接结论；而 16 秒等待本身用的是 `Condvar::wait_timeout`，并不经过 `nanosleep`，瓶颈在完成跟踪线程。

本轮把 `command_buffer.device().work_counts()` 写进失败行：`C<raw>`、`tl=`（时间线等待）、`fw=`（围栏等待）、`mw=`（错过唤醒）、`ca=`（武装）、`pw=`（停泊）；`tu_knl_darwin.cc` 另以 `tu_fairlady_sync_counters` 导出内核 `WaitFence` 调用/成功/超时、最近围栏、在飞数量、同步置 FENCE 次数与时间线条件等待次数，探针合并为 `W=calls/ok/timeouts X=signals/condwaits`。失败行同时带上睡眠结果 `r=<hex>`；任意线程 panic 摘要移到最前，避免被 74 列截断。

镜像 `artifacts/current/run222/UniXNU-fairlady-run222-turnip-metal-boot.img`，**只换 boot**。100,253,696 字节，SHA256 `8d61f0ff3b5b1cd976adf4bb7189a8e986c9ea7c284d95f38738591155a663b8`。预链接 128,131,072 字节，128 MiB 余量 6,086,656。详见[Run222](history/run222-completion-poll.md)，以下为历史记录。


## Run221当前候选：进程级 `nanosleep` 剩余时间转接

Run220 实测 `SLP m=0 s=0 r=16 u=0 c=0 t=31`：`nanosleep({0,1ms}, NULL)` 与 `nanosleep({1s,0}, NULL)` 都成功，`usleep` 与 Mach 信号量正常，只有带剩余时间指针的形状返回 `16 = EBUSY`。Rust 的 `thread::sleep` 总是把同一个 `timespec` 同时作为请求与剩余时间，因此本进程每个 Rust 睡眠都失败，`unix.rs` 的断言随即 panic，完成跟踪线程死亡、命令缓冲停在 `Committed`。

本轮新增 `nanosleep-interpose.c`：构造函数用 `dlsym(RTLD_NEXT, "nanosleep")` 取原实现，替换实现以 `real_nanosleep(&wanted, 0)` 丢弃剩余时间指针，并通过 `__DATA,__interpose` 对整个探针进程（含 Metal/Turnip 运行时线程）生效；成功时剩余时间写零，被中断时回填完整请求，`errno` 保留。构建报告记录 `probe_interposes_nanosleep_without_remainder=True`，`test-crash.py` 校验源码与签名后探针确实带 `__interpose` 段。

镜像 `artifacts/current/run221/UniXNU-fairlady-run221-turnip-metal-boot.img`，**只换 boot**。100,245,504 字节，SHA256 `2e51049d30e149522cf6f2ae35ea9dc4df8a8651d3c5b5e3c75c5841d5441b69`。预链接 128,131,072 字节，128 MiB 余量 6,086,656。详见[Run221](history/run221-nanosleep-interpose.md)，以下为历史记录。


## Run220当前候选：nanosleep 形状与跨线程 panic 可见性

Run219 自检结果为 `SLP n=0 u=0 c=0 t=31`：`semaphore_create` 成功、`semaphore_timedwait` 返回 `0x31 = 49 = KERN_OPERATION_TIMED_OUT`（1 ms 超时的正确值），`nanosleep({0,1ms})` 与 `usleep` 也都成功。因此 Run213 的 EINVAL 不是信号量不可用，而是**参数形状**：标准库传 `{tv_sec=1, tv_nsec=0}` 并把同一 `timespec` 当作剩余时间。

本轮自检扩展为 `SLP m=<{0,1ms}> s=<{1s,0}> r=<带 rmtp> u=<usleep> c=.. t=..`，可直接定位是哪一种形状被拒；同时 `panic-record::summary()` 把任意线程的首个 panic 追加到失败信息（`... | thread ... panicked at ...`），用于确认完成线程是否已死。

镜像 `artifacts/current/run220/UniXNU-fairlady-run220-turnip-metal-boot.img`，**只换 boot**。100,245,504 字节，SHA256 `eb76790cce854884e985624419182b669b75fbb9b07fd83479382f96a1992f05`。预链接 128,131,072 字节，128 MiB 余量 6,086,656。详见[Run220](history/run220-nanosleep-shapes.md)，以下为历史记录。


## Run219当前候选：完成跟踪停滞与阻塞原语自检

Run218 实测 `GPUE Committed after 16 s None`、`GPUR M=14 E=e00002d5 b=0 op=13/0 q=1/1 r=0 cm=19/19/0 kg=3`：内存预算已生效（不再被 jetsam 击杀）、GPU 提交也已退休（`q=1/1`），但命令缓冲状态在 16 秒内始终是 `Committed`，且之后没有任何 fence 等待调用（`op=13` 为 BoCpuMap）。问题在运行时自己的完成跟踪线程，而不是 GPU。

本轮 `metalErrorPoll()` 改为每次刷新重读 `/private/var/ngpu/metal-error.txt`（仍 96 字节/0600/`O_NOFOLLOW`），使 HUD 跟随文件内容；探针在进入 Metal 前写入 `SLP n=<errno> u=<errno> c=<kr> t=<kr>`，覆盖 `nanosleep`、`usleep`、`semaphore_create`、`semaphore_timedwait` 四项，随后会被真正的错误信息覆盖。

镜像 `artifacts/current/run219/UniXNU-fairlady-run219-turnip-metal-boot.img`，**只换 boot**。100,245,504 字节，SHA256 `928fb8670ecd1e7f4321225e254120e8fde8c816cdd32a789b37cff40fcc9e1c`。预链接 128,131,072 字节，128 MiB 余量 6,086,656。详见[Run219](history/run219-sleep-survey.md)，以下为历史记录。


## Run218当前候选：每进程内存上限与受控预算

Run217 的 `GPUE X=9 R=1/7` 已确定含义：jetsam `namespace=1`、`code=7` = `JETSAM_REASON_MEMORY_PERPROCESSLIMIT`。探针在 compute 提交后跨越自身每进程内存上限，被内存看门狗按 SIGKILL 结束——这解释了为什么自旋版（Run215）与阻塞版（Run216）都死在同一个 `65bc`：触发者是内存，不是等待方式。

本轮探针在 `main` 起始调用 `memorystatus_control(MEMORYSTATUS_CMD_SET_JETSAM_TASK_LIMIT=6, getpid(), 1536, NULL, 0)` 申请有界预算，并新增 `com.apple.private.memorystatus` 授权；只影响本探针，不修改系统级 jetsam。内核同时在退出行显示 `FP=<峰值MB>/<上限MB>`。

镜像 `artifacts/current/run218/UniXNU-fairlady-run218-turnip-metal-boot.img`，**只换 boot**。100,245,504 字节，SHA256 `0e63fcb14ada00b9daea3ec8f8dd607073a7f3dafd8c3833f0b79a16a9fa7447`。预链接 128,131,072 字节，128 MiB 余量 6,086,656。详见[Run218](history/run218-jetsam-budget.md)，以下为历史记录。


## Run217当前候选：读取内核退出原因

Run216 实测 `GPUE X=9 M=65bc stderr empty`、`GPUR M=65bc E=0 b=0 op=4/0 q=1/1 r=0 cm=18/18/0 kg=f`。这一版等待已是 `Condvar::wait_timeout` 阻塞、没有自旋，却仍在同一检查点被 `SIGKILL`；同时 `op=4`(`BoFree`) 与 `kg=f` 表明崩溃前运行时已进入释放阶段。因此“CPU 自旋触发上限”不足以解释，必须看内核记录的原因。

本轮在持有 proc 引用后读取 `p_exit_reason->osr_namespace/osr_code`，显示为 `GPUE X=<xstat> R=<ns>/<code>`：1=jetsam（2 高水位、7 单进程上限、100 CPU 上限）、23=guard（1 vnode、3 mach port、5 JIT）、30=端口空间。

镜像 `artifacts/current/run217/UniXNU-fairlady-run217-turnip-metal-boot.img`，**只换 boot**。100,245,504 字节，SHA256 `ae2b11db9a5aa90e5f2e152415168d74aa123f6c85dc631fd80deb47ad8f5807`。预链接 128,131,072 字节，128 MiB 余量 6,086,656。详见[Run217](history/run217-exit-reason.md)，以下为历史记录。


## Run216当前候选：CPU 上限击杀与阻塞等待

Run215 实测 `GPUE X=9 M=65bc stderr empty`、`GPUR M=65bc E=0 b=0 op=13/0 q=1/1`。按 Darwin 的 `W_EXITCODE(ret,sig)=(ret<<8)|sig`，`X=9` 就是退出码 0、信号 9（SIGKILL），而该值来自 `kern_exit.c` 的 Mach 异常/jetsam 收尾路径；唯一匹配的触发点是 `kern_memorystatus.c` 的 `jetsam_on_ledger_cpulimit_exceeded()`（`JETSAM_REASON_CPULIMIT`）。探针的 1 秒 100% CPU 自旋正好撞上 launchd 作业的线程 CPU 限额，于是被静默击杀——Run214/215 的“消失”都是这个原因。

本轮改用 `Condvar::wait_timeout` 阻塞（pthread 路径，不经过 `__semwait_signal`）；若平台立即返回则记录 `0x65be` 并改为纯轮询，绝不自旋，避免再次触发 CPU 击杀。`0x65bd` 表示真的阻塞过。

镜像 `artifacts/current/run216/UniXNU-fairlady-run216-turnip-metal-boot.img`，**只换 boot**。100,245,504 字节，SHA256 `95a450516f09c74bb4bfa47b86803c1a39fd4e98f53ea23ac856999bf21f17d0`。预链接 128,131,072 字节，128 MiB 余量 6,086,656。详见[Run216](history/run216-cpulimit-blocking-wait.md)，以下为历史记录。


## Run215当前候选：探针存活性的内核确证

Run214 实测 `GPUE PROBE exited M=65bc; stderr empty`、`GPUR M=65bc E=0 b=0 op=13/0 q=1/1`。`65bc` 之后既没有 panic 文本、也没有 `CRASH` 扩展错误文件、也没有任何新 tick，因此“进程已退出”与“进程活着但卡住”无法区分；而旧实现只要一次 `proc_find` 不匹配就把 `probeLife` 永久置为 2，本身就可能误判。

本轮在首次看到探针时保留 proc 引用，之后直接读 `proc_is_zombie()` 与 `p_xstat`，只有真正僵尸才报告退出，并把状态显示为 `GPUE X=<xstat>`（高 8 位信号、低 8 位退出码，`X=900` = SIGKILL）；未拿到引用前不再宣称退出。自旋等待同时去掉 `yield_now`，只做 `spin_loop`。

镜像 `artifacts/current/run215/UniXNU-fairlady-run215-turnip-metal-boot.img`，**只换 boot**。100,245,504 字节，SHA256 `4715e591bd103d89bd90844f93ff4d4ec6290e4f3ee5e6f188ac4d6f338e9c35`。预链接 128,131,072 字节，128 MiB 余量 6,086,656。详见[Run215](history/run215-probe-liveness.md)，以下为历史记录。


## Run214当前候选：睡眠 EINVAL 与无阻塞等待

Run213 实测 `GPUE assertion left == right failed, left: 22, right: 4 @unix.rs:594 m=65bc`、`GPUR M=65fe`。与同一 rustc 提交的标准库对照，594 行是 `std::thread::sleep` 里 `assert_eq!(r, EINTR)`：Darwin 分支把 `nanosleep` 失败后的 errno 直接当返回值，于是 EINVAL(22) 撞上期望的 EINTR(4)。内核侧 `__semwait_signal_nocancel()` 只有三种 Mach 结果算正常，其余一律返回 EINVAL，说明本环境的 Mach 信号量定时等待不可用。

本轮把 `finish_compute()` 的 tick 间隔改为 `spin_wait(1s)`：`Instant` 预算 + `spin_loop` + 周期性 `yield_now`，并加 4000 万次迭代上限，完全避开 `nanosleep`。

镜像 `artifacts/current/run214/UniXNU-fairlady-run214-turnip-metal-boot.img`，**只换 boot**。100,245,504 字节，SHA256 `5e97a7b15afa78732d4af9cad58150c571c9cb309247c0c09fc0750c613adfe0`。预链接 128,131,072 字节，128 MiB 余量 6,086,656。详见[Run214](history/run214-sleep-einval.md)，以下为历史记录。


## Run213当前候选：panic 首因捕获与逐秒细分

Run212实测`GPUE panic`、`GPUR M=65fe E=65fe b=0 op=13/0 q=1/1 r=0 cm=18/18/0 kg=3`，HUD持续刷新（`copy=25/0 retire=24`、触控有上报），说明panic已被`catch_unwind`捕获、探针不再消失；但旧代码只写死字面量`panic`，根因未知。

本轮新增`panic-record.rs`：记录第一个panic的payload与`文件:行`（固定160字节、不分配内存、只保留ASCII、首个panic胜出），原hook继续写stderr；`checkpoint()`同时发布`LAST_STAGE`，失败信息追加`m=<最后检查点>`。`finish_compute()`改为先写`0x65b0+tick`、再读状态、再写`0x65bc`、最后睡眠，使`m=`可区分commit内部、status读取与tick间隙。

镜像`artifacts/current/run213/UniXNU-fairlady-run213-turnip-metal-boot.img`，**只换boot**。100,245,504字节，SHA256 `f0f82555df6d6c5f686df5344802c788d389a5034637ca78571a47c8abfa96f2`。预链接128,131,072字节，128MiB余量6,086,656字节。详见[Run213](history/run213-panic-cause.md)，以下为历史记录。


## Run212当前候选：完成等待分段观测与崩溃自证

Run211实测`GPUE PROBE exited M=65ac`、`GPUR M=65ac E=0 b=0 op=13/0 q=1/1 r=0 cm=19/19/0 kg=3`：`65ac`在`commit()`成功返回之后，`op=13`（BoCpuMap）说明提交后未再询问fence，`q=1/1`说明一次Turnip提交已退休，而探针在没有`metal-error.txt`的情况下被终止。

本轮探针安装`SIGSEGV/SIGBUS/SIGILL/SIGFPE/SIGABRT/SIGTRAP`处理器（独立备用栈），把`CRASH s=<信号>/<code> m=<阶段> pc/lr/sp/fp`写入原错误文件后`_exit`；compute等待改为每秒读一次状态并写`0x65b0..0x65bb`tick；探针消失且无错误文件时，内核回显`fgpu-stderr.log`末行（`GPUE S:...`）或`stderr empty`。

镜像`artifacts/current/run212/UniXNU-fairlady-run212-turnip-metal-boot.img`，**只换boot**。100,241,408字节，SHA256 `964dc48a17dc8a47ecda4fdfa243283106e913ae355719990f9c344606a38f2e`。预链接128,114,688字节，128MiB余量6,103,040字节。详见[Run212](history/run212-wait-crash-probe.md)，以下为历史记录。


## Run211当前候选：运行期同步语义与全阶段进度

Run210实测`GPUR M=6503 E=0 b=0 op=3/0 q=1/1 r=0 cm=18/18/0 kg=3`，首次提交完整退休；但M6503同时是compute入口和compute失败保留值，无法据此判断挂起还是未报告错误。本轮修复Turnip的`VK_SYNC_WAIT_PENDING`假成功、`WAIT_ANY`吞device-lost、零数量wait超时与有限超时换算，fence等待不再持`submit_mutex`；在compute、render draw、host import和实际IOSurface路径加入有序检查点，并让status=0时也读取`metal-error.txt`，探针退出显示`GPUE PROBE exited M=...`。

镜像`artifacts/current/run211/UniXNU-fairlady-run211-turnip-metal-boot.img`，**只换boot**。100,241,408字节，SHA256 `e91512b1e7c6f6eb6edceee471e854f16e877162104bbd05b5dc96e6700fa6d0`。同步/运行时/真实签名探针反汇编回归、完整重链与封装/签名/根盘审计通过；预链接128,110,592字节，128MiB余量6,107,136字节。观察M是否经`65a0..65af`到`65c0`、`65d0`、`65e0`并最终`650f`；若停住，该值即具体用户态操作。详见[Run211](history/run211-runtime-sync-progress.md)，以下为历史记录。

## Run210实测更新：首次Native提交已完成，计算验收进行中

13:09照片为`GPU gpu-user-ready`、`GPUR M=6503 E=0 b=0 op=3/0 q=1/1 r=0 cm=18/18/0 kg=3`。一份工作已完整经过设备fence和后置cache检查并退休，已越过此前idle失败；`6503`是计算验收入口，不是失败码，也不表示计算结果已经通过。下一阶段为6504绘制、6505导入，最后仍需完整650f与像素验收。此时不急于替换镜像，先观察M/q/cm后续变化。证据追加于`out/current/run210/analysis/hardware/`，不改已发布镜像/源码归档；这一组改动的各自贡献尚不能从单张照片分离。

## Run210当前候选：IB入口双线程与上下文初始化

镜像`artifacts/current/run210/UniXNU-fairlady-run210-turnip-metal-boot.img`，**只换boot**。Run209已定位为RAW/ACK成功后idle等待耗尽、私有fence0/1，不是校验拒绝。

对照myron A8xx与13T：BOTH必须在进入用户IB前选择，Run209选择位置仍太晚；同时缺少Native owner的上下文时间戳/资源表/计数与双SRAM初始化。本轮用31词固定KMD RAW完成一次context-entry，30词用户RAW在IB外选择BOTH并加IFPC边界；两者均遵守原32词上限。用户reset/低寄存器仍拒绝，不重试、不延长超时、不读取RAW期间受限GX。

100,237,312字节，SHA256 `ea8ae0b603e5237e1b83f33a93a4e93c2b70839d7cff086f33457d765e2419ad`。13对象源码重编译/重链，实际参考prologue执行/逐词比较、生产失败隔离回归及Run36封装/签名/指令/根盘策略审计通过。预链接128,110,592字节，128MiB余量6,107,136字节，真实库/探针/签名原字节保持。

失败拍完整GPUE/GPUR；第五行`RUN s/t/a/i/f/x/ao/c`中s9/s10为上下文传输/idle，c为上下文是否完成；原阶段保留。目标仍是**M650f/E0/b0/q=N/N、N>0**及实际像素验收，实机待测。详见[Run210](history/run210-native-context-entry.md)，以下为历史记录。

## Run209当前候选：修正IB层级与运行期提交闭环

镜像`artifacts/current/run209/UniXNU-fairlady-run209-turnip-metal-boot.img`，**只换boot**。Run208实测op5/e00002ca、q0/0、cm5/5/0、kg3，没有CHK；这是IOError，不能据此认定已执行shader。

源码发现额外私有IB列表将Turnip顶层降到IB2、子IB推到IB3；固定Mesa明确指出部分并发逻辑在IB2会挂起。本轮将已验证/重定位的顶层按序拼成单私有IB1，保留子IB2；补上游UCHE入口维护/BOTH线程，seal逐词核对私有原快照和精确首尾。任何边界/预算/校验失败均不发送，不扩大权限。

原第五行失败时给GPUE RUN s/tx/ack/idle/f/x，区分RAW、idle、私有fence及cache前后错误；CHK仍优先，六行HUD不变。完整通过仍需**M650f/E0/b0/q=N/N、N>0**。失败只拍完整GPUE＋GPUR，不必等待Hello。

100,237,312字节，SHA256 `71a4fc4fcaab01b449193299b412038423afd3a3b3f5efdf99dd834ba86e6030`。13对象源码重编译/重链、生产submit/execute与IB层级/失败隔离ASan/UBSan、原回归及Run36封装/签名/指令/根盘策略审计通过；预链接128,110,592字节，128MiB余量6,107,136字节。真实库/探针/签名原字节和所有硬件安全约束保持。具体实机IOError是否由该布局缺陷触发仍待测试，详见[Run209](history/run209-native-ib-runtime.md)，以下为历史记录。

## Run208当前候选：发包清单与整批预检

镜像artifacts/current/run208/UniXNU-fairlady-run208-turnip-metal-boot.img，**只换boot**。Run207新b70d90001仍是提交前拒绝：CP_BARRIER单词1，q0/0，原map保持kg3/cm5/5/0；不是GPU超时。

本轮不只补当前包：固定Tu全部源码的304处常量直发点、53个名字/52种opcode逐项分派并有正常样例，动态state-load/generic另列。成组补查询计数、5/7/9词内存运算、onchip/RAM事件、wait/scratch/RMW、draw/dispatch/VSC等；内核pseudoreg/SMMU/KMD仍拒绝。整批继续检查安全可解析的后续命令并收集最多5个不同拒绝头；任何失败都不送GPU，在原第五行显示GPUE CHK n/h，不增HUD行。并非保证所有动态shader/descriptor或包变体通过。

100,233,216字节，SHA256 de22403e62a3a96792d47c3660fd12cb02bd7e990a7b5256530be0d6ffec0756。13对象源码重编译/重链、原回归/新增83组正常包（56个opcode）及ASan/UBSan边界/短形状测试、Run36封装/签名/指令审计通过；预链接128,110,592字节，128MiB余量6,107,136字节。真实渲染器/探针/签名/trust/addon原字节复用。

失败拍完整GPUE/CHK＋GPUR，保留全部h、b/op/q即可，无需等Hello；终点仍是M650f/E0/b0/q=N/N、N>0和像素验收。原根盘/UEFI/4GiB/1GiB RAM Data/init208、触控/原panic/六行HUD/物理写入OFF与UFS期限/无重试保持。硬件待测，详见[Run208](history/run208-packet-preflight.md)。以下为历史记录。

## Run207当前候选：真实Turnip起步控制流与amble生命周期

镜像artifacts/current/run207/UniXNU-fairlady-run207-turnip-metal-boot.img，**只换boot**，原21H461根盘不变。Run206实测kg3/cm5/5/0，标准BO映射已通过；新b709b0002/op5/e00002c7是CPU快照校验器拒绝CP_BV_BR_COUNT_OPS，q0/0说明尚未接受Native提交，不是GPU超时。

本轮按实际Mesa/生成PM4头补typed BV/BR计数、CCHE invalidate、tracked-reg写及CP_SET_AMBLE；非空BR/BV amble递归快照/重定位，KMD类型3仍拒绝。私有根区加固定双线程draw-state/amble清理尾，再由原父流写fence，未知完成不释放；32词raw上限和19词封套不变。没有只把未知包整类放行或改硬件。

100,229,120字节，SHA256为78e11ae2ef6ae0d95fce5f910c8456a12bed1263075d04e34473dc72b1bdacf3。13对象源码编译/重链、原回归/新增真实Mesa起步片段与生产execute ASan/UBSan、Run36封装/签名/指令/只读策略审计通过；预链接128,110,592字节，余量6,107,136字节。真实渲染器/探针/签名/trust/addon与Run206逐字相同。

仍拍完整GPUE＋GPUR，重点b/op与q是否离开0/0；完整通过必须M650f/E0/b0/q=N/N、N>0。原UEFI/128MiB限制、4GiB/1GiB RAM Data/init208、触控/原panic/六行HUD/物理写入OFF及UFS约束保持。硬件待测，详见[Run207](history/run207-native-control.md)，以下为历史记录。

## Run206当前候选：标准 BO map/unmap 的定向 MIG 权限

镜像artifacts/current/run206/UniXNU-fairlady-run206-turnip-metal-boot.img，**只换boot**，原21H461根盘不变。Run205实测TU cpu2/kr35/n0/20480/a0：0x35是KERN_DENIED，租约已成功，失败在完整映射调用；不是errno35或GPU超时。

本轮在原kobject策略回调之后，仅为原签名root探针、实际Native客户端、owner task和有lease的公共BO补标准MIG2863/2864授权。原回调、其他拒绝码/服务、生成MIG验证、task转换与IOKit/VM检查保留；不改硬件/PM4/SMMU。拒绝是否确实命中该门控仍需kg实测，不能仅凭原始错误认定。

100,225,024字节，SHA256为9d1790d025b8f422ea77b5384bd22f6ce2d04a3c4a17c8eb1e4a90eab2e8acd5。13个内核对象源码编译/重链，原回归/新增生产decoder及owner/lease政策ASan/UBSan、Run36封装/签名/指令审计通过；预链接128,110,592字节、128MiB余量6,107,136字节。Run205真实渲染器/探针/签名/trust/addon逐字复用。

仍只看完整GPUE＋GPUR：kg3表示实际map拒绝命中并获准，kgf表示map/unmap均有获准；cm确认本地map结果。最终目标M650f/E0/b0/q=N/N且N>0。原UEFI/4GiB/1GiB RAM Data/init208、触控/原panic/六行HUD/物理写入OFF与UFS期限保持。硬件待测，详见[Run206](history/run206-native-kobject.md)。以下为历史发布记录。

## Run205当前候选：Turnip内部映射首因／短映射回收

镜像artifacts/current/run205/UniXNU-fairlady-run205-turnip-metal-boot.img，**只换boot**。Run204仍报Vulkan -5，cm0/0/0只说明未记录完成的本地map RPC，当前具体根因尚未确认。新版本实际重编译Turnip Darwin backend，把内部租约/映射阶段、原始kr、长度/地址条件直接送到GPUE；不再凭泛化结果改硬件或放宽沙箱。

同时修复成功短映射的回收顺序，撤映射失败保留lease。用户库与探针重新按原4KiB页签名，仅更新自己的两个trust条目；原UEFI/根盘/共享BO/VM/沙箱边界/触控/panic/物理写入OFF保持。

100,225,024字节，SHA256为095e03773d9d3c625bc062299e2fd0084d2c11d1e65846134a56945ad9148b15。真实Turnip单对象/dylib与12内核对象源码重编译/重链、原回归/新增mapper ASan/UBSan及封装/签名/指令审计通过；预链接余量保持6,123,520字节。失败拍完整GPUE（TU cpu/kr/rpc/c/n/a）＋GPUR。硬件待测，详见[Run205](history/run205-turnip-transport.md)，以下为历史记录。

## Run204当前候选：Native共享BO及CPU映射合同

镜像artifacts/current/run204/UniXNU-fairlady-run204-turnip-metal-boot.img，**只换boot**。Run203已越过库加载，现报Vulkan -5（内存映射失败）、q0/0。按上游命名VM对象分配公共BO，prepare固定页后kernel/user统一WriteCombine属性；私有命令/fence与host import原路径保持。

仅本Native client增加map RPC owner/目标task/cache/flags检查，GPUR新增cm=成功/已返回次数/首个IOReturn错误，仍为六行HUD。不以BoCpuMap/Note成功替代真正映射成功。UEFI/根盘/触控/原panic/物理写入OFF与原沙箱/签名边界不变。

100,229,120字节，SHA256为83980dc4e912d8a08c293ad5ab030c11e11bdd16cb95d9ff2b0fc21130be8c3c。12对象源码重编译/重链、原回归/新增内存与RPC ASan/UBSan及封装/签名/指令审计通过；预链接与原6,123,520字节余量保持。

失败拍完整GPUE＋GPUR（含cm），最终目标仍为M650f/E0/b0/q=N/N且N>0；硬件待测。详见[Run204](history/run204-native-bo.md)，以下保留旧版发布记录。

## Run203当前候选：精确探针／Turnip库的沙箱映射修复

镜像artifacts/current/run203/UniXNU-fairlady-run203-turnip-metal-boot.img，**只换boot**。Run202已确认库完整性通过、沙箱禁止mmap，并未进入Vulkan。本轮只对原已验签探针与固定Turnip vnode/CDHash的private R/RW/RX映射增加Sandbox局部例外；其他MAC/AMFI/签名逐页校验与全局沙箱保持，不开放W+X。用户程序、库及trust字节不换。

100,229,120字节，SHA256为5269d18d9ed5c835a00b5ad67737faa1ff3f6c648903e27a840ddca99e25c4c7。12对象源码重编译/重链、原回归/新增MAC身份ASan/UBSan与封装/签名/指令审计通过；预链接仍128,094,208字节、余量6,123,520字节。

原UEFI/128MiB限制、4GiB/1GiB RAM Data/init208、根盘/触控/原panic/六行HUD/物理写入OFF保持。失败拍完整GPUE＋GPUR；最终成功仍要求M650f/E0/b0/q=N/N且N>0，不将Note或库装载通过当作Metal渲染。硬件待测，详见[Run203](history/run203-library-mmap.md)。以下保留旧版发布记录。

## Run202当前候选：库完整性／dyld首个实际原因

镜像`artifacts/current/run202/UniXNU-fairlady-run202-turnip-metal-boot.img`，**只换boot**。Run201确认dlopen失败但原因被长路径截断；本轮提取首个实际原因，并先核对实际库的长度／所有权／mode／ARM64 dylib头与完整已签名文件SHA256。LIB失败时显示原安装器A五项计数，未确认前不猜改GPU或关闭安全校验。

100,225,024字节，SHA256 `9bbc640551ec8e3e1c8c6bc79d5b6c8e0973d7f74e6799913958b9f6c8763206`。11对象源码重编译／重链、原回归及生产库预检／嵌套原因解析ASan/UBSan通过；保留原压缩余量、Run36封装、根盘／触控／panic／物理写入OFF。

失败只拍**完整GPUE＋GPUR**，不必等Hello。实际Metal渲染未验收；详见[Run202](history/run202-library-load.md)。

## Run201当前候选：Vulkan原始失败信息／精确回写范围

镜像`artifacts/current/run201/UniXNU-fairlady-run201-turnip-metal-boot.img`，**只换boot**。正确Run200照片不是memfail，而是Metal device的6501失败、q0/0；本轮捕获真实dlopen／nmb错误到固定GPUE行，不依赖Native重新打开，GPUR保留结果。另修复CP_REG_TO_MEM固定4096字节的过度／不足校验，保留所有写权限及隔离约束，不猜改电源／SMMU。

100,225,024字节，SHA256 `fd69d31557adae9a82027d1ac12b454fc4338f8a425713a62994efadaaabd472`；11对象源码重编译／重链、主机回归／密码学／ASan/UBSan、Run36封装／签名及指令审计通过。原Run200压缩策略／NativeUfs档案字节复用，预链接仍128,094,208字节；根盘、UEFI、触控、panic及物理写入OFF不变。

失败只拍**完整GPUE＋GPUR两行**；成功仍须`M=650f E=0 b=0 q=N/N`、N>0。尚未修复未经识别的device错误，也未取得真实Metal渲染资格。详见[Run201](history/run201-vulkan-device.md)。

## Run200当前候选：Native入口修复／原签名表压缩

镜像`artifacts/current/run200/UniXNU-fairlady-run200-turnip-metal-boot.img`，**只换boot**。修复Native阶段错误套用早期自检固定计数的服务打开拒绝；保留空图／所有者／引用／页表／双CB及隔离审计，GPUR早期错误不再被GPUD覆盖。原签名哈希表无损存储压缩，UFS还原后只读保护，仍用原RSA／SHA256及逐块校验，不改根盘、UEFI、触控或panic。

100,225,024字节，SHA256 `672b6d03ccea82efa58a489a488b0ea034ad653dd620c9aaa0ac97cf828a8f8c`。预链接内核128,094,208字节，减少约4.16MiB，给128MiB限制下的后续驱动留下约5.84MiB；外层boot只小24KiB。构建、原回归、新策略密码学与Native报告ASan/UBSan、Run36封装／签名／指令审计通过。

目标 **`GPUR M=650f E=0 b=0 op=…/0 q=N/N r=0`（N>0）**。失败只补完整末行；q测试后不增长正常。硬件待测，仍不宣称系统Metal合成／60fps。详见[Run200](history/run200-native-packed-root.md)。Run199发布物不变。

Run199最新实测（18:15）：旧扫描输出`n637 ms10 t0/5/4 r1/3 h0`正常，但没有GPUR。已确认HUD在缺少Native结束Note时会隐藏早期阶段／错误，故**Metal／Turnip尚未验收**，不能以GPUD继续增长替代。详见[实测及体积分解](history/run199-turnip-metal.md)。本次仅追加证据／文档，原发布物不变。

## Run199当前候选：真实 Turnip／Metal／IOSurface 离屏验收

镜像`artifacts/current/run199/UniXNU-fairlady-run199-turnip-metal-boot.img`，**只换boot**。真正编译的Turnip／IR3／metal2vulkan接入Native ABI2有界后端，执行计算、绘制、host import及真实IOSurface像素验收；不是注册假Metal设备。原UEFI／根盘／触控／panic／物理写入OFF保持。

100,249,600字节，SHA256 `04c7ccaf80e3076200bd974c4b3e2ff3fe24db98eef7a5fffca966fc3cd9919d`；11对象源码重编译／重链、本地回归及封装／签名／指令审计通过。

目标末行 **`GPUR M=650f b=0 q=N/N`（N>0）**；失败拍完整M/b/op/q。q在测试结束后停止增长正常，交接后保留结果；系统界面仍走原合成路径，不能宣称Hello Metal或60fps。硬件待测，详见[Run199](history/run199-turnip-metal.md)。以下保留历史发布时记录。Run198最新样本已实测n100/ms10/t0/5/4/r1/3/h0。

## Run198当前待测：上游对照／三源驻留缓存

镜像`artifacts/current/run198/UniXNU-fairlady-run198-gpu-scanout-boot.img`，**只换boot**。最新上游组件已固定版本核对：3个源与GOP在64MiB GPU低VA共存，同descriptor或完整pin/PA/属性/bias核实后的别名命中均不改页表；第4源仅在完成后LRU淘汰。保留原审计/双context同步、整帧fence/验收/原swap退休，不套A740 coherent/early-retire。

已构建90,697,728字节，SHA256 `d7512421a966e9e3db94deb3db7626b612360082f86086c06a6602dcf45e8aa3`。10个ARM64对象源码编译/重链、真实VM/Frame API与28类worker ASan/UBSan、Run36独立拆包/原ADT配置/显示成员、冻结/复用输入及47组MMIO屏障审计通过；源缓存大元数据不进入内核栈（显式栈分配最大176字节，另有寄存器保存）。手机缓存命中/性能仍待测。

健康看`n`继续增长、`h0`，`r=命中类型/驻留源数`（0新backing、1同descriptor、2完整PA别名核对；源数≤3），重点看后续`t`第一项和本次`ms`。首次导入和前两帧全像素仍较慢。64MiB是GPU虚拟窗口，不改4GiB系统内存/RAM Data/用户态/分区；不是Metal层合成或60fps证明。详见[Run198](history/run198-surface-cache.md)。

## Run197实测：单次整帧扫描输出23ms，导入仍占13ms

16:25照片`n174 ms23/348 t13/5/4 r0 w0 h0`，copy174/0、retire173。持续整帧路径通过，本次最近源缓存未命中；尚未区分多源轮换和新descriptor包装，也没有实测UI帧率/HFI回绕资格。证据`patches/run197/hardware-20261108-1625.json`追加，原发布物保持。以下为原发布记录。

## Run197当前待测：整帧驻留与单次提交

镜像`artifacts/current/run197/UniXNU-fairlady-run197-gpu-scanout-boot.img`，**只换boot，根盘/用户态/分区不动**。GOP常驻、最近源descriptor只读map/pin/映射缓存；同源帧零图变更，换源仅一撤一映射。11个band主体组成单583词IB，整帧一次ACK/idle/fence；保留RO源、私有guard、图变更完整审计/双context同步和未知DMA保留，不提前退休。

90,697,728字节；SHA256 `0a5b85ca7438becabf6a142a95366692c2d0cfef3f4af13f7bba78dc470fdb32`。10个实际ARM64对象源码重编译/重链、真实Frame API/VM与21类worker ASan/UBSan、Run36独立拆包/原ADT配置/原显示成员、冻结与复用输入及47组MMIO store/barrier审计均通过；手机性能待测。

看`GPUD n`继续增长，`ms=本次/峰值`与`t=导入/GPU/验收`（毫秒），`r`为源缓存命中0/1，`h=0`。前两帧全像素检查和首次导入会抬高峰值，后续帧更有参考价值；r0可能只是系统轮换源，不是错误。补一张完整HUD即可。仍非Metal层合成/异步多帧队列/60fps证明。详见[Run197](history/run197-resident-scanout.md)。

## Run196实测：持续输出通过，性能未达标

15:47照片确认`n127 v127 w0 ms318/641 s9/0 h0`，越过64帧限制且无保留；worker318ms约3.1fps串行上限，不等于纯GPU时间或实际UI帧率，w0尚无硬件回绕资格。证据`patches/run196/hardware-20261108-1547.json`追加，原boot/源码归档保持。以下为原发布记录。

## Run196当前待测：持续GPU扫描输出

镜像`artifacts/current/run196/UniXNU-fairlady-run196-gpu-scanout-boot.img`，**只换boot**。取消64帧限制，同时按原厂/13T合同实现HFI合法12位回绕、单调主机计数、队列排空/精确ACK、独立32位显示fence与有界的提交前Busy等待；不重试未知DMA或重置GPU。原UEFI/ADT/配置/根盘/用户态/触控/原panic/六行HUD/物理写入OFF与UFS期限保持。

90,697,728字节；SHA256 `488f556602ad64e09efdb084c2ae644e17f68d9fabc5182fa124aa6ac58198fb`。实际生产HFI/VM/PM4/fence与17类worker/257连续模拟帧ASan/UBSan、10对象源码重链、Run36封装/ADT/config、原显示成员/冻结复用输入及47组MMIO store/barrier审计通过；硬件待测。

健康看`GPUD n>64 v=n s=9/0 h=0`，w为HFI回绕次数，ms为GPU显示worker本次/峰值毫秒（不是FPS）。一张n>64完整HUD即可；若随后w>0可再补一张，不必密集拍照。静止无新帧时n可不变。故障行继续保留原阶段/错误/d/a/h；仍非Metal层GPU合成，硬件待测。详见[Run196](history/run196-continuous-scanout.md)。

## Run195实测基线：真实系统帧GPU扫描输出通过

14:39照片`n64 v64 q64 b704 c16 s9/0/0 d0/94 a6 h0`，copy80/0、retire79，64帧/704band GPU复制/fence/验收/退休全部通过；达到试跑上限后16次CPU回退符合预期。系统源为WCOMB（a6），不再错误限定WB。证据`patches/run195/hardware-20261108-1439.json`晚于冻结归档，原发布物不改；尚无持续输出、HFI回绕、Metal层合成或长期稳定资格。以下为原发布记录。

镜像`artifacts/current/run195/UniXNU-fairlady-run195-gpu-scanout-boot.img`，**只换boot**。Run194实际接收首个系统帧后在首band完成前返回参数无效，CPU显示回退正常，并非GPU扫描成功。Run195把系统私有descriptor经原CPU方式只读映射后规范化成标准pin，按真实缓存属性区分WB和NC/WCOMB，保留页内bias、允许真正只读的共享源PA。UEFI/ADT/根盘/用户态/触控/原panic/六行HUD/物理写入OFF和UFS期限保持。

90,693,632字节；SHA256 `7386c0d3819447a252831a7a691f1212ebdf83067cce585b7316c117e6d4fd3c`。10对象源码重编译/重链、实际VM/Copy与15类worker ASan/UBSan、Run36封装/ADT/配置逐字核对、原显示归档成员、47组MMIO store/barrier与真实cache指令审计通过；硬件待测。

成功看`GPUD n>0 v=n s=9/0/0 h=0`，64帧后回CPU仍是预期；失败保留完整`s/d/a/h`，s第二项为原始失败阶段，不再只显示泛化s10。尚非Metal层合成，硬件待测。详见[Run195](history/run195-system-surface.md)。

## Run194实测：首帧导入拒绝，CPU回退正常

13:51照片`n0 v0 q1 b0 cpu29 s10/e00002c2 hold0`，原显示copy29/0、retire28且状态栏可见。只证明显示offer/安全回退有效；确切失败阶段被该版覆盖，不能断言唯一根因。证据`patches/run194/hardware-20261108-1351.json`，原发布物与归档保持。以下保留原发布记录。

## Run194当前待测：真实系统帧GPU扫描输出

镜像：`artifacts/current/run194/UniXNU-fairlady-run194-gpu-scanout-boot.img`，**只换boot**。本轮不再扩大图案：实际显示后端交付的系统Surface经GPU直接COPY到GOP，全部band完成后走原swap退休；成功帧CPU只维护cache/验收，不复制像素。原UEFI/ADT/根盘/用户态/触控/RAM Data/六行HUD/物理写入OFF与UFS期限保持。

90,693,632字节；SHA256 `159d35caf15c5362c112ea24fde8ce4ff1a16db88945067e9b272e60a976495a`。10对象源码重编译/重链、原生产路径与异步worker ASan/UBSan、Run36封装/仅两个新增boot参数、原显示其余归档成员、47组MMIO store/barrier及真实scanout链接/缓存/原panic私有fence指令审计通过；手机硬件待测。

先跑原完整GPU自检，随后最末行看`GPUD n=<完整帧> v=<验收帧> q=<接收帧> b=<band> cpu=<回退请求> s=<阶段>/<错误> hold=<保留>`。成功`n>0 v=n s=9/0 hold=0`，正常尺寸每帧11band；拍一张真实系统画面与完整GPUD即可。`n0 q0 s1/0`表示尚未收到合格系统帧。首次最多64帧，之后CPU接管是预期；未知DMA则保留swap/pin而不是冒险CPU覆盖。原panic渲染仅增加有界私有fence等待，不恢复Run179画布。详见[Run194](history/run194-gpu-scanout.md)。这不是Metal/Turnip层合成已接入，硬件待测。

## Run193实测基线：GPU纹理与Alpha场景合成通过

13:07照片alive=0x67（103秒），`C4/4 L7/7 g36/54/36 v24/13 m3 a4 ok1 p0 e0 u57/0`及四幅棋盘/递增橙色叠层，纹理/裁剪/Alpha/fence/资源清理闭环通过。证据`patches/run193/hardware-20261108-1307.json`晚于原归档；原发布物不改。当时copy0/ffffffff、retire0，未捕获系统显示交接，不据此认定回归或长期稳定。以下为原发布记录。

镜像：`artifacts/current/run193/UniXNU-fairlady-run193-gpu-compose-boot.img`。**只换boot**，原Run192实测boot/冻结源码/归档不覆盖，根盘/用户态/分区不动。

90,685,440字节；SHA256 `8cb6b6acfc2b50b49d0678763c3069036b6631d66f022582a88e9cea75c06a89`。实际生产路径ASan/UBSan、纹理/Alpha独立寄存器模型、故障保留、8对象源码重链、Run36封装和47个MMIO store/barrier审计通过；手机硬件待测。

GPU读取两张真实非均匀IOSurface，在512×384输出BO执行完整纹理复制和1–3层裁剪/预乘Alpha叠加；CPU只上传输入、检查实际输出及复制显示缩略图，不绘制合成目标。成功`C=4/4 L=7/7 g=36/54/36 v=24/<正数> m=3 a=4 ok=1 p=0 e=0 u=57/0`，四图块为棋盘底纹上逐渐增加橙色透明层，第一块仅底图。只需完整HUD/图案一张；失败保留e/z/u，u52–57对应分配至关闭。

仍是固定功能GPU合成验证，尚未把backboardd/Hello切到Metal/Turnip路由，扫描输出仍CPU复制。原UEFI/CPU显示/触控/panic/六行HUD/物理写入OFF和UFS期限保持。完整说明[Run193](history/run193-gpu-compose.md)，手机硬件待测。

## Run192实测基线：资源/VM大阶段通过

12:35照片alive72秒：`L4/4 R12/12 g26/44/26 m2 a4 v20/6 ok1 p0 e0 u48/0`与四个左右双色块；资源/映射/交错绘制及释放闭环通过，921页Surface实测，1025页仍仅主机回归。证据`patches/run192/hardware-20261108-1235.json`晚于原归档；原镜像/冻结源码/归档不动。以下为原发布时配置。

镜像：`artifacts/current/run192/UniXNU-fairlady-run192-resource-vm-boot.img`。**只换boot**，原Run191实测基线不覆盖，根盘/用户态/分区不动。

90,677,248字节；SHA256 `264b245098c6fd7775e659a093b623a182cd3683a750b70c0fcbca4fef4749fc`。8个实际ARM64对象重编译/源码重链、ASan/UBSan生产路径及全部原回归、正确Run36头/UEFI/shim/DTB/签名、2143份编译源/1025个复用输入、47个MMIO store/barrier核对通过；硬件待测。

合并四资源稳定独立GPU地址驻留、约1MiB动态BO、512×384与720×1280 Surface、只读NC用户映射、8程序交错12帧以及每次核对全部同伴内存，包含1025页上限与线性读回主机回归。原Run36 UEFI、4GiB/1GiB RAM Data、init208、六行HUD/CPU显示/触控/原panic、物理写入OFF和UFS期限保持。

成功：`L=4/4 R=12/12 g=26/44/26 m=2 a=4 v=20/<正数> ok=1 p=0 e=0 u=48/0`。四图块改为**左右两色**，颜色顺序轮换；m为BO映射累计数，a为同时存活资源峰值。只需一张完整HUD和图案；失败保留e/z/u，49/50/51为映射/全同伴检查/撤映射。尚非Turnip/Metal/3D或Hello GPU合成，呈现仍为CPU复制，硬件待测。详见[Run192](history/run192-resource-vm.md)。

## Run191当前实测基线：可变布局与用户渲染接口通过

23:16照片alive0x3d（61秒）：`L4/4 R12/12 g42/68/42 v20/8 ok1 p0 e0 u48/0`及四块2×2四色格。4布局/8程序/12帧48新IB、实际pitch/XY/offset、全像素/保护区/fence/分段读回/CPU呈现/释放关闭通过；最大实测Surface为256×256、73页，129页仅主机回归。证据`patches/run191/hardware-20261107-2316.json`。
当时系统copy0/ffffffff、retire0，未捕获交接；不据61秒照片认定显示回归或长期稳定。原boot/冻结编译源码/源码归档保持，证据晚于原归档，不要求重跑同一探针。

镜像：`artifacts/current/run191/UniXNU-fairlady-run191-resource-layout-boot.img`，90,669,056字节；SHA256 `31f7b909f089f51af744bc321db72d3acf0312b8da4d977d2bb6404ac8fa6c69`。
**只换boot**，根盘/分区/苹果用户态不动；正确Run36 UEFI、4GiB/1GiB RAM Data、init208、物理写入OFF、CPU显示/触控/六行HUD/原panic及UFS期限保持，原Run190实测镜像/源码/归档不变。
新增布局/能力查询、不同尺寸BO和真实Surface导入、持久矩形程序、二维pitch/XY/offset绘制、显式WAIT、全资源分段读回与实际GPU像素呈现。一次验证4种布局、8个程序、12帧48新IB；原8批20IB保留。BO用户分配≤60KiB含guard，Surface≤512KiB＋4KiBguard，最大129个非连续导入页，仍只支持线性BGRA8888/串行有界2D。
成功`GPUUSR L=4/4 R=12/12 g=42/68/42 v=20/<正数> ok=1 p=0 e=0 u=48/0`，屏幕四块改为**2×2四色格**、颜色顺序轮换。L布局创建/释放，R绘制/WAIT，g全部GPU命令发布/IB/释放。只需一张完整HUD与图案；失败保留e/z/u，u39–48为能力至关闭、e240–248为新渲染/WAIT/读回/快照。
本地真实生产路径ASan/UBSan、73/129页/边界/故障隔离、8对象重链、正确Run36拆包及原全部回归通过，随后上述实机四布局/二维绘制闭环通过。不是NativeAdreno ABI2、Turnip/Metal/3D/Hello GPU加速，呈现仍为CPU复制；长期稳定和UFS故障解决未取得新资格。见[Run191](history/run191-resource-layout.md)。

## Run190当前实测基线：持久GPU命令直接取指通过

镜像：`artifacts/current/run190/UniXNU-fairlady-run190-command-bo-boot.img`，90,656,768字节；SHA256 `989314fcc011a097c4c3f3b94629bc219923d119d9a8e21049c412ddf2d7b561`。
21:06照片alive0x41（65秒）：`n16/16 i2/8 b8/8 g10/20/10 v8/1 ok1 p0 e0 u21/0`及4/3/2/1色带，10份持久GPU命令发布/复用、8批20个IB直接取指、显式fence、共享面像素/保护区和CPU呈现/释放/关闭通过。g为实际GPU发布/完整验收IB/释放数；批次不再复制或清空GPU命令主体。证据`patches/run190/hardware-20261107-2106.json`。
**只换boot**，根盘/分区不动，正确Run36 UEFI、4GiB/1GiB RAM Data、init208、物理写入OFF、CPU显示/触控/六行HUD及原panic保持；不新增SMMU映射、权限、电源或安全改动。
实测boot/native原字节已恢复并独立验证，归档脚本路径修正和重复重链不替换实测基线；重复native仅N_OSO调试时间戳不同，保留对照。原Run189发布物不动，不要求重跑同一色带探针。后续转通用资源布局和匹配A840v2的真实用户态合同。
当时copy0/ffffffff、retire0，未捕获CPU交接，不能据65秒照片认定交接回归；交接后补绘/长期稳定/UFS故障解决未验收。仍是固定大小持久命令子分配/同步受限2D和CPU复制显示，不是通用BO/异步队列、Turnip/Metal/3D或Hello GPU加速。见[Run190](history/run190-command-bo.md)。

## Run189当前实测基线：命令资源与多IB分区批次通过

20:43照片alive0x3b（59秒）：`n16/16 i2/8 b8/8 q20/10/10 v8/1 ok1 p0 e0 u21/0`，4/3/2/1条色带实际可见。8批20个IB、10份命令资源创建/源区覆盖后复用/释放、显式fence、共享面分区像素/保护区/回读、CPU呈现及释放/关闭通过。证据`patches/run189/hardware-20261107-2043.json`。
当时系统copy0/ffffffff、retire0，未捕获CPU显示交接，不据此认定显示回归；交接后补绘、系统GPU合成/3D、长期稳定与UFS问题未验收。原boot/冻结源码/归档SHA256 `48b745a9c72a7aca1ec86ed723e80e0fe139c757bbb7db4b4e587c307dfc33a1`保持，实测记录晚于原归档。

镜像：`artifacts/current/run189/UniXNU-fairlady-run189-multi-ib-boot.img`。
90,656,768字节；SHA256 `a05e2bbb96237ca13f042996e68334cafa25da0cc45964aace671030e7fe1c34`。
**只换boot**，根盘/分区不动，正确Run36 UEFI、4GiB/1GiB、init208、物理写入OFF、CPU显示/触控、六行HUD和原panic渲染保持。
本轮命令资源创建/复用/释放与1–4个IB的批次一并推进，共8批/20个IB；每份写独立像素分区并完整核对，不以最后一次整面覆盖误判全部通过。
成功`n16/16 i2/8 b8/8 q20/10/10 v8/<正数> ok1 p0 e0 u21/0`；q是完整验收IB数/资源创建/释放。屏幕四图块从左到右改为4色带、3色带、2色带、纯蓝。只需一张完整HUD和图案照片；失败保留e/z/u，u36创建、37批次、35fence、38释放。
本地实际生产路径回归、8对象重链、正确Run36拆包及主机图案预览通过，随后上述实机多IB/资源/可见测试通过。仍为CPU端规范命令资源/同步受限2D与CPU复制显示，非持久GPU命令BO/通用异步队列或Hello/Turnip/Metal加速；原Run188实测基线保持。见[Run189](history/run189-multi-ib.md)。

## Run188当前实测基线：IB/设备fence/可见测试通过

19:16照片alive0x3c（60秒）：`GPUUSR s=5/0 c=1 n=16/16 i=2/8 b=8/8 v=8/1 ok=1 p=0 e=0 u=21/0 r=0 x=4/0`，四块实际可见。8轮IB提交/准确设备fence、两个surface的共享页/保护区/回读、完成快照/CPU呈现及释放/关闭通过，Run187首IB空闲检查失败已越过。
当时系统copy0/ffffffff、retire0，未交接；交接后补绘、系统GPU合成、长期稳定及UFS故障解决未验收。分层修改为联合通过，不能单独断定哪项是唯一根因，不要求重复同一IB/色块探针。
证据`patches/run188/hardware-20261107-1916.json`。原boot/冻结源码及原归档SHA256 `1b75c82904cbb762b05cc05c9cd9338ab4d3e0036732e22a745ff7025152eff4`保留；归档早于本次实测记录，不覆盖字节。

镜像：`artifacts/current/run188/UniXNU-fairlady-run188-ib-framing-boot.img`。
90,648,576字节；SHA256 `ecf100da6c724dc09a16aeda02549a6a18e93a66f33acdb8b643303c7ad7aed1`。
**只换boot**，根盘/分区不动。将线程同步与最终设备fence移到IB外层，36词主体经15词RAW父流执行；不改SMMU/电源/安全或放宽等待，原CPU显示/触控/六行HUD/panic/物理写入OFF保持。
成功仍看四块实际可见及`n16/16 i2/8 b8/8 v8/<正数> ok1 u21/0`；若失败，只拍完整GPUUSR，新增`z=分支/AO/实际设备fence`，失败行已压到80列内。z4空闲条件超时、z5后置健康失败、z6空闲已过但后续验收失败；不加滚屏。
本地层级/失败隔离/实际格式化/原GPU与UFS/panic回归、8对象重链/正确Run36拆包通过；随后上述实机IB可见闭环通过。不是Hello GPU加速，Run186实测可见基线保留。见[Run188](history/run188-ib-framing.md)。

## Run187实测失败：首IB的gpuIdle检查

18:55照片alive48秒：`n8/8 i2/0 b0/0 v0/0 p1 e212 u34/0`。BO与导入通过，首IB请求RAW返回成功后空闲检查失败，212未区分busy/故障/健康；没有IB完成或可见呈现通过证明，也未据此认定panic/900e。证据`patches/run187/hardware-20261107-1855.json`，原发布物保持。以下保留发布时配置。

镜像：`artifacts/current/run187/UniXNU-fairlady-run187-ib-submit-boot.img`。
90,644,480字节；SHA256 `c13cb8c4c8cfc4da7880d58eea948b2f9cd90fa3b5d711f4b13478428773416c`。
**只换boot**，根盘/分区不动；正确Run36 UEFI、4GiB/1GiB、init208、物理写入OFF、CPU显示/触控/六行HUD与原panic渲染保持。
一次接入用户规范PM4验证/重定位、5词RAW信封执行45词内存IB、显式当前对象设备fence验收。原BO8轮保留，surface8轮改走IB，随后共享页/保护区/回读、四块可见呈现和释放一并验收。
成功看`n=16/16 i=2/8 b=8/8 v=8/<正数> ok=1 u=21/0`及实际蓝/浅蓝/棕/深蓝四块；只需一张完整HUD和四块的照片。画面相同但提交路径不同；失败看u34提交/u35栅栏和e210–215，保留完整HUD。
本地模型回归、真实8对象重链、正确Run36拆包曾通过，后续实机首IB失败如上；不能把本地测试说成硬件通过。同步受限2D，不是NativeAdreno ABI2/通用异步队列或Hello/Metal/3D加速。原Run186实测基线保留，UFS30秒期限/失败隔离不动。见[Run187](history/run187-ib-submit.md)。

## Run186当前实测基线：GPU产物可见测试带通过

18:03照片alive0x47（71秒）：`GPUUSR s=5/0 c=1 n=16/16 i=2/8 v=8/1 ok=1 p=0 e=0 u=21/0 r=0 x=4/0`。四块蓝/浅蓝/棕/深蓝实际可见，GPU→真实IOSurface→内核完成快照→CPU复制显示的测试闭环通过。
当时原系统`copy=0/ffffffff retire=0`，尚未显示交接；ffffffff是未记录结果的初值，不是已确认错误。交接后补绘/系统GPU合成/长期稳定/UFS故障解决未验收，不要求重测同一色块探针。
证据`patches/run186/hardware-20261107-1803.json`。原发布boot/冻结源码保留；源码归档SHA256 `149c677024f4a5ed9b4d1d93e28e5a7cb108c830bab4d269c257ac06be7b2026`早于本次观察，不覆盖原字节。

镜像：`artifacts/current/run186/UniXNU-fairlady-run186-gpu-visible-boot.img`。
90,644,480字节；SHA256 `ae29034364c9c64b52cbd208ea90d6c83984f71a8f0261579e738f3239b10500`。
**只换boot**，根盘/unixnu分区不动。保留Run185实测导入基线、正确Run36 UEFI、4GiB/1GiB、init208、物理写入OFF、CPU显示/触控、六行HUD与原panic渲染；UFS仍为30秒只读期限及原失败隔离，不宣称根因已解决。

本次接通GPU写真实IOSurface、内核保留完成像素、原CPU显示链复制到屏幕的可见闭环；不是零拷贝、Metal/3D或Hello GPU合成。
看屏幕约六成高度的四块蓝/浅蓝/棕/深蓝，以及GPUUSR的`n=16/16 i=2/8 v=8/<正数> ok=1 u=21/0`。v是接收快照/CPU呈现次数，空闲时不要求后项每秒增长，交接后会补绘。
只需一张带完整HUD和色块的全屏照片；失败保留完整GPUUSR，u30为呈现提交阶段。无需等Hello或密集拍摄。
本地实际core/控制台/后端ASan/UBSan、原GPU/UFS回归、8对象ARM64重链与独立Run36拆包通过；随后上述实机可见测试通过，交接后补绘尚未验收。实现和边界见[Run186](history/run186-gpu-visible.md)。

## Run185当前实测基线：IOSurface导入与直接GPU写入通过

14:27照片alive0x2b（43秒）：`GPUUSR s=5/0 c=1 n=16/16 i=2/8 ok=1 p=0 e=0 u=21/0 r=0 x=4/0`。
两张真实IOSurface创建/锁/导入、八轮GPU写入、用户直接共享页及保护区检查、内核交叉回读、撤映射/解除固定/释放、Finish和关闭全部通过；另保留原八轮BO自检。
证据 `patches/run185/hardware-20261107-1427.json`。这不是Metal/3D或Hello GPU合成，也不据43秒照片认定长期稳定、UFS超时已解决或显示交接回归。
原源码快照SHA256 `3dbc490e8cf741b28606cad6d189967746e7f0d5b98cd6405273f9062babff3e`，生成于本次实测前，不覆盖原字节。

镜像：`artifacts/current/run185/UniXNU-fairlady-run185-iosurface-lock-boot.img`。
90,644,480字节；SHA256 `1b5362944be74754208fde1195518893da7d4e1807352bb1f231e34613dc0a6c`。
Run184已创建surface并通过布局，u13/35为初始lock/unlock的KERN_DENIED，尚未导入。本版补独立Mach100策略门，但仅限固定签名探针、当前task准确IOSurface客户端/provider和lock2/unlock3参数；其他调用/客户端保持原策略。
支线将原UFS只读1秒期限修正为30秒，保留完整性/失败隔离，不重试/复位；并非已确认硬件挂起根因消失。panic渲染不动。
只换boot，原根盘/分区、正确Run36 UEFI、4GiB/1GiB、init208、物理写入OFF、CPU显示/触控和六行HUD保持。
成功 `n=16/16 i=2/8 ok=1 u=21/0`；失败只要完整GPUUSR。u26/27初始锁/解锁、28/29读锁/解锁、62/63表示已进入客户端trap再失败。
本地ASan/UBSan、11类创建/锁失败、原GPU和延迟UFS回归、10对象ARM64编译/重链与独立拆包通过；随后实机导入闭环通过如上。下一步为GPU产物呈现链，不再重复导入探针。见[Run185](history/run185-iosurface-lock.md)。

## Run184实测：创建通过，初始锁/解锁被拒

13:12照片 `GPUUSR s=4/0 c=1 n=8/8 i=0/0 ok=0 p=0 e=0 u=13/35 r=0 x=4/0`。旧u13不能区分lock和unlock；布局已过、未进入导入。
13:14 panic为UFS ROOT FAILURE、READ超时（e00002d6/0f）；CPU显示copy147/0。原panic正文正常显示，不能归作GPU导入崩溃或显示未交接。
证据 `patches/run185/hardware-run184.json`；原发布物保持。

镜像：`artifacts/current/run184/UniXNU-fairlady-run184-iosurface-access-boot.img`。
90,644,480字节；SHA256 `07b2bf4127be7e279c1560923aa2f19dc0e4dcef7aca0b5b7b819ced8fdd7797`。
只换boot，不动根盘或分区。正确Run36 UEFI、4GiB/1GiB RAM Data、init208、物理写入OFF、CPU显示/触控、六行HUD及panic回退保持。
补原固定签名探针的IOSurfaceRoot/type0权限，并验证实际provider/client配对；其他进程和服务保持原策略。创建前真实打开IOSurface服务，区分CF/框架失败并保留真实内核IOReturn。
成功仍看 `n=16/16 i=2/8 ok=1 u=21/0`；失败只需完整GPUUSR末行。u22服务打开，u23/24 CF，u25框架空值，u32原selector0创建错误，u45原selector13能力错误。
以上为Run184发布时实现；随后实测创建/布局通过，初始锁或解锁被拒，导入未过。见[Run184](history/run184-iosurface-access.md)及本节实测记录。

## Run183实测：原BO通过，创建surface前失败

12:31照片alive0x51：`GPUUSR s=4/0 c=1 n=8/8 i=0/0 ok=0 p=0 e=0 u=12/1 r=0 x=4/0`。
第一张makeSurface返回空，尚未进入导入；12/1只是自定义序号，不是IOReturn，无法区分CF字典/数值/框架失败，也不直接证明Sandbox拒绝。
证据 `patches/run184/hardware-run183.json`。原发布镜像/源码快照保持；该图copy0仅在81秒，不能单独认定显示交接回归。

镜像：`artifacts/current/run183/UniXNU-fairlady-run183-iosurface-import-boot.img`。
90,644,480字节；SHA256 `65910f3cf3b9ac0044e877d4bc7a7cd86d2b76f69bd4db738fa7f9627c65182c`。
只换boot，保留原21H461根盘/unixnu分区、正确Run36 UEFI、4GiB/1GiB、init208、物理写入OFF、CPU显示/触控和六行HUD；panic仍为已回退的原实现。
此次把持久pin、真实非连续页映射、双context TLB同步、独立内核fence、物理cache维护和真实用户IOSurfaceCreate/直接共享页检查一起接入；原8轮私有BO测试保留。
成功看 `GPUUSR s=5/0 c=1 n=16/16 i=2/8 ok=1 p=0 e=0 u=21/0 r=0 x=4/0`。n含原8轮及surface8轮，i是两个导入/八轮surface填充；u21/0表示直接检查、释放及关闭完成。
u12创建、13布局/初始锁、14导入、15GPU填充、16CPU锁、17直接像素/保护区、18回读、19释放、20Finish、21关闭；若失败只要完整末行，不必密集拍照。
本地验证曾通过，但实机创建未通过；不是Metal/3D/Hello GPU合成。发布时实现详见[Run183](history/run183-iosurface-import.md)。

## Run181前驱实测基线：用户态有界GPU 2D通过

23:27照片alive0x25（37秒）：`GPUUSR s=5/0 c=1 n=8/8 ok=1 p=0 e=0 u=11/0 r=0 x=4/0 g=7/0`。
真实用户进程已完成IOKit连接、八轮GPU填充/回读、8192像素验收、BO释放、Finish与关闭；尚不是Metal/3D/Hello GPU呈现，不据短时照片认定长期稳定。
拍照时HUD copy0；用户后续确认在1xxs后发生交接，本次较慢，未捕获后续copy计数。不据此继续制作显示诊断镜像。panic回退后的实机重绘尚未复测。
证据：`patches/run181/hardware-20261106-2327.json`。发布时源码快照已完整回读验收，SHA256 `9fc966e2273b505ea15e07ef576fc0a1df319b3ef14fdb2a63681df001c1cb12`；该归档生成于本张实测入库前，保留原字节。

镜像：`artifacts/current/run181/UniXNU-fairlady-run181-gpu-open-boot.img`。
90,640,384字节；SHA256：`43dee5dc2edbe1a202a0ff4594640b5344a5f3080a57ea46424b8a8641d70a1e`。
只换boot，原根盘/unixnu分区不动；正确Run36固件链、ADT/Data seed/trust/config逐字节保持Run180，4GiB/1GiB、init208、物理写入OFF、CPU显示/触控和六行HUD不变。
GPU主线按13T参考解决自定义端口策略兼容，仅对root/原PID/uniqueid/当前task/确切签名/只读执行vnode匹配的探针开放FairladyGpu2D/type0，不放开其他服务或set-properties。
顺带按用户反馈撤回Run179的panic画布、清行/footer和提前寄存器输出；最终控制台与Run178仅版本文字不同。原崩溃原因尚未知，不宣称已经修复。
末行g替换已验收的m/a；成功看 `c=1 n=8/8 ok=1 p=0 e=0 u=11/0 r=0 x=4/0 g=7/0`。g仅代表身份授权，不单独证明绘制。
定向ASan/UBSan、真实源码编译/重链和独立Run36拆包通过，后续实机结果如上。详见[Run181](history/run181-gpu-open.md)。

## Run180实测：用户程序已执行，IOServiceOpen被拒

23:05/23:06照片：`x=4/0 u=3/e00002e2 r=0 m=5/0 a=4/0 c=0 n=0/0`，已越过exec，进入真实用户程序；不是此前MAC exec EPERM。第二张原CPU状态栏已显示，`HUD copy=6/0 retire=5`，交接恢复。
用户报告前一panic画布补丁使正文不可见，Run181回退；本组照片本身未显示panic，不推断原崩溃原因。证据：`patches/run181/hardware-run180-20261106-2306.json`。

### Run180发布时：原任务路径与静态信任槽位

镜像：`artifacts/current/run180/UniXNU-fairlady-run180-user-2d-boot.img`。
90,640,384字节；SHA256：`bb7ee3ecdc40aafd5a093b6d23767139b45870d2ecffa12ba9c19fe55bf98fee`。
只换boot，原根盘/unixnu分区不动；正确Run36 UEFI、4GiB/1GiB RAM Data、init208、CPU显示/触控、六行HUD和物理写入OFF保持，继承panic画布修复。

Run179实测x12/1已定位MAC exec EPERM，alive206秒无用户连接且HUD copy0。原版AMFI同钩子真实ARM64执行返回0，当前组合指向Sandbox。
本版用只读RAM bindfs视图保留原 `/usr/libexec/DumpPanic` 路径，不再改到Data路径；只接管这一诊断程序，原文件字节不改，重启消失，其他目录原文件仍可见。
同时修复owner前插改变静态槽语义：slot0原2478条+确切探针1条，slot1原System完整76条；所有Apple原记录不变，原Static完整模块另存slot2。不做全局MAC/签名/启动约束豁免。
先看 `m=5/0 a=4/0`（执行视图与RAM文件）；成功重点 `x=4/0 u=11/0 c=1 n=8/8 ok=1`，同时观察HUD copy是否开始增长与原CPU画面是否交接。
若仍x12/1或m非5/0，保留完整GPUUSR行即可；不要求密集拍照或重测旧版。静态槽修正是否解释无显示尚待实机，不保证此版已恢复。
原指令、签名/信任条目、alias/损坏拒绝、GPU/VM/用户程序及panic定向测试、真实重链/独立拆包通过。详见[Run180](history/run180-user-2d.md)。

## Run179实测：MAC exec拒绝且无显示交接

22:24照片alive0xce（206秒）：`x=12/1 u=0/0 r=2 c=0 n=0/0`，HUD copy0，触控832次，Data4/0；用户报告始终没有显示交接。
补CS_ADHOC未解决这次拒绝，尚无用户GPU调用。证据：`patches/run180/hardware-run179-20261106-2224.json`；以下保留Run179发布时配置。

### Run179发布时：ad-hoc签名与panic输出修正

镜像：`artifacts/current/run179/UniXNU-fairlady-run179-user-2d-boot.img`。
90,583,040字节；SHA256：`f0f8d87266fbf963096dec9c9247555e017cf7937745341c49d191d41f809ee6`。
只换boot，根盘/unixnu分区不动；Run36 UEFI、CPU显示/触控、4GiB/1GiB RAM Data、init208、六行HUD及物理写入OFF保持。

Run178实际定向已触发，但x1/1是exec返回EPERM，仍未进入用户GPU调用；本版补无CMS签名遗漏的CS_ADHOC，并保留首个具体exec错误，而不是被通用x1覆盖。
成功关注 `c=1 n=8/8 ok=1 p=0 e=0 u=11/0 r=0 x=4/0`；若仍失败，保留完整GPUUSR行。
x10=路径、11=属性、12=MAC exec、13=执行权限、15=激活器、16=权限汇总、17=Mach-O装载；非零错误首次出现后锁存。

Panic捕获改为按屏幕单元覆盖、支持清行/光标回退，footer固定在底部，保留原format和寄存器优先。此次原panic原因仍未知，下次再遇到拍清晰完整画面即可，不需要复现旧版。
本地定向ASan/UBSan、实际签名检查、完整源码重链与独立Run36拆包通过；尚待实机，不是系统GPU加速。详见[Run179](history/run179-user-2d.md)。

## Run178实测：exec入口触发但EPERM，随后一次panic

alive0x2e（46秒）以及后续CPU copy7/0：`x=1/1 u=0/0 r=2 c=0 n=0/0`。入口已触发，但具体拒绝阶段未区分。
最后一张panic运动模糊，caller与原因无法可靠解码；用户决定下次再采集。证据：`patches/run178/hardware-20261106-2145.json`。
以下保留Run178发布时配置，原boot/源码/归档不改。

### Run178发布时：修正用户程序实际启动

镜像：`artifacts/current/run178/UniXNU-fairlady-run178-user-2d-boot.img`。
90,583,040 字节；SHA256：`3a30a33725ae387af753c9f7ddba379eebd495b1a57168b2e035b959ece4b0c6`。

只换 boot，原21H461根盘/unixnu分区不动；Run36 UEFI、4GiB/1GiB RAM Data、CPU显示/触控/panic、六行HUD与物理写入OFF保持。
纠正Run177的两项具体遗漏：IOKit引用使用目标缓存的 `Versions/A/IOKit`；不再依靠21H461 launchd不扫描的系统LaunchDaemons叠加目录启动。
按13T同版记录将首次root launchd/xpcproxy执行DumpPanic定向到RAM探针；仅对签名有效且CDHash/路径/模式/挂载匹配的该程序设非系统启动类别，仍正常执行MAC启动约束，不使用全局 `sheng-no-lc`。

成功末行重点：`GPUUSR s=5/0 c=1 n=8/8 ok=1 p=0 e=0 u=11/0 r=0 x=4/0`。
`u`是读回的用户程序阶段/错误（3打开服务、4查询、5分配、6填充、7回读、8像素、9释放、10Finish、11关闭完成）；`r`是RAM报告读取errno；`x`是实际exec/签名阶段/errno。
`x=0/0`说明未触发本版定向入口；`x=1/错误`是激活失败；`x=4/0`是内核签名路径完成，不单独证明已进main；`u=0 r=2`仅表示报告不存在。
`j/a`保留原任务目录可见/文件安装状态，不是启动成功判据。没有必要继续等Run177，也不用重测旧GPU基线。
本地定向模拟、真实源码重链及独立Run36拆包验收；实机尚待确认。不是Turnip/Metal/3D/Hello GPU加速。详见[Run178](history/run178-user-2d.md)。

## Run177实测：服务就绪，但无用户连接进展

21:15照片：`GPUUSR s=1/0 c=0 n=0/0 ok=0 p=0 e=0 job=5/0 add=3/0`，alive9秒。
用户随后确认这些计数不会变化，具体观察时长未提供。不能再把union验证当作启动闭环；原镜像/源码/归档保留，下一版处理实际入口。
证据：`patches/run177/hardware-20261106-2115.json`；实现与修正说明见[Run177](history/run177-user-2d.md)。

## Run176当前实测基线：动态 BO / 双 context 换页绘制通过

20:32照片已确认 `GPUVM s=10/0 n=8/8 A=8da0f6000 B=8da0fa000 ok=1 p=0`，alive=7秒。
受控内核动态 BO 换页、八轮绘制、双 context 同步与最终回收通过；没有后续 alive 观测，不认定长期稳定。

镜像：`artifacts/current/run176/UniXNU-fairlady-run176-live-vm-boot.img`。
90,570,752 字节；SHA256：`0fbde1c8c26d518b77c1143ab9b08cc24134445664d49d5a179d487a83ab8d09`。

继承 Run175 已通过的像素引擎，新增真实 BO 池、下半区活页表、双 context TLBI/TLBSYNC、在途引用和安全回收。
两个不同物理 BO 先后映射同一 IOVA 并各绘制四轮，验证换页后 B 获得新结果且 A 保持；末行改为 GPUVM，不增加 HUD 行。
关注 `GPUVM s=10/0 n=8/8 A=... B=... ok=1 p=0`，A/B 必须不同、随后 alive 继续增长。
只换 boot，根盘/unixnu 分区不动，保留正确 Run36 UEFI、4GiB/1GiB RAM Data、CPU 显示/触控和物理写入 OFF。
本地实际板端/PM4 包装器与 ASan/UBSan 故障回归、真实重链及正确 Run36 拆包通过；后续实机已验收受控换页绘制，仍不是用户态 3D 或 Hello GPU 加速已完成。
实现、阶段与错误码见 [Run176](history/run176-live-vm.md)。Run175 原实测基线与归档不覆盖。

## Run175当前实测基线：真实A2D离屏填充通过

19:46照片alive8秒，`GPU2D s=36/0 n=4/4 t=2 h=0/0 f=47320004 px=ff20c0e0 ok=1 p=0`。
四轮真实A2D填充、4096像素结果、CACHE_CLEAN设备完成戳及保护区验收通过；尚无后续精确alive观测，不认定长期稳定。
并非系统用户态加速或扫描输出呈现通过；下一步转向资源/VM与用户态/呈现接入，不重复旧自检。以下保留发布时配置。

镜像：`artifacts/current/run175/UniXNU-fairlady-run175-2d-chunks-boot.img`

90,546,176字节；SHA256：
`1f777d7d07bde2b7d5e38d1cd95259569bc6e3da2a743b1ecee7d468f579d625`。

固定固件RAW入口拒绝超过32词，Run174的46词包违反协议。本版在完整PM4包边界拆为30/17词，各自ACK/idle后再继续。
原固件Thumb入口实际执行3/5/17/30/31/32/33/46/255词边界测试，确认46词返回3且不复制；统一host入口也拒绝超长RAW。

只换boot，21H461根盘/unixnu分区不动；正确Run36 UEFI、内存、安全状态、物理写入OFF与六行HUD保持。
Run173的256次自检已通过，本版缩为8次，随后直接做四轮A2D离屏填充，不再等约26秒重复验证。
关注`GPU2D s=36/0 n=4/4 t=2 h=0/0 f=47320004 px=ff20c0e0 ok=1 p=0`和后续alive增长。
`t`为当前片号，`h`为GMU结果/返回数据，保留在原末行；h的数据可能随服务消息变化，不单独作为成功判据。
中途s34/35、n0至3正常；错误150至156分别为准入、RAW/ACK、idle、像素/戳超时、记录损坏、健康、初始页非零。
GMUC/GPUF首错优先。该版本不在屏幕画色块，也未接用户态GPU，不能根据仍无Hello加速认定离屏测试失败。
本地定向异常/PM4/CCU参考验证、真实重链和正确UEFI拆包通过；细节见[Run175](history/run175-2d-chunks.md)。

## Run174实测失败：首条2D RAW拒绝

19:35照片alive45秒，`GPU2D s=34/151 n=0/4 f=0 px=0 ok=0 p=1`；未显示细分HFI结果，不把151直接当像素引擎故障。
复查确认本版46词包超过固定固件32词上限；证据见`patches/run174/hardware-20261106-1935.json`。
原boot/源码/归档保持：`artifacts/current/run174/UniXNU-fairlady-run174-2d-fill-boot.img`，
SHA256 `08e8fa639d025a939de7185a05dd77fdf73e837dfee6ac1558aaa1b011e78395`。无需重测。

## Run173最新实测：256次串行提交与独立写回通过

19:11照片alive=0x1f（31秒），`GPUQ s=32/0 n=256/256 f=47510100 want=47510100 ok=1 p=0`。
真实256次设备写回和全页记录/保护区通过；没有更晚alive观测，不认定长期稳定或GPU绘制。以下保留发布时配置。

镜像：`artifacts/current/run173/UniXNU-fairlady-run173-serial-submit-boot.img`

90,546,176字节；SHA256：
`b623cfeb0e074a3ddfa7e81a321eb405d3a713223504a6b17944bf82b1ec3680`。

只换boot，21H461根盘/unixnu分区不动。正确Run36 UEFI与4GiB/1GiB RAM Data、cpus1/init208、六行HUD及物理写入OFF保持。
CP/ZAP/启动哨兵通过后每100ms做一次受控提交，最多256次；之后停止发送，继续健康和完整性检查。
不改电源、SMMU、微码、安全归属或频点，不新增BO/映射/用户态GPU接口。

末行关注`GPUQ s=32/0 n=256/256 f=47510100 want=47510100 ok=1 p=0`及后续alive继续增长。
`n`为十进制完成/已ACK提交；中途`s=31/0`和递增的计数正常。`f/want`为实际/期望写回值；`ok=1`只在256项与全页保护区验收后设置。
正常路径也至少需要约26秒完成计数，不要求密集拍照；若停在错误、出现GMUC/GPUF或900e，保留最后完整HUD与后续现象即可。
源码/模拟固件异常测试、33种安全后端回归、真实重链和独立拆包验证通过；后续实机连续写回验收通过，仍不是GPU绘制。
细节见[Run173实现与验收](history/run173-serial-submit.md)。Run172保留为实测基线，不覆盖旧源码/镜像/归档。

## Run172当前实测基线：真实CP执行与写回通过

18:43照片alive=`0x13`（19秒），`GPUX s=30/0 cb=0 hw=378/378 cp=1 zap=1 fence=47505538`。
用户随后确认再观察约20秒，alive继续增长、未进入900e；后续精确alive和长期稳定性尚未记录。
已越过首CP、签名ZAP、安全退出/GMEM保护和真实CP_MEM_WRITE，不再只是转换或START通过。
SID1与NSH同版联合修改有效，但不能独立归因；尚未完成2D/3D、Turnip/Metal或系统GPU呈现。
证据见`patches/run172/hardware-20261106-1843.json`；下一步见[渲染接入门槛](gpu-render-next.md)。
保留本版boot/源码/原归档作为新基线，不要求重测旧900e版本。以下保留镜像与配置。

镜像：`artifacts/current/run172/UniXNU-fairlady-run172-lpac-nsh-boot.img`

90,546,176字节；SHA256：
`0df8936df0a992ce17e582004f78b4ecf058e684ac8669a987f548288fe2d6c6`。

新增Shad0w23333的13T参考明确记录“不开LPAC队列也可能需要SID1启动取指”；
本版按SM8850原厂分配补独立SID1/CB1，不照搬13T共用CB0，全部数据/微码指令转换通过才允许RAW。
另修正本地S2CR漏写原厂SHCFG_NSH=3，所有自有路由与读回门槛统一；不改PTE/owner/签名/频点。
新内存、四stream watch、真实RAW入口、33种安全后端、102组指令及原回归/重链/正确Run36拆包通过；后续实测CP执行与短时存活通过。
只换boot，21H461根盘/unixnu分区不动；原RAM/cpus1/init208/物理写入OFF与六行HUD保持。
确认RUN172，末行`L=1`为SID1验收通过；`GPUL`为前置失败。关注是否越过s26或出现GMUC/GPUF。
cp1/zap1/fence47505538及alive增长现已实测到达；L/C/S本身仍不是CP执行或渲染证明。
[新参考、源码修正与边界](history/run172-lpac-nsh.md)。

## Run171最新实测：仍900e

18:18照片alive4、s26/TX、B2/C4328/S319，用户明确确认随后900e。
修正r31编译隐患未消除失败，没有RAW ACK/CP执行证明；证据见`patches/run171/hardware-20261106-1818.json`。
旧boot/源码归档保持，以下为发布时说明，不建议重测。

### Run171发布时的配置

镜像：`artifacts/current/run171/UniXNU-fairlady-run171-smmu-store-boot.img`

90,546,176字节；SHA256：
`c000317bcde21015c75aba9540e2fc2addddbd7f4986e68fccfecc9833c66041`。

对照高通hypervisor的r31 store勘误，已在旧生产对象复现WZR/XZR写SMMU/TBU。
本版以通用寄存器执行原值/原宽度STR及原DSB，不改SID/权限/布局/频点/固件或签名；不是已证实的900e根因。
102组真实指令模拟、64次冻结回归、实际重链及独立Run36拆包通过；后续实测仍900e。
只换boot，21H461根盘/unixnu分区不动；4GiB/1GiB RAM Data、cpus1/init208和六行HUD保持。
确认RUN171，关注原末行是否越过s26或出现GMUC/GPUF；完整执行目标仍为cp1/zap1/fence47505538及alive增长。
不需要重测旧版或密文dump。[改动与证据边界](history/run171-smmu-store.md)。

## Run170最新实测：C4328/S319通过后仍900e

17:52照片alive4、`GPUX live s=26 TX=83 v=1300b83 B=2 C=4328 S=319`；用户明确确认随后900e。
CPU最终4328页和SID2全部319页转换门控已通过，仍没有RAW ACK或CP执行证明；TX不是故障PC。
证据见`patches/run170/hardware-20261106-1752.json`。旧boot和源码归档保持，以下保留发布时说明。

### Run170发布时的配置

镜像：`artifacts/current/run170/UniXNU-fairlady-run170-memory-preflight-boot.img`

90,546,176字节；SHA256：
`b2d1a05d5fc0a17f76eacff22cbf16da3ad724e4143fdaeffc517b0562fb0864`。

新增真实CPU AT/PAR的逐页属性/物理同一性门控，以及已有SID2的319页转换/原TBU恢复验收。
不改缓存策略、SID/权限/布局/fault策略/频点/签名；失败在CP前停止，通过才继续原RAW/CP/ZAP路径。
新内存/PAR/33种安全后端及原回归、真实重链、独立Run36拆包通过；后续实测仍900e，不是GPU渲染版。

只换boot，21H461根盘/unixnu分区不动。原4GiB/1GiB RAM Data、init208/cpus1、六行HUD、物理写入OFF保持。
关注末行`C`非零、`S=319`，或`GPUC HOST`/`GPUS AT`完整行；早期C/S为0可能只是尚未完成。
若仍900e，只需最后完整末行及C/S，无需重测旧版或密文dump。
完整执行目标仍为`s=30/0 cp=1 zap=1 fence=47505538`及alive增长，C/S通过不等于secure DMA/CP成功。
[字段、源码与验证边界](history/run170-memory-preflight.md)。

## Run169最新实测：仍进入900e

16:40照片alive4、`GPUX live s=26 TX=83 v=1300b83 B=2`；用户明确确认随后900e。
未见GMUC/GPUF、RAW ACK、CP idle、ZAP/PAS或fence，最后TX不是故障PC。
实测证据见`patches/run169/hardware-20261106-1640.json`。
[全链路复盘](history/run169-full-chain-review.md)已核对原厂、myron和13T；新原固件指令实验、53次冻结回归通过，
仍未定位900e根因；不建议重复启动Run169，旧boot/源码归档保持。
Run170据此补现场CPU缓存/物理同一性及SID2转换门控，不改频点、权限或签名试错。

### Run169发布时的配置（实测失败，不是新测试推荐）

镜像：`artifacts/current/run169/UniXNU-fairlady-run169-async-fault-boot.img`

90,546,176字节；SHA256：
`79e3334976b057d1d54fa2170555be2c4dac360f46a1f5d6afba1b5378758b64`。

补齐原厂GMU2HOST bit15独立CM3故障检查；修复持续服务消息绕过期限/observer并饿死debug队列的问题。
首错立即在原末行显示并锁存，不等worker完成，也不让后续TX覆盖；不改SID/权限/布局/fault策略/固件/签名。
旧代码反例、新路径ASan/UBSan及原回归、真实重链/正确Run36拆包通过；后续实测仍900e，不宣称根因已修复。

只换boot，根盘/unixnu分区不动。正确Run36、21H461、4GiB/1GiB RAM Data、init208/cpus1、六行HUD及物理写入OFF保持。
关注`GMUC CM3/AO/FW/READ ... hi=... ao=... fw=... rd=...`或`GPUF`完整末行；READ不是已证明硬件页表fault。
若只有TX仍900e，说明未捕获到可见首错，不等于SMMU正常或故障就在doorbell。
成功目标仍为`s=30/0 cp=1 zap=1 fence=47505538`及alive增长，不需要重测旧版或密文dump。
完整依据与边界见[Run169](history/run169-async-fault.md)。

## Run168最新实测：仍进入900e

15:49照片alive4、`GPUX live s=26 TX=83 v=1300b83 B=2`；用户明确确认随后900e。
没有可见GPUF/RAW ACK/CP idle/fence；TX为本版预期保留的绘制点，不是故障PC。
证据见`patches/run168/hardware-20261106-1549.json`，以下保留原发布配置，不覆盖旧产物。

### Run168发布时的配置

镜像：`artifacts/current/run168/UniXNU-fairlady-run168-raw-fault-watch-boot.img`

90,546,176字节；SHA256：
`6984554323d24bd36bc204f4cce0540264967196d49a2f9d40b10d8b2bfd76f6`。

RAW通知/uncached HFI使用DMB排序，不在通知后立即全局DSB；关键路径检查点延后同步绘屏。
等待前/期间只读采样实际SID0/2/5并锁存首份SMMU现场；pending失败不读GX、不贸然复位CM3。
不改stall/terminate、权限、布局、secure归属或固件签名；本地回归/完整重链/正确Run36拆包通过，尚未实测。

只换boot，21H461根盘/unixnu分区不动，确认顶部RUN168。原4GiB/1GiB RAM Data/init208/cpus1/六行HUD/物理写入OFF保持。
若出现GPUF，拍完整末行：FAULT/HOLD是真实FSR异常，READ不是已证明页表fault，GLOBAL是GFSR异常，fv=1才有稳定FAR。
GPUX中的`rst=ffffffff pend=1`表示pending失败时有意未读写reset，不是硬件reset读回全1。
继续推进的完整目标仍为`s=30/0 cp=1 zap=1 fence=47505538`及alive增长；NOTIFY只代表有序发出通知，不证明完成。
若仍900e，最后完整六行即可，无需重测旧版或密文dump。[详细依据与边界](history/run168-raw-fault-watch.md)。

## Run167最新实测：仍进入900e

13:53照片alive4、`GPUX live s=26 W=3d7e650 v=1 B=2`，用户明确确认随后900e。
全局高区布局修正未消除故障，无CP/渲染证明；证据见`patches/run167/hardware-20261106-1353.json`。
以下保留原发布说明，旧boot/1522文件源码归档不覆盖。

### Run167发布时的配置

镜像：`artifacts/current/run167/UniXNU-fairlady-run167-split-global-boot.img`

90,542,080字节；SHA256：
`a7b1abd472829d57e1fa9ff509e08d2e27ff0ef05410efd1d7fe240af30f702c`。

普通GPU全局资源迁至原厂TTBR1窗口，HFI/寄存器/PM4保留49位GPU地址，建表时符号扩展；TTBR0为独立真实空根。
新内存路径与高位地址回归、21组安全后端、冻结CP适配器/ZAP、真实重链与Run36独立拆包通过，尚未实测。
不将该合同差异当作已证实的唯一900e根因；GMU32、secure CSW/TSB、固件、权限和签名流程不变。

只换boot，根盘/unixnu分区不动；正确Run36 UEFI、4GiB/1GiB RAM Data、init208/cpus1、六行HUD、物理写入OFF保持。
确认顶部RUN167，关注末行是否越过s26；目标仍为`GPUX s=30/0 cb=0 hw=T/T cp=1 zap=1 fence=47505538`及alive增长。
失败时给最后六行及继续计时/停屏/900e即可，无需重测旧版或采密文dump。[完整说明](history/run167-split-global.md)。

## Run166最新实测：仍进入900e

11:48照片alive4、`GPUX live s=26 W=3d7e650 v=1 B=2`，用户确认随后900e。
三级表策略修正未消除失败，无CP/渲染证明；证据见`patches/run166/hardware-20261106-1148.json`。
以下保留原发布配置，旧boot与1319文件源码归档不覆盖。

### Run166发布时的配置

镜像：`artifacts/current/run166/UniXNU-fairlady-run166-three-level-boot.img`

90,542,080字节；SHA256：
`d3a6847a73ec8675535579f7f3871fbac534013e9f5ac56882b44858afc833a9`。

修复实际DT的`qcom,use-3-lvl-tables`未纳入GPU/secure几何的问题：有效IAS为min(UBS,39)，GMU仍32位。
VA、权限、TSB、固件与CP/ZAP流程不变；只重编两个内存对象及版本横幅，完整重链/Run36拆包通过，尚未实测。
普通建表/实际context回归及21组真实secure后端通过，冻结START/CP/ZAP回归重跑通过；不宣称已证实900e唯一根因。

只换boot，根盘/unixnu分区不动；正确Run36 UEFI、4GiB/1GiB RAM Data、init208/cpus1、六行HUD、物理写入OFF保持。
确认顶部RUN166，关注末行是否越过s26；完整目标仍为`GPUX s=30/0 cb=0 hw=T/T cp=1 zap=1 fence=47505538`及alive增长。
失败时给最后六行及继续计时/停屏/900e即可，不必重测Run165或采密文dump。[完整依据与验证](history/run166-three-level.md)。

## Run165最新实测：仍进入900e（失败前驱）

10:54照片alive4、`GPUX live s=26 W=3d7e650 v=1 B=2`，用户明确确认随后进入900e。
修正CSW/TSB合同没有消除故障；没有NOTIFY、RAW ACK、CP idle、ZAP或fence证据。
证据见`patches/run165/hardware-20261106-1054.json`。
[首取指复查](history/run165-cp-first-fetch-review.md)记录固件真实RAW次序和未排除项；后续候选为Run166，不建议重复启动Run164/165。
以下保留原发布说明，boot及1184文件源码归档不覆盖。

### Run165发布时的配置与验收目标

镜像：`artifacts/current/run165/UniXNU-fairlady-run165-trusted-csw-boot.img`

90,542,080字节；SHA256：
`cfad85a87b5bba969e8b42052fa25c7c12b4613aa09c8471ef67766b73768eed`。

已确认源码配置冲突：旧CSW为0x100000000，而实际profile配置TSB为[0xf0000000,0x100000000)，正好越过上界。
本版将真实CSW映射/HFI回复改为0xf0000000，TSB原窗口、物理归属和权限不变；准备RAW前核验四项TSB寄存器。
这是修复明确的跨组件合同缺陷，不是根据最后一屏断言900e的唯一根因；4GiB也不是协议上天然非法的地址。
21组真实安全后端、512组安全START、TSB边界/适配器与CP/ZAP回归、真实XNU重链/独立拆包通过，尚未实测。
正确Run36 UEFI/DTB/signature、配置/ADT/trust/RAM Data/用户态组件与Run164一致；不改签名/TRUST，不加滚屏。

只换boot，根盘/unixnu分区不动；4GiB RAM/1GiB RAM Data/init208/cpus1/六行HUD/物理写入OFF保持。
完成仍应为`GPUX s=30/0 cb=0 hw=T/T cp=1 zap=1 fence=47505538`，随后确认alive增长。
若为`GPUX s=25/106 ... at=... v=...`，可能是提交前边界验收拒绝，保留整行；不要将它当CP已执行。
若失败或900e，发完整最后GPUX/GMUF并说明后续状态即可，无需采密文dump。依据和边界见[Run165说明](history/run165-trusted-csw.md)。

## Run164最新实测：CP初始化阶段900e

镜像：`artifacts/current/run164/UniXNU-fairlady-run164-hwsched-cp-boot.img`

90,542,080字节；SHA256：
`e726e125de8f8dcf4fe8b62ad81604b294c8ea679beccee5b39d323e08b3c77a`。

09:54照片alive4、`GPUX live s=26 W=3d7e650 v=1 B=2`，用户确认随后进入900e。
未见NOTIFY/写返回、RAW ACK、CP idle、ZAP或fence；最后检查点不是故障PC，不建议重复测试此版。
证据见`patches/run164/hardware-20261106-0954.json`。以下保留原发布说明，旧boot与1043文件源码归档不覆盖。

在Run163实测START/secure CSW基础上，恢复厂商RAW CP初始化、签名ZAP/PAS13、切换到非安全模式及GPU写回自有fence。
删除旧SQE观察/AP doorbell入口，CPU不直接写SQE_CNTL或ring WPTR；按HWSCHED由GMU处理RAW命令。
纠正此前PAS元数据注册判断：原厂明确要求不能主动注册SHM bridge；使用独立连续4KiB非缓存页并保守常驻。
本地21组生产ZAP后端、原安全21组/安全START512组、CP顺序/适配器/SID2保护回归及实际XNU重链/独立拆包通过。
发布时尚未实测，后续已获得上述900e报告；本版没有CP执行成功证据。

只换boot，21H461根盘/unixnu分区不动；4GiB RAM、1GiB RAM Data、init208、cpus1、CPU显示/触控/panic、六行HUD和物理写入OFF保持。
真正完成的末行应为`GPUX s=30/0 cb=0 hw=T/T cp=1 zap=1 fence=47505538`，随后看alive是否继续增长。
不能只看HFI READY或非零ACK当作CP完成；`s=0/0 cp=0`也不是成功。
失败时拍完整GPUX/GMUF末行并说明继续计时还是900e；不要把最后检查点当故障PC，无需采密文dump。
阶段及PAS纠错依据见[Run164说明](history/run164-hwsched-cp.md)。

## Run163最近通过的实测：真实安全CSW回复与完整HFI START

镜像：`artifacts/current/run163/UniXNU-fairlady-run163-hfi-secure-csw-boot.img`

90,542,080字节；SHA256：
`0edfc8768f47ed5fcb5c133e62a21f1852a97c06b3f70ce6654f328c02c6aceb`。

23:47照片已到`HFI READY s=12/0 ack=7 aq=1 sec=1 mem=10 rq=10 rst=0`，alive=0x26（38秒）。
这是完整握手和真实保护CSW回复的实机证据，不是secure DMA或CP执行证明；尚无后续计时趋势确认。
证据见`patches/run163/hardware-20261105-2347.json`。以下保留原发布说明。

以Run162真实保护内存为前置，严格匹配kind5/0x1007/0x13f000后返回真实64位GPU地址和实际请求handle；
恢复HWSCHED/KPROF/CORE/AQE/START，成功后每100ms检查HFI、GMU和secure context。
不启用SQE/CP/ZAP；不是GPU渲染或Hello动画加速版本。普通分配器仍拒绝secure请求，未伪造保护资源。
21组实际后端、512组安全START、15组负例及6组HFI回归通过；真实XNU编译、完整重链接和独立拆包通过。
正确Run36 UEFI/DTB/signature，配置/ADT/trust/RAM Data/用户态组件与Run162逐字节一致。

只换boot，21H461根盘/unixnu分区不动；4GiB RAM/1GiB RAM Data/CPU显示/触控/panic/六行HUD保持，物理写入OFF。
关注末行：`HFI READY s=12/0 ack=7 aq=1 sec=1 mem=... rq=... rst=0`，然后确认约20秒alive继续增长。
`sec=1`才表示本轮实际处理了匹配的保护CSW请求；`sec=0`即使START有ACK也不能算保护请求验证通过。
若为`HFI STOP`或`HFI FAULT`，保留整行并说明后续是否计时/900e，无需密集拍照或采密文dump。
若仍为`GPUS STOP`，说明真实安全前置尚未完成。完整阶段与边界见[Run163说明](history/run163-hfi-secure-csw.md)。

## Run162历史实测：真实安全内存与SID2

镜像：`artifacts/current/run162/UniXNU-fairlady-run162-secure-memory-boot.img`

90,537,984字节；SHA256：
`1eedc1af2f89ab8d6bb3ae99c9d277c1cfb85b9692b0918aae9501ae28b4a278`。

本版实际执行独立IOKit分配、SHM bridge注册、逐页页表共享、319页CSW归属移交及SID2配置。
完成后保持CM3复位，不启动SQE/CP；不是GPU渲染版本，也不是仅改HUD。
21组生产源码模型、真实XNU编译、完整重链接和独立拆包通过；正确Run36 UEFI/DTB/signature及
配置、ADT、trust、RAM Data与Run160逐字节一致。
23:09照片已到`GPUS READY s=8/0 b=1 pt=4/4 data=319 cb=2 sid=2 on=1`，用户确认后续alive仍增长。
没有新的精确alive数值，不证明secure DMA或CP执行；证据见`patches/run162/hardware-20261105-2309.json`。

只换boot，沿用当前21H461根盘/unixnu分区；4GiB RAM/1GiB RAM Data/CPU显示/触控/panic/六行HUD不变，物理写入OFF。
关注末行`GPUS READY s=8/0 b=1 pt=T/T data=319 cb=C sid=2 on=1`，然后看约20秒alive是否继续增长。
T由实际IAS决定，C为实际空闲bank>=2；不要求固定为4或2。
若为`GPUS STOP`，拍完整末行并说明是否继续计时；无需密集拍照或900e dump。
阶段含义、实现与后续前置见[Run162说明](history/run162-secure-memory.md)。

## Run160最新实测对照：OBS2完成，尚未执行CP

20:29照片alive9、OBS2 36/117、ret1、ctl0/0、wp0、B2、n582、fs400。
1秒观察与真实reset0快照完成，但没有HALT位置位或CP执行证明，未取得后续精确alive照片。
用户曾回原厂Android，完成[只读GPU对照](stock-gpu-reference.md)。Run161仅源码；当前待测已更新Run164，不必重复刷此诊断。
以下保留Run160发布说明；原boot与614文件源码归档均不覆盖。

`artifacts/current/run160/UniXNU-fairlady-run160-sqe-readback-boot.img`

90,533,888字节；SHA256 `c382b942359cfbccd8680eab3a4e373c2971f718b78bf3860cb457ecb56e6ca0`。
仍只写2；读回0不当HALT或执行成功，独立117/OBS2，只做1秒AO/SMMU观察和真实FSR快照。
正常OBS2不复位GMU；预期 `GPUQ OBS2 36/117 ret=1 ctl=0/0 wp=0 B=2 n=... fs=400`，n大于0。
之后约20秒看alive；0x400仅FORMAT，不是fault。真fault/不可读/失去许可仍拒绝。
只换boot，正确Run36链、21H461根盘、CPU显示/触控/panic与六行HUD保持，物理写入OFF。
本地验证通过待实机，不是900e根因修复或GPU渲染版本；见[Run160](history/run160-sqe-readback.md)。

## Run159历史实测：写2返回，读0，软件116拒绝

19:53照片alive8、FAIL35/116、ret1、ctl0/0、wp0、B2、n0、fs400；用户确认后续继续计时。
读回假设导致提前拒绝，尚未进入观察；源码失败路径随后复位GMU，不能据此认定持续GMU运行或HALT成功。
以下保留原发布说明。此次没有报告900e，0x400不是实际SMMU fault。

`artifacts/current/run159/UniXNU-fairlady-run159-sqe-halt-only-boot.img`

90,533,888字节；SHA256 `bb2f7e25c4e80e0db8971b12311e9f09c5c4399ef01ea25b8281fae9d11bc129`。
Run158已实测存活；本轮只请求SQE控制2，区别于失败的1/3，不请求启用或首CP包。
预期 `GPUQ HALT2 35/112 ret=1 ctl=前/2 wp=0 B=2 n=... fs=0`，之后约20秒看alive。
这是HALT-only位隔离，不是厂商正常启动配方、流水线排空或GPU渲染资格。
只换boot，正确Run36链、21H461根盘及CPU显示/触控/panic保持，物理写入OFF。
本地验证通过待实机；见[Run159](history/run159-sqe-halt-only.md)。

## Run158历史实测：无SQE写入对照存活

18:32照片alive9、PRE34/112、wr0、pre0、wp0、B2、n574、fs0。
用户报告未崩溃，随后在20秒继续计时的问题中确认仍在计时；未取得后续精确alive照片。
以下保留原发布说明。此结果不单独证明写访问、bit0或微码取指中的哪项是根因。

`artifacts/current/run158/UniXNU-fairlady-run158-pre-sqe-boot.img`

90,533,888字节；SHA256 `8f83c39fb9fa882b7ade4dc0b2776e290dcb579abec51d2deef359aefe456465`。
保留Run157全部前置，只读原SQE控制，完全不写SQE/非0 WPTR，不提交CP_INIT或进入ZAP。
仅AO/SMMU观察1秒后预期 `GPUQ PRE 34/112 wr=0 pre=... wp=0 B=2 n=... fs=0`。
若PRE稳定，请约20秒后看alive；若仍900e，请给最后完整六行即可，无需等待GPU帧/Hello。
只换boot，正确Run36链、21H461根盘、4GiB/1GiB RAM Data、物理写入OFF及CPU显示不变。
本地验证通过待实机，不是GPU修复/渲染版本；见[Run158](history/run158-pre-sqe.md)。

## Run157历史实测：SQE暂停值3也900e

18:10最后alive4/s33/W=3d02054/v3/B2，用户确认900e；未见SQE-RET、HALT读回或停止。
不能认定写指令完成或据此定位故障；以下保留原发布说明，不建议重复启动。

`artifacts/current/run157/UniXNU-fairlady-run157-sqe-halt-boot.img`

90,533,888字节；SHA256 `feca22b3fdee54cbc21016411b5a3d511f418edb93d47c07c1ed179bae4b8a8f`。
按固定主线A8xx参考只写SQE HALT=3，核对同寄存器真实前后值；不写启用1，不提交首包。
关注GPUQ HALT/FAIL、ctl=前/后、ret、B；HALT后约20秒alive是否增长，不是GPU成功。
只换boot，不动正确Run36链与21H461根盘；见[Run157](history/run157-sqe-halt.md)。

## Run156历史实测：空ring仍900e

17:20最后仍s32/W=3d02054/v1/B2，无SQE-RET；用户确认900e。
本版无CP_INIT/非0 WPTR，不能再把它们当本次必需触发点；以下保留发布说明，不建议重复启动。

`artifacts/current/run156/UniXNU-fairlady-run156-sqe-isolate-boot.img`

90,533,888字节；SHA256 `b7d3deab59fb17fa74818f79d68c8ed5074d490f41114ccab5167eb7092473eb`。
保持Run155前置，只启用SQE并观察200ms，不提交CP包、不写非0 WPTR、不进入ZAP。
关注GPUQ HOLD/FAIL、ret、wp及B；HOLD和cp=0是本轮预期，不是GPU执行成功。
若HOLD稳定，约20秒后反馈alive是否推进即可，不必等GPU帧；见[Run156](history/run156-sqe-isolate.md)。
只换boot，不动正确Run36链与21H461根盘；六行HUD及CPU显示/触控/panic保持，未操作手机。

## Run155历史实测：B=2后仍900e

14:46最后仍为s26/W=3d02054/v1，B=2证明两组票及清理已完成；用户确认900e。
未见CP/ZAP完成，补票未消除故障，以下保留原发布说明，不建议重复启动。

`artifacts/current/run155/UniXNU-fairlady-run155-ap-bus-boot.img`

90,533,888字节；SHA256 `ff40802c716f019dffa029a75311652fac1a6f792c0c2e6936197cf373e876c0`。
仅新增本板 cmd-db/DT 导出的 AP 总线启动票，CM3释放前完成并保留；失败停在SQE前。
HFI/BW1、固件、页表/IOVA和安全链不改。六行HUD不变，末行B=2表示两组票已完成，
失败为GPUB；首次执行仍须s30/0、cp1、zap1、fence47505538，不是GPU渲染资格。
只换boot，正确Run36链和21H461根盘不动；见[Run155](history/run155-ap-bus.md)。
本地验证不等于实机根因已修复；无需重测旧版或重新采集密文dump。

## Run154已反馈：同一首提交检查点，暂停试探构建

2026-11-05 13:35照片仍为 `GPUX live s=26 W=3d02054 v=1`，无 NOTIFY/CP 完成证据。
本次用户未明确确认900e。阶段号或地址布局变化不是首次执行进展；无需重复旧版。
已复核出 AP CNOC/DDR 底票与带宽归属的等价验证遗漏，但未定位崩溃因果。
先按[Run150–154复盘](history/run154-bringup-retrospective.md)补齐合同与实验门槛，本次没有新镜像。
以下保留原发布说明，已发布镜像和源码快照不改。

最近发布镜像：`artifacts/current/run154/UniXNU-fairlady-run154-bootstrap-va-boot.img`。
90,533,888字节；SHA256 `847a00d7b0ac2d41358f1ffe7d29a32a5b5a910bbc88345cd0e103f7041ce0e4`。

六个私有GPU启动缓冲区改用13T成功链的独立低VA，在页表commit前做槽/容量/对齐/碰撞校验；
普通HFI共享VA、实际backing/权限、SID5、TSB及签名PAS13不变。不是旧高VA已证实非法。
只换boot，正确Run36链和根盘不动；见[Run154](history/run154-bootstrap-va.md)。
关注s26 NOTIFY/BUSY/IDLE或新的具体错误；最终仍须s30/0、cp1、zap1、fence47505538。
没有实机GPU执行或加速资格，最后绘制点不是故障PC，不再收集密文dump。

## Run153历史实测：同一首提交检查点后900e

13:05仍为s26/W=3d02054/v1；用户随后确认900e，未见NOTIFY或CP完成。
以下保留原发布说明，不建议原样重复启动。

当前测试镜像：`artifacts/current/run153/UniXNU-fairlady-run153-gpu-context-boot.img`。
90,533,888字节；SHA256 `483872accd7c171a5b0a3ab1d9d2b34f4635a97f19ce72a68e3576c48a3728cc`。

GPU IAS按真实IDR2.UBS选择并贯穿提交/重建/CB0激活；GMU仍32位。
GPU采用HUPCF=1/CFCFG=0，保留错误记录与轮询，ACTLR仍按本板DT取0x32b；TSB、PAS13不变。
继承首SQE/WPTR连续提交及GMEM/IRQ顺序修复，无新刷屏；详见[Run153](history/run153-gpu-context.md)。
只换boot，正确Run36链和同一21H461根盘不变。关注s26 NOTIFY/BUSY/IDLE及具体失败码，
成功仍须s30/0、cp1、zap1、fence47505538；无实机GPU加速资格，最后绘制点不是故障PC。

## Run152历史实测：s26首提交检查点后崩溃

12:42照片为s26/W=3d02054/v1；用户报告崩溃，未再次明确900e，未见NOTIFY或CP完成。
以下保留原发布说明，不建议无改动重复启动。

当前测试镜像：`artifacts/current/run152/UniXNU-fairlady-run152-sqe-handoff-boot.img`。
90,533,888字节；SHA256 `bd36938b17018602450fdab1a27f5bda4132600077a7a367da18bf7eb552321a`。

CP_INIT及timestamp先发布，SQE/WPTR连续写，完成前不读GX；未接GPU中断时保持IRQ投递0，
按13T成功链将GMEM保护延后至签名ZAP及unsecure之后。错误轮询、TSB及PAS13仍保留。
只换boot，根盘与正确Run36链不变；完整说明见[Run152](history/run152-sqe-handoff.md)。
关注s26的W=3d02054、NOTIFY=3d0201c及BUSY/IDLE；成功仍须s30/0、cp1、zap1、fence47505538。
末行仍不是故障PC，GPU执行与加速均无实机资格；无需重新收集密文dump。

## Run151历史实测：仍在SQE启动前后900e

12:16照片仍为alive4、s25/W=3d02054/v1；用户明确报告900e。
无CP/ZAP完成证明，不再建议原样重复启动；以下保留发布说明与原镜像hash。

当前测试镜像：`artifacts/current/run151/UniXNU-fairlady-run151-pre-sqe-boot.img`。
90,529,792字节；SHA256 `bec3f70024ab79b87581f4e6d6a67cc218ab8efa965cecc1695bd6395ab9c046`。

按13T成功旧链补两级GBIF halt清零/回读、真实空闲CB0、64槽保护表及SQE前ring指针/寄存器校验。
没有绕过安全或加入新刷屏；AP四ACK、签名ZAP和独立GPU写回目标不变。
若停s21/101，请保留m字段；s24/105保留at/v；s25/106为SQE前校验。
只换boot、根盘不动；正确Run36 UEFI及其他既有配置保持。见[Run151](history/run151-pre-sqe.md)。
900e是否解决、CP执行及系统GPU加速仍待实机，最后绘制点不当作故障PC。

## Run150历史实测：SQE启动前后900e

2026-11-05用户报告900e，最后为alive4、s25/W=3d02054/v1；没有CP/ZAP完成证明。
不再建议无改动重复启动。历史镜像：`artifacts/current/run150/UniXNU-fairlady-run150-ap-ring-boot.img`。
90,529,792字节；SHA256 `61ef9995cc21d094f61648e33fe9855323242780b3e2d31f15098e38df657763`。

不发送HWSCHED/KPROF/AQE功能命令；PERF/BW/CORE/START四ACK后走实际AP ring，
保留A840v2固件、SID0、签名ZAP、OOB/GX/AHB及失败隔离，CPU显示不变。
GMUB目标 `s12/0 ack4 rst0`；GPUX目标 `s30/0 cp1 zap1 fence47505538`。
s25/106是ring/SQE，s26/107是CP/timestamp；停住请保留完整最后六行。
W=3d0201c是AP WPTR写前点，不是故障PC。不新增刷屏，不操作手机。
只换boot，仍配21H461根盘、正确Run36 UEFI、4GiB/1GiB RAM Data、cpus=1及物理写入OFF。
完整说明及验证边界见[Run150](history/run150-ap-ring.md)；GPU执行及加速仍未实机通过。

## Run149历史实测：越过START后再次崩溃

22:48最后屏幕为 `GPUX live s=26 W=3d7e650 v=1`；W不是故障PC，无CP或ZAP完成证明。
此版不再作为待测建议，不需无改动重复启动。以下保留当时安全核查与发布说明。

重新核对myron/a8xx仍为5bbeb3b：它把GMU/SMMU交给板级回调，没有完整保护内存/ZAP后端。
厂商真实安全链分为HLOS→VMID_CP_PIXEL归属、secure GPU domain与CP后ZAP认证/切换；
本地缺前两项，但不能仅据此认定当前CP崩溃根因。不得用普通RAM或直接TRUST_CNTL绕过。

[实测与安全参考核查](history/run149-security-review.md)。
原Run149镜像/发布快照不改，以下保留原发布说明。

## Run149历史发布说明：显式AQE-off，保留硬件微码基址

```text
artifacts/current/run149/UniXNU-fairlady-run149-aqe-off-boot.img
90,525,696 bytes
SHA256 3340f8f10fbe2307c646d52e9fb52273f1917a360a9658645adac88fd2134da2
```

Run148已经通过非安全kind4分配；下一请求是kind5、flags1007（明确GFX_SECURE），
停s11/90/ack6/mem7，未进入CP。这不是继续放宽普通RAM白名单能正确解决的问题。
完整AQE模式需要真实protected memory/secure domain，当前尚未实现。
本轮改为受控SQE/CP-only候选：CORE后显式发送feature29=0，必须收到真实ACK；
SQE/AQE0硬件微码基址及197项配置保留，不去掉secure标志，不假回地址/句柄，不改固件。
七ACK、已配置且关闭的状态必须同时匹配才允许CP。
这不是厂商完整AQE模式，也不保证当前固件关闭后不再请求secure内存；如仍请求，继续安全停90。

只换boot，保持21H461根盘、正确Run36链、4GiB/1GiB RAM Data、cpus=1、
208项var、物理盘写入OFF及原CPU显示/触控/panic。仍六行HUD，不操作手机，不再采集900e。
观察能否越过GMUB：s14表示配置协商未通过，s11/90表示分配仍被安全拒绝；
进入GPUX后，完整成功仍需 `s=30/0 cp=1 zap=1 fence=47505538`。
先前CP阶段900e尚未被证明解决，fence成功也不是Hello的GPU渲染。

Run149已撤回，不再提供该历史镜像的启动命令；当前测试使用本页顶部Run150。

[证据、隔离策略与测试](history/run149-aqe-off.md)。旧发布镜像/快照不覆盖。

## Run148 历史候选：非安全分配已过，secure分配受控停止

22:25实测s11/90/ack6/mem7/k5/fl1007/sz13f000/rst1。不是普通RAM误拒绝；以下保留原发布说明。

```text
artifacts/current/run148/UniXNU-fairlady-run148-csw-memory-boot.img
90,525,696 bytes
SHA256 49dc5bd3cd46fd139a3c3c72a090cc82a50dc9c777a7b36c11d6b5a5b58c5371
```

Run147本次没有900e，但停在 `s11/90 ack6 mem6 k4 fl33f sz13f000 rst1`，
尚未进入CP，不能据此证明旧CP崩溃已解决。
明确原因是本地白名单误拒绝厂商非安全CSW上下文RAM：1276KiB小于现有2MiB单池。
本轮仅允许kind4，仍使用真实自有零初始化RAM、原权限/RW/NX GPU页和GMU预映射；
不扩池，不启用抢占，不放行secure/MMIO，不修改运行中GMU页表。

只换boot；21H461根盘、正确Run36链、4GiB/1GiB RAM Data、cpus=1、
208项var、物理盘写入OFF、CPU显示/触控/panic不变。仍六行HUD，未操作手机。
成功仍需 `s=30/0 cp=1 zap=1 fence=47505538`，不是仅看ack7。
失败时保留GMUB末行的s/ack/mem/k/fl/sz/d或完整GPUX/GMUF六行。

```sh
fastboot boot artifacts/current/run148/UniXNU-fairlady-run148-csw-memory-boot.img
```

[来源、回归与证据边界](history/run148-csw-memory.md)。原Run147发布物不覆盖，不再采集900e。

## Run147 历史候选：START非安全RAM被本地误拒绝

21:55实测s11/90/ack6，新增AQE协商已通过，但kind4 RAM未分配，CP尚未执行。以下保留原发布说明。

```text
artifacts/current/run147/UniXNU-fairlady-run147-aqe-contract-boot.img
90,525,696 bytes
SHA256 2e72d2e622aa50d3a3536d77dd747819544ceb01ea9e61c943418c27e8b9ab5d
```

Run146最后为 `GPUX live s=26 W=3d7e650 v=1`，用户报告随后崩溃。
W是HOST2GMU doorbell写前标记；既不能证明写入返回，也不能断言崩溃发生在该store。
本轮对照匹配Gen8.2.1源码，补齐此前缺失的AQE feature29、AQE0微码基址、
AQE0/1管线权限/错误掩码；成功协商后生产START要求七ACK。
固件CONTEXT_BAD150可完整接收至255字并解析九字头、packed sections；
与AO故障并发也先保存错误，不读GX。原末行显示GMUF，不加滚屏。

只换boot；21H461根盘、正确Run36 UEFI/shim/DTB、4GiB/1GiB RAM Data、cpus=1、
208项var、物理盘写入OFF、原CPU显示/触控/panic不变。未启动或刷写手机，不再采集900e。
成功仍需 `s=30/0 cp=1 zap=1 fence=47505538`，尚非Hello GPU加速。
若失败，保留完整六行，重点GMUF的e/k/v或最后live行；无需密集拍照或长等。

```sh
fastboot boot artifacts/current/run147/UniXNU-fairlady-run147-aqe-contract-boot.img
```

[完整核查、测试与未排除的风险](history/run147-aqe-contract.md)。
已确认的是源码缺口，不是特定崩溃指令；实机待测。

## Run146 历史候选：s26/doorbell前记录后报告崩溃

21:15照片末行为s26/W=3d7e650/v1，无ACK。以下保留原发布说明，不是当前待测入口。

```text
artifacts/current/run146/UniXNU-fairlady-run146-cp-aperture-boot.img
90,525,696 bytes
SHA256 9b9f07c1f29c06ab45fb363c3286fa7fffb7ac2eb798f1e9d532b6546aad20a0
```

Run145再次进入900e，末行s26/TX83/vd00b83，未记录ACK；这不是错误83。
匹配厂商路径要求为实际GPU context bank配置CP SMMU aperture，
本地只完成SMR/ECATS而遗漏该安全调用。本轮在GX仍collapsed、vote/OOB/RAW之前
查询并执行0x42000c1b，失败停s21/102，无绕过；仍不能宣称崩溃PC已证明因果。
myron/a8xx重新fetch仍为5bbeb3b，CP包一致，不套A740 ring或固定bank0。

只换boot；21H461根盘、正确Run36链、4GiB/1GiB RAM Data、cpus=1、
208项var、物理盘写入OFF、旧权限/隔离/签名检查不变。未启动或刷写手机，实机待测。
六行HUD末行新增PUBLISH、W、NOTIFY以区分queue发布和doorbell写前/写后；
若失败拍完整六行，尤其s21/102的ap/cb/smc字段或最后checkpoint，不需长等。
成功仍需 `s=30/0 cp=1 zap=1 fence=47505538`，不是系统渲染或Hello加速。

```sh
fastboot boot artifacts/current/run146/UniXNU-fairlady-run146-cp-aperture-boot.img
```

[来源、测试与证据边界](history/run146-cp-aperture.md)。
本次没有取得新dump，按用户要求不再采集900e。

## Run145 历史候选：RAW传输前后未分明，再次进入900e

20:46最后TX83/vd00b83，之后用户报告900e，无ACK或CP完成证明；以下保留原发布说明。

```text
artifacts/current/run145/UniXNU-fairlady-run145-cp-start-boot.img
90,521,600 bytes
SHA256 6e4b679a27fb16cf4d384ce7390002bb19ddeb973dd86a0674a1e74982aeedfa
```

Run144最后照片已到 `GPUX live s=26 step=0 v=0`，用户报告随后崩溃，未证明CP完成。
对照myron及匹配厂商：CP包一致，不改用A740 ring；GPU微码从privileged-only修为厂商RO+EXEC，
GMU权限、pwrup/fence RW/NX及SID5不改。SID0补真实unprivileged指令ECATS。
RAW发布后直到AO BUSY清零都不读GX；RAW失败采集也跳过GX，不重试或释放DMA。
修复的是确认的源码差异与风险，尚不能宣称特定崩溃指令或900e已经解决。

只换boot；21H461根盘、正确Run36链、4GiB/1GiB RAM Data、cpus=1、208项var及物理盘写入OFF不变。
仍六行HUD，末行会区分TX/ACK/BUSY/IDLE；若失败保留最后完整六行即可，不必长等。
成功仍需 `s=30/0 cp=1 zap=1 fence=47505538`，不是单看ACK，不代表Hello加速。
本地回归和封装校验通过，实机待测；未操作手机。

[本轮源码、测试与证据边界](history/run145-cp-start.md)。

## Run144 历史候选：CP入口后报告崩溃

20:18照片已到CP入口s26，之后用户报告崩溃。以下保留原发布说明，不再作为当前启动建议。

```text
artifacts/current/run144/UniXNU-fairlady-run144-gx-guard-boot.img
90,521,600 bytes
SHA256 42d60e97e0a709f2f86787cd4b5246c907f5f6b7fff265a5e5c2e798d7ac535a
```

Run143已进入900e；dump完整保存，但关键段有加密侧车，未取得明文崩溃PC。
本轮修复独立确认的源码风险：无成功OOB租约的失败抓取仍可能读GX、
漏厂商五项AHB超时保护、GMEM/aperture缺回读。不是dump已证明根因，也不保证所有900e已解决。
保留完整CP/ZAP/写回候选，不跳检查或伪造哨兵。实机待测，未操作手机。

只换boot；继续使用21H461根盘及正确Run36 UEFI/shim/DTB。
4GiB/1GiB RAM Data、cpus=1、208项var、物理盘写入OFF、CPU显示/触控/panic不变。

仍六行HUD。成功需末行 `GPUX s=30/0 ... cp=1 zap=1 fence=47505538` 同时满足，
仅代表实际GPU执行，不是系统渲染或Hello加速。
若再次失败，拍完整六行，尤其末行 `GPUX live s=... W/R/SMC=... v=...`；
这是访问之前的checkpoint，不表示该访问完成。线程正常返回会恢复具体错误，不需长等。
live阶段1–7是上电到GMU启动，20–29为GPU执行；s23/d5为租约拒绝、CX s3/28为AHB保护失败。

[源码修复、测试与证据边界](history/run144-gx-guard.md)；
[从START到GPU渲染仍缺什么](gpu-start-audit.md)。

## 2026-11-04 19:10 更新：Run143 已报告 900e

用户确认实际启动Run143后崩溃进入900e；不再将此版视为尚未实测的候选，也不建议继续重复启动。
已从同次900e完整保存全部67项内存调试区段，共16,034,188字节，并逐文件回读大小/SHA256、fsync。
原始文件在 `out/crash/run143-20261104-1857/recovered/`，校验报告在其父目录的
`integrity-validation.json`；完成保存后才发送复位。原镜像及发布源码快照未改变。
TZ/HYP等关键诊断段具有加密侧车和高熵内容，目前不能据此宣称已定位崩溃PC或根因。
采集过程和边界见 [Run143 900e记录](history/run143-900e-dump.md)。以下保留原发布说明。

## Run143 历史发布说明：已报告900e，不建议重复启动

```text
artifacts/current/run143/UniXNU-fairlady-run143-gx-status-boot.img
90,521,600 bytes
SHA256 5fcae13cb71005978a245eda8b6cffd81063f3c5996177a14683a03fad91f076
```

Run142实测停在s23/104、cp0；确认旧GX判据误读GPUCC+905c复位寄存器，
另修正word4000–dbff配置写入被丢弃的问题。改用厂商GFX_PWR_CLK_STATUS，
MMU激活前检查真实POWER_OFF，GX访问前要求电源/时钟两项OFF都清零。
本地编译实际生产适配器并验证全部191项配置、后续GMEM保护、地址边界和拒绝分支。

只换boot，保留21H461根盘和正确Run36 UEFI/shim/DTB。
4GiB/1GiB RAM Data、cpus=1、208项var、物理盘写入OFF；CPU显示/Hello/触控不变。

仍六行HUD，成功末行：
```text
GPUX s=30/0 cb=<bank> hw=<实际页数>/<总数> cp=1 zap=1 fence=47505538
```
四项s30/0、cp1、zap1、fence47505538同时满足才算GPU执行通过；
这不是绘制帧，尚未接入Metal/Turnip/native17用户态及IOSurface呈现，不宣称Hello加速。

s23失败会显示o/gx/d/fw/ao/fs；d1健康失败、d2 OOB超时、d3 GX仍关、d4不可读。
OOB及GX各最多100ms等待，不绕过电源检查。拍完整六行即可，不必长等。
fs400只是FORMAT，不把未报告故障的FAR当作访问地址。
失败捕获并隔离保留资源；CM3复位不证明GPU停机，不自动重试或释放。

[本轮根因、源码与测试](history/run143-gx-status.md)；
[到可用渲染仍缺什么](gpu-start-audit.md)。
发布时本地回归和封装校验通过；之后用户实测进入900e，原镜像和快照保留供追溯。

## Run142 GPU执行前驱：实测s23/104（历史产物）

```text
artifacts/current/run142/UniXNU-fairlady-run142-gpu-exec-boot.img
SHA256 b5f126f4cd699834563a1987bffc139a760cdd8245f382fc4013fe1d1320ce89
```
18:35照片见s23/104、h0/0/0、cp0、fs400、rst1。
已越过GPU映射和vote；未进入CP。旧HUD不足以判定OOB ACK；
BCR误判据和后续写窗口缺陷的分析见[实测记录](history/run142-gpu-exec.md)。
不再推荐此版启动，旧镜像和发布快照不改。

## Run141 START与5项RAM服务已实测（历史产物）

```text
artifacts/current/run141/UniXNU-fairlady-run141-hfi-start-boot.img
SHA256 e075c990b5a29f428dfa8c82ef79c497e74e4b2d127b01db39b9a538e13e2e64
```

17:01照片：`s=12/0 fw=100 ack=6 mem=5/80K cn=0 rst=0`。
START成功，GMU4263页/19regions/SID5/bank20仍挂接。cn0不代表counter已可用，
图中也没有各分配类型/flags。短时照片不证明长期健康；当时未启GPU执行或渲染。
[实测记录](history/run141-hfi-start.md)，旧镜像和快照不覆盖。

## Run140 五步控制核前缀已实测通过（历史产物）

```text
artifacts/current/run140/UniXNU-fairlady-run140-hwsched-core-boot.img
SHA256 5c51714827dfe1ffea52c9339b7e2d3eb91f5480b39ca848ca24fe9cf5968243
```

16:22照片确认 `s=11/0 fw=100 h=1 ack=5 ctx=19708/16/18432 sl=7 rst=0`。
PERF/BW/HWSCHED/KPROF/CORE 全通过，实际三 slice；没有 H2F_START/GPU boot，
短时照片不证明长期健康。原镜像/源码快照不改。[实测记录](history/run140-hwsched-core.md)。

## Run139 PERF/BW双ACK已实测通过（历史产物）

```text
artifacts/current/run139/UniXNU-fairlady-run139-hfi-protocol-boot.img
SHA256 294d420b1429d6aa2f63aca11ff5001ae141c5400f10eb568551e1fbe2b30ed9
```
15:44照片确认 `s=8/0 fw=100 h=1 ack=2 d=0 e=0 rst=0 at=60015350 v=110303`。
两表成功且未复位；外层response seq1合法，关联依据是嵌入req_hdr。
不代表主动带宽/DVFS、CORE或GPU渲染，也不是长期健康证明。
[实测证据与实现](history/run139-hfi-protocol.md)，原镜像/发布快照不改。

## Run138 通用三字ACK被本地误拒绝（历史产物）

```text
artifacts/current/run138/UniXNU-fairlady-run138-hfi-tables-boot.img
SHA256 73100de18fe9f2e43d82adf2000b66e68f6bb745f251501b356224b8e7ea7884
```
15:18照片：`s=6/81 fw=100 h=1 ack=0 d=0 e=0 rst=1 at=60015350 v=1030f`。
HFI返回PERF三字ACK，但长度校验误要求四字；d/e是尚未解析的初值，不能认定PERF或BW已成功。
[实测与历史目标](history/run138-hfi-tables.md)，原镜像/快照不改。

## Run137 FW/HFI与ACK已通过，查询NO_ENTRY（历史产物）

```text
artifacts/current/run137/UniXNU-fairlady-run137-gmu-privileged-boot.img
90,505,216 bytes
SHA256 bac7e73abb1862210c23232212143ec170e0a31feccf583fe125ea2670b0ed79
```

14:37照片：`s=6/83 fw=100 h=1 ack=1 d=ffffffff e=8 rst=1 at=60015350 v=1040c`。
特权映射和真实指令ECATS使固件越过原权限故障；e8是GMU_ERROR_NO_ENTRY，数据/status解码正确。
尚不能区分查询不受支持与条目未初始化；rst1是负ACK后安全复位。
[实测证据与历史目标](history/run137-gmu-privileged.md)，旧镜像/发布时快照不变。

## Run136 固件执行已证实，特权指令权限故障（历史产物）

```text
artifacts/current/run136/UniXNU-fairlady-run136-gmu-vendor-order-boot.img
90,505,216 bytes
SHA256 e064db48556e345d35d00757e1515c45ca00e030b40f605d0632872e7ce72dee
```

14:16照片：`GMUB s=4/75 fw=0 b=1141516 fs=408/0 va=4000 sy=70063 ao=0 rst=1`。
原生标记证明reset及bootstrap缓存操作已完成；FSR.PF、FSYNR.PNU/IND及level3定位到特权指令权限故障。
旧数据ECATS不覆盖指令访问；原页表Execute已设置，但漏厂商IOMMU_PRIV。尚未到HFI。
[实现与实测](history/run136-gmu-vendor-order.md)，原镜像/发布时快照不变。

## Run135 AO通过、FW ready超时（历史产物）

```text
artifacts/current/run135/UniXNU-fairlady-run135-ao-mask-readback-boot.img
90,505,216 bytes
SHA256 2e7e6d669c51e49a8dd30ddc392b69f933f49261012b442a87663a285797404d
```

13:47照片确认GMUM 167/167/SID5正常，GMUB s4/75/fw0/at3d7e070/v0；
CM3释放回读0已通过，最终rst1是FW等待失败后的重新复位。未开始HFI，未确认超时根因。
[实现与实测](history/run135-ao-mask-readback.md)，原镜像/发布时快照不变。

## Run134 NC与167页实测通过，AO读回误拒绝（历史产物）

```text
artifacts/current/run134/UniXNU-fairlady-run134-nc-word-access-boot.img
90,505,216 bytes
SHA256 3bcb63a0721a697eb513e7ad6532f54aa8ec9f56c6c1f9baea81f1ce921c172f
```

13:36照片确认GMUM n11/pg167/hw167/167/SID5 on1；CM3/HFI前置通过，但停在
`GMUB s=2/74 fw=0 h=0 ack=0 d=0 e=0 rst=1 at=3d8ec18 v=7f`。
尚未释放CM3；这是AO mask高位回读要求错误，不是再次panic或固件超时。
[NC修复与后续实测](history/run134-nc-word-access.md)，原镜像/快照不变。

## Run133 非缓存清零panic（历史产物，不再推荐启动）

```text
artifacts/current/run133/UniXNU-fairlady-run133-gmu-coldboot-boot.img
90,505,216 bytes
SHA256 769362db3157096f23808b9811ff94245afb31c5b6d3a7b30ad73c214f3e13ce
```

11:48照片确认PC fffffff00c0e63a4位于bzero+44的dc zva,x3，LR来自allocate。
0xa7000长度对应新167页NC arena，FAR本来已64字节对齐。尚未执行CM3/HFI，
不能把这次panic当成固件启动失败，也没有167页成功的实机证据。
[发布时实现与后续实测](history/run133-gmu-coldboot.md)，原镜像/快照不变。

## Run132 时钟实测组合（历史产物）

```text
artifacts/current/run132/UniXNU-fairlady-run132-pll-readback-boot.img
90,501,120 bytes
SHA256 a09971585c0de720680627357ef6687f4f3091d8f87562d0ed6f8862689bdd0e
```

Run131已通过共享父投票/lock及GPU export；当前拒绝来自L_VAL写44440031后仅回读00440031。
新版保持厂商完整写值，只核验有效L/cal23:0、alpha15:0及输出/even控制，移除多余process高字节要求。
opaque analog不强求未知位全字回显，仍拒绝不可读并强制实际cal/lock、RCG和分支检查。
按厂商prepare仅在PCAL_NOT_DONE时校验23:16校准字段；共享投票/不撤票策略不变。

```text
GPU A840 pll-readback-ok fw=4/4
GMUM E=3 n=9 pg=162 cb=<bank> hw=162/162 sid=5 on=1
GMUCK s=8/0 lock=1 gv=1 MHz=475/150 g=100201 h=100603 rst=1
```

成功看s8/0、lock1、rst1，gv0或1均可。MHz是标称推导，不是测量；CFG可含保留位。
失败拍完整GMUCK/TOUCH；gp=MHz/MODE/OPMODE/USER/AP_VOTE，后四项hex，at/v为最后物理地址/读值。
仍六行HUD。只换boot，正确Run36链/21H461根盘/4GiB与1GiB RAM Data/cpus=1/208项var及物理盘写入关闭保持。
23:08照片确认s8/0、lock1、gv1及上述两个RCG配置；时钟阶段实机通过，原镜像不变。
**CM3仍复位，没有GMU固件执行/HFI/GPU加速**；无真实SEP/数据加密。

```sh
fastboot boot artifacts/current/run132/UniXNU-fairlady-run132-pll-readback-boot.img
```

[实机定位、厂商来源、A840复核与回归](history/run132-pll-readback.md)。

## Run131 共享父投票实测通过（历史产物）

```text
artifacts/current/run131/UniXNU-fairlady-run131-gpll0-vote-boot.img
90,501,120 bytes
SHA256 85d2ec91d55d88ae6712cc6455debd393ee372b7dbefff0eab74002275c89ec6
```

Run130照片是共享OPMODE0判据拒绝，162页/SID5仍正常，尚未写时钟。
新版按厂商USER_CTL bit25分支：投票模式只OR GCC52020 bit0并读回/有界等锁，不要求软件OPMODE1；
手动模式仍要求RUN与lock/OUTCTRL/RESET_N，不直接强写共享PLL运行/频率。保留其他vote，失败不撤票。
随后继续原GMU475/HUB150配置，最终检查父配置/vote未变化。

```text
GPU A840 gpll0-vote-ok fw=4/4
GMUM E=3 n=9 pg=162 cb=<bank> hw=162/162 sid=5 on=1
GMUCK s=8/0 lock=1 gv=1 MHz=475/150 g=100201 h=100603 rst=1
```

成功看s8/0、lock1、rst1；gv1为vote路径，gv0为已运行manual路径，均可。
失败拍完整GMUCK/TOUCH；gp=MHz/MODE/OPMODE/USER_CTL/AP_VOTE，后四项hex，at/v为最后物理地址/读值。
仍六行HUD，频率是标称配置推导而非测量。**CM3仍复位，尚无GMU固件执行/HFI/GPU加速。**
只换boot，不重刷根盘；正确Run36链、21H461、4GiB/1GiB RAM Data、cpus=1、208项var及物理盘写入关闭保持。

```sh
fastboot boot artifacts/current/run131/UniXNU-fairlady-run131-gpll0-vote-boot.img
```

[来源、修复与测试](history/run131-gpll0-vote.md)，21:23共享vote/lock通过，本地L_VAL全字回读拒绝；无真实SEP/数据加密。

## Run130 时钟前置拒绝实测（历史产物）

```text
artifacts/current/run130/UniXNU-fairlady-run130-gmu-clocks-boot.img
90,501,120 bytes
SHA256 cc57b353f543247bb7595d6645a416e865ff54a834257c8d75c028a05c0ef0f7
```

Run129实机已通过ARC双ACK/ready/fresh完成和清理，s5/0/a3/h1/1/reset1，162页与SID5保持。
本轮直接按匹配厂商源码配置时钟：本地PLL0标称950MHz、even /2给GMU475MHz；
验证共享GPLL0已运行600MHz/even /2，仅OR GPU divided-export bit16，HUB再/2得150MHz。
不重置/调频/改共享PLL投票；冷启动校准、锁定、有界RCG更新及分支检查齐全，拒绝未知/live错误状态。

```text
GPU A840 gmu-clocks-ok fw=4/4
GMUM E=3 n=9 pg=162 cb=<bank> hw=162/162 sid=5 on=1
GMUCK s=8/0 lock=1 MHz=475/150 g=100201 h=100603 rst=1
```

成功看s8/0、lock1和rst1；g/h可含保留的其他位。MHz是配置推导的标称值，不是测量。
失败拍完整GMUCK与TOUCH，保留gp/at/v；ARC失败仍显示GMUV。仍六行HUD，没有新增刷屏诊断。
**CM3仍复位，尚无GMU固件执行/HFI/GPU加速。** 只换boot，不重刷根盘。
正确Run36链、21H461、4GiB/1GiB RAM Data、cpus=1、208项var及物理盘写入关闭保持。
20:53实机s2/53、at100004/v0；尚无时钟写入，原结果与后续分析见[实现与测试](history/run130-gmu-clocks.md)，无真实SEP/数据加密。

```sh
fastboot boot artifacts/current/run130/UniXNU-fairlady-run130-gmu-clocks-boot.img
```

## Run129 ARC完整完成/清理实机通过（历史产物）

```text
artifacts/current/run129/UniXNU-fairlady-run129-arc-completion-boot.img
90,501,120 bytes
SHA256 2f770359b3d81b77941643c33801f4a28fccbc878e255c7a63cf94a96c3fc928
```

Run128已读到CX30000/MX30010和index8、双命令完成位a3，但最终组合条件超时。
旧代码屏蔽TCS通知却等待其状态；新版按上游使能自有TCS完成门控，同时只读要求父GIC SPI37仍关闭。
不注册新IRQ、不改GIC或CPU IRQ状态，保留两条ACK、TCS ready和本次fresh事件要求，不把a3直接当成功。

```text
GMUM E=3 n=9 pg=162 cb=<bank> hw=162/162 sid=5 on=1
GMUV s=5/0 cx=<address>/<index> mx=<address>/<index> v=180/180 a=3 h=1/<IRQ> tcs=<0..2> rst=1
```

成功看s5/0、a3、h第一项1、第二项含所选TCS的bit及rst1。h为完成时记录的ready/IRQ，不是清理后的live值。
失败拍完整GMUV和TOUCH；s3/41表示GIC线未关闭，拒绝发请求，不能绕过此门控。
仍六行HUD；clear在TCS门控仍开启时验证，失败屏蔽自有门控，未知在途不清slot、不降票。
共享CX/MX默认档、互斥锁、触控协议和162页链不变；仍不升频/释放CM3/启动HFI，无GPU加速。
只换boot，无需重刷21H461根盘；正确Run36固件链、4GiB/1GiB RAM Data、208项var、cpus=1和物理盘写入关闭保持。

```sh
fastboot boot artifacts/current/run129/UniXNU-fairlady-run129-arc-completion-boot.img
```

[门控、GIC安全前置和回归](history/run129-arc-completion.md)。离线与电源阶段实机通过，无真实SEP/数据加密。

## Run128 地址/index及双命令完成位已实测，整体完成超时

17:17照片为s4/37/a3，整体完成未证实；以下保留原产物信息，当前测试使用Run133。

```text
artifacts/current/run128/UniXNU-fairlady-run128-arc-rails-boot.img
90,501,120 bytes
SHA256 12228ed52a4e2564e716e452c7b804f15ec0b15a925ae587aa307b5d804376b5
```

Run127已实机通过安全CX、真实AO推进和全162页/SID5/HFI准备。频率仍为XO路径。
本轮在完成这些前置之后，仅建立共享AP的cx.lvl/mx.lvl默认ARC请求：
按DT初始档0x180，在真实command DB AUX中找硬件index，不把384当作index或毫伏。
触控/GPU使用同一有界RSC锁，触控协议与引脚配置不变；仍不升频、不释放CM3或启动HFI。

```text
GMUM E=3 n=9 pg=162 cb=<bank> hw=162/162 sid=5 on=1
GMUV s=5/0 cx=<address>/<index> mx=<address>/<index> v=180/180 a=3 tcs=<0..2> rst=1
```

成功看s5/0、a3、rst1，v是common corner，不是电压毫伏；地址/index由实机数据库决定。
若失败拍完整GMUV和TOUCH行，不要把a3单独当成功。s4/37表示未取得全部fresh completion条件。
未知在途/超时不清除该slot、不降票，GPU停止推进；不触发sleep/wake或其他DRV。
仍六行HUD，旧GMUCX完成摘要让位于GMUV；只换boot，无需重刷根盘。
正确Run36固件链、21H461、4GiB RAM/1GiB RAM Data、208项var和cpus=1保持，物理盘写入仍关闭。

```sh
fastboot boot artifacts/current/run128/UniXNU-fairlady-run128-arc-rails-boot.img
```

[共享rail范围、ACK与后续频率工作](history/run128-arc-rails.md)。离线通过、实机待测，无真实SEP/数据加密。

## Run127 CX/timer/162页实机通过

15:14照片确认s4/0、t1、hz19200000和162/162，reset仍1；以下保留原产物，当前测试使用Run133。

```text
artifacts/current/run127/UniXNU-fairlady-run127-timer-readback-boot.img
90,501,120 bytes
SHA256 bed0425f66b4459b5d6a295c2650f8b13f1218f506b4be0d517cf11841d6e924
```

Run126实机触控已到T1/05、ATTN/r0/b1f；实际触点尚未证实。GPU的timer错误27来自读错接口：
厂商在GPU_CX_MISC words0x27880/1播种，但从GMUCX words0x1f840/1读取实时AO。
Run127仅改GMU相对读回偏移为0x47100/0x47104；播种仍0x67200/0x67204，不放宽推进检查，触控代码不变。

```text
GMUM E=3 n=9 pg=162 cb=<bank> hw=162/162 sid=5 on=1
GMUCX s=4/0 q=0/1 r=0/<reply> t=1 hz=<frequency> clk=<gmu>/<hub> reset=1
```

成功看s=4/0、t1/reset1与全162页；失败保留完整GMUCX行。触控若方便可轻点，实际触点看c/x/y，不只看b1f或n/f。
仍六行HUD，CM3保持复位，未启动固件/HFI或GPU加速。只换boot，无需重刷21H461根盘，
正确Run36固件链、4GiB RAM/1GiB RAM Data、208项var、cpus=1与物理盘写入关闭不变。

```sh
fastboot boot artifacts/current/run127/UniXNU-fairlady-run127-timer-readback-boot.img
```

[厂商读回依据及模型修正](history/run127-timer-readback.md)。离线通过、实机待测，无真实SEP/数据加密。

## Run126 触控初始化通过，timer读回接口错误

14:56照片已确认触控ATTN/r0/b1f，timer为s=3/27；以下保留原产物信息，当前测试使用Run133。

```text
artifacts/current/run126/UniXNU-fairlady-run126-counter-identity-boot.img
90,501,120 bytes
SHA256 c05142142a85fbfeb8f87cd7072064f4529dcd4842777a5828c311296ab52df3
```

Run125实机SCM查询/init9已成功，错误26并非已证明的硬件counter倒退：Mach-O把 `isb; mrs` 的分号之后
当作注释，实际对象没有MRS。Run126改用换行，并检查实际编译对象和正/负编译探针。
触控v1001/v0115不一致，实际GPIO身份未证实；本轮使用单事务两字节TYPE/SUBTYPE，要求连续两次一致，
最多四次；无效身份仍拒绝写入，不以重试绕过白名单/owner。

```text
GMUM E=3 n=9 pg=162 cb=<bank> hw=162/162 sid=5 on=1
GMUCX s=4/0 q=0/1 r=0/<reply> t=1 hz=<frequency> clk=<gmu>/<hub> reset=1
```

成功看s=4/0、t=1、reset1及全部162页。失败拍完整GMUCX和TOUCH行。
TOUCH应先越过AVDD；若仍失败，v保留最后成对身份/读回样本，r=fffffff5表示身份不稳定，ffffffed表示稳定但无效身份。
HUD仍六行，无新增刷屏。仍未设置GMU/HUB频率或corner/DDR带宽，不启动CM3/HFI，不启用GPU加速。
只换boot，无需重刷21H461根盘；正确Run36固件链、4GiB RAM/1GiB RAM Data、208项var和cpus=1不变。
物理盘写入仍关闭，无真实SEP或密码/数据加密；离线通过不代表实机成功。

```sh
fastboot boot artifacts/current/run126/UniXNU-fairlady-run126-counter-identity-boot.img
```

[根因、编译回归与验收](history/run126-counter-identity.md)。离线通过、实机待测。

## Run125 安全CX已实测，timer内联汇编失败

14:41照片确认query/init9成功，s=3/26由缺失MRS触发；触控v0115与前轮不一致，身份未证实。
原设计和产物信息保留如下，当前测试请使用Run129。

```text
artifacts/current/run125/UniXNU-fairlady-run125-gmu-cx-prereq-boot.img
90,501,120 bytes
SHA256 83469dba5a9522bef0602f915ddd8aadfb1b85e0c6aaab99bf4293a29e1bf2ba
```

Run124已实机通过全部162页、常驻SID5/context和HFI/log指针回读。本轮按15T厂商源码，
在上传固件前请求安全CX/TSENSE初始化（standard64 SCM，flags=9），校准并验证CX timer推进。
同时修复照片中的 `AVDD r=ffffffed v=1001`：GPIO subtype1/9使用旧式MODE_CTL布局，而非现代+0x44输出源。

```text
GMUM E=3 n=9 pg=162 cb=<bank> hw=162/162 sid=5 on=1
GMUCX s=4/0 q=0/1 r=0/<reply> t=1 hz=<frequency> clk=<gmu>/<hub> reset=1
```

成功看 `s=4/0 t=1 reset=1`；若失败请拍完整 `GMUCX FAIL`，并保留TOUCH行。
`irq`是SCM中断返回/恢复次数，不是CPU中断状态。TOUCH应越过AVDD，再观察真实触点c和x/y，不只看n/f。
HUD仍六行；完成的GMUH摘要让位给GMUCX，HFI准备失败时仍显示其原诊断。
尚未设置GMU/HUB频率或corner/DDR带宽投票，CM3继续复位，**不是GMU执行或GPU加速版本**。
只换boot，21H461根盘、正确Run36固件链、4GiB RAM/1GiB RAM Data、208项var及cpus=1不变。
物理盘写入仍关闭，无真实SEP或密码/数据加密保护；无需重刷根盘。

```sh
fastboot boot artifacts/current/run125/UniXNU-fairlady-run125-gmu-cx-prereq-boot.img
```

[源码依据、限制与验收](history/run125-gmu-cx-prereq.md)。离线通过、实机待测。

## Run124 Gen8 HFI/log准备（162页及指针回读实机通过）

```text
artifacts/current/run124/UniXNU-fairlady-run124-gmu-hfi-prepare-boot.img
90,497,024 bytes
SHA256 7fb4ff7eaccce1f23c4d07fa5fcbc405ba7b26824a333f698378a2cd92b2dbbc
```

Run123已实机通过 `hw=142/142 off=1`，固件DDR、native4K、QTB500及清理形成闭环。
本轮按15T匹配的Gen8源码，增加64KiB日志、16KiB HFI（三个活动队列、17个预留头、数据偏移848字节），
验证全162页后保留自有SID5/context，并在CM3复位时写入HFI/log指针并回读。
CM3仍为reset=1，没有执行固件、启动HFI或发送命令，不代表GPU加速。

```text
GMUM E=3 n=9 pg=162 cb=<bank> hw=162/162 sid=5 on=1
GMUH q=3 tbl=60014000 log=60004000 cfg=1 reset=1
```

成功是sid=5/on=1、全162页、cfg=1/reset=1；不要再等off=1，映射被刻意保留。
失败拍完整GMUM和GMUH两行。只换boot，无需重刷根盘，正确UEFI和显示/触控链不变。

```sh
fastboot boot artifacts/current/run124/UniXNU-fairlady-run124-gmu-hfi-prepare-boot.img
```

[上游来源、布局与验收](history/run124-gmu-hfi-prepare.md)。13:56照片已确认全部162页、SID5附着和cfg1/reset1；触控AVDD失败另由Run125修复。

## Run123 QTB500 PA字段解码（142页实机通过）

```text
artifacts/current/run123/UniXNU-fairlady-run123-gmu-qtb500-pa-boot.img
90,497,024 bytes
SHA256 6242806fa6b9dea8923123c22f6528e2d32636a704ff03da5d0262ead7cbee25
```

Run122已实机取得fence/DONE/非fault输出和清理通过。其软件比较遗漏上游FIELD_GET右移12位，模型也误用了未编码PA。
Run123修正这两处，不改真实页表、权限、IOVA或硬件访问序列。只更换boot，无需重刷21H461根盘。

```text
GMUM E=3 n=7 pg=142 cb=<bank> hw=142/142 off=1
```

若仍不符，拍完整 `GMUM PA ... va=... raw=... got=... want=... off=...`；其他错误拍完整GMUM行。
HUD仍六行，固件链与内存容量不变，尚未启动GMU或启用GPU加速。

```sh
fastboot boot artifacts/current/run123/UniXNU-fairlady-run123-gmu-qtb500-pa-boot.img
```

[字段语义与回归](history/run123-qtb500-pa.md)。实机142/142页匹配、完整清理通过。

## Run122 QTB500专用ECATS（接口实机通过，PA比较失败）

```text
artifacts/current/run122/UniXNU-fairlady-run122-gmu-qtb500-boot.img
90,497,024 bytes
SHA256 cd4fc09a878da0430ed61cd9b7641a9d8990d1e90efd1ff932f2e46db31afa6a
```

Run121 实机已选中 bank20，context 配置/使能/清理均通过；失败来自错误的旧 ARM TBU 预检。
本板是 `qcom,qtb500`，Run122 按匹配厂商源码切换到 0x410..0x458 的64位fence/ECATS接口，
不再访问旧 ARM TBU 0x0..0x30。保留 bank/SID5 保护、142页逐页比较与完整清理，仍不启动 GMU。

```text
GPU A840 gmu-qtb500 fw=4/4
GMUM E=3 n=7 pg=142 cb=<bank> hw=142/142 off=1
```

失败请拍完整 GMUM 行；f=请求/应答、t=触发值、st=状态、p=输出，都是清理前现场，off为清理结果。
HUD仍六行，只换boot，无需重刷21H461根盘。

```sh
fastboot boot artifacts/current/run122/UniXNU-fairlady-run122-gmu-qtb500-boot.img
```

[来源、寄存器与验收](history/run122-gmu-qtb500.md)。实机DONE/非fault输出及清理通过，PA比较漏移位。

## Run121 SCTLR.M 筛选与 clear-first（context 实机通过）

```text
artifacts/current/run121/UniXNU-fairlady-run121-gmu-context-boot.img
90,497,024 bytes
SHA256 94b88b6b002056d45047aaffecbc0e18bf2f0dae599ecf99c4f5c214ac9de792
```

Run120 实机停在 `s=4/3 cb=ffffffff`，尚未进入 ECATS。
Run121 按上游 SCTLR.M 判断停用状态，保留“无有效翻译路由”条件，编程前显式清零并回读。
不抢占启用/已路由 bank、不重置 SMMU；原 ECATS 与完整清理、六行 HUD 均保留。

```text
GMUM E=2 n=7 pg=142 cb=<bank> hw=142/142 off=1
```

若仍筛选失败，拍完整 `GMUM CB s=4/3 sc=... scan=检查数/已路由数/已启用数 ctl=...`。
其他错误拍完整 `GMUM FAIL` 行，细节17表示编程前清零回读失败。
根盘仍是 Run92 的 21H461，只替换 boot；未启动 GMU、未启用 GPU 加速。

```sh
fastboot boot artifacts/current/run121/UniXNU-fairlady-run121-gmu-context-boot.img
```

[上游依据、源码修正与验收](history/run121-gmu-context.md)。实机bank20配置/清理通过，旧ARM TBU预检14，未执行转换。

## Run120 Qcom TBU ECATS（实机停在 bank 筛选）

```text
artifacts/current/run120/UniXNU-fairlady-run120-gmu-ecats-boot.img
90,497,024 bytes
SHA256 0375836c9210e056491642d1d6fe89e6a19ff73445aef9ab882587e8034a1d52
```

Run119 的 `s=4/1 id=4c017e18/40000015/5511 cl=1` 确认 SMMU 可读、4K 可用，
但 ID0.ATOSNS=1，标准 ATS1PR 不可用，停点早于 context 编程。
Run120 按上游 Qcom debug 驱动接入 GPU TBU 的 ECATS，测试期间临时连接精确 SID5 路由，
逐页核对 142 页，结束后恢复原路由/TBU并关闭 context。HUD 保持六行。

```text
GMUM E=2 n=7 pg=142 cb=<bank> hw=142/142 off=1
```

若失败，拍完整 `GMUM FAIL s=... sc=... cb=... e=... st=... p=... off=...` 行。
SID5 的常驻 DMA 路由与 GMU 启动尚未接入；配套 21H461 根盘不变，本轮只更换 boot。

```sh
fastboot boot artifacts/current/run120/UniXNU-fairlady-run120-gmu-ecats-boot.img
```

[上游依据、错误码与验收](history/run120-gmu-ecats.md)。实机 s=4/3，未编程 context 或执行 ECATS。

## Run119 GMU DDR 与通用 ATS 测试（实机停在能力检查）

```text
artifacts/current/run119/UniXNU-fairlady-run119-gmu-ddr-test-boot.img
90,492,928 bytes
SHA256 86376d71a2665225ec59306433fd191a5bd0c4a91839a4262fef17d4014dc753
```

Run118 已实机确认 `GMUL it=127 dt=16 sk=1 m=3 v=50030030 p=50000124 h=20070001`。
Run119 分配并填充固件要求的 7 段 DDR（142 个 4K 页、568 KiB），使用上游
ArmSmmu4K 构建页表，选取 GPU 专用 SMMU 的空闲 bank 逐页核对硬件 ATS/PAR，
随后关闭测试 bank。SID 5 的 DMA 路由与 GMU 执行仍待接入。

HUD 保持六行，重点看原 GPUP 位置：

```text
GMUM n=7 pg=142 cp=113288 cb=<bank> at=142/142 off=1
```

成功时第三行是 `GPU A840 gmu-ddr fw=4/4`。若为 `GMUM FAIL`，记录完整该行；
`s=阶段/细节`、`id=`、`cl=`、`at=`、`off=` 可直接定位停止点。
配套根盘仍为 `artifacts/current/run92/unixnu-root-21H461.img`；本轮仅更换 boot。

```sh
fastboot boot artifacts/current/run119/UniXNU-fairlady-run119-gmu-ddr-test-boot.img
```

[源码、测试与边界](history/run119-gmu-ddr.md)。实机 SMMU 可读，ATOSNS=1 拒绝通用 ATS，未编程 context。

## Run118 GMU ITCM/DTCM 上传（实机已确认）

```text
artifacts/current/run118/UniXNU-fairlady-run118-gmu-tcm-boot.img
90,488,832 bytes
SHA256 c80922208aa8271edb01ac93c31c7fac6a00e0f0d167930e52834b1bd4e639d0
```

Run117 已在实机确认 GPU 供电链全绿：

```text
GPUP g=1 m=1 x=1 h=1 n=1 gm=88000003 a=8000000 cx=fa22f800 hw=82000202
```

`gm` 的 bit0 已置位（GCC memnoc 由 bootloader 打开）、`a` 的 bit31 为 0（AHB 在跑）、
`hw` 的 bit31 为 1（CX GDSC 保持上电）。Run118 在此基础上按厂商
`gen8_gmu_load_fw()` 的语义，把 `gen80200_gmu.bin` 中落在 ITCM
（`0..0x4000` → `GEN8_GMU_CM3_ITCM_START=0x1b400`）与 DTCM
（`0x10004000..0x10008000` → `0x1c400`）的块按字写进 GMU：127 个 ITCM 字、
16 个 DTCM 字，`0x4000` 起始的 113288 字节 DDR 块本轮只统计跳过。
写完从 `DTCM+0xff8..0xffc` 回读 core/core_dev/pwr/pwr_dev/hfi，
真实镜像在 `0xff8` 放 `0x50030030`，回读一致才说明写路径生效。
**不释放 CM3 复位、不发 HFI、不调用 `gmu_device_start`、不碰 GX 引擎寄存器。**

HUD 现在 6 行（仍只占屏幕顶部）：

```text
GMUL it=127 dt=16 sk=1 m=3 v=50030030 p=50000124 h=20070001
GMUL FAIL r=... b=... a=... s=... it=... dt=... v=...
```

`it/dt` 实际写入字数、`sk` 跳过的 DDR 块、`m` 回读匹配位（bit0 ITCM、bit1 版本）、
`v/p/h` 分别是 core/pwr/hfi 版本。

```sh
fastboot boot artifacts/current/run118/UniXNU-fairlady-run118-gmu-tcm-boot.img
```

**无需重刷unixnu**。离线通过、实机待测；[源码、模型与边界](history/run118-gmu-tcm.md)。

## Run117 GPU 供电链实机确认（上一版）


```text
artifacts/current/run117/UniXNU-fairlady-run117-gpu-gcc-read-boot.img
90,488,832 bytes
SHA256 7d666af5be19de617a793b207ef88f5f362be22424aa7b086a097f33e7f5786a
```

Run116 的 data abort 是地址算错：GCC memnoc 的页基址被手写成 `0x081000`，正确值是
`0x100000 + 0x71000 = 0x171000`（照片里 `FAR=...756010` 的页内偏移 `0x10` 正好对上）。
Run117 改为从 DTB 常量推导页与偏移并用 `static_assert` 固定，同时把 GCC memnoc 降为
**只读采样**（HUD `gm=`），先确认数值再写使能。三个轮询分支必须全部成功，
AHB 仍按 `BRANCH_HALT_DELAY` 只写使能 + 10µs。HUD 第五行
`GPUP g= m= x= h= n= gm= a= cx= hw=`。

```sh
fastboot boot artifacts/current/run117/UniXNU-fairlady-run117-gpu-gcc-read-boot.img
```

**无需重刷unixnu**。`g=1 m=1 x=1 h=1` 为时钟就绪；`gm=` 是 GCC 寄存器原值，`n=1/0` 表示
该地址确实是 CC 寄存器，`n=2/4` 表示地址或窗口不对（本版不会写它，因此不会 panic）。
实机全绿（`patches/run117/hardware-20261031-2253.json`）；[源码、模型与边界](history/run117-gpu-gcc-address.md)。

## Run116 GPU 分支时钟按上游语义重做（上一版）

```text
artifacts/current/run116/UniXNU-fairlady-run116-gpu-clocks-boot.img
90,488,832 bytes
SHA256 1ede424dda10cf95549bf9d0451d51b33b36de652b9e3ffe045171bb6d6c0d7e
```

Run115 实机把 CX GDSC 上电成功（`gd=1`、`hw=82000202` 的 bit31 置位），`CX_GMU`/`CXO` 也使能，
但 `f=12` 是判据错误：`gpu_cc_ahb_clk` 是 `BRANCH_HALT_DELAY`，上游写明“没有 halt 位可查，
只延时 10 µs”。Run116 改为 `CBCR_CLK_OFF=BIT(31)`/`CBCR_CLOCK_ENABLE=BIT(0)` 的正确判据、
使能写改成读-改-写，并补上厂商时钟表第五项 GCC `gcc_gpu_memnoc_gfx`(0x71010)。
HUD 第五行为 `GPUP g= m= x= h= n= a= rg= rh= cx= hw=`，失败行为 `GPUP FAIL r= f= ...`。

```sh
fastboot boot artifacts/current/run116/UniXNU-fairlady-run116-gpu-clocks-boot.img
```

**无需重刷unixnu**。`g/m/x/h/n` 全 1 即时钟就绪；`n=2` 表示 GCC 窗口没映射（软失败）；
`a` 是 AHB 原始回读，bit31 仍置位说明 AHB 真停；`rg/rh` 是 GMU/HUB 时钟源寄存器。
离线通过、实机待测；[源码、模型与边界](history/run116-gpu-clocks.md)。

## Run115 GPU CX 域受控上电（上一版）

```text
artifacts/current/run115/UniXNU-fairlady-run115-gpu-power-boot.img
90,488,832 bytes
SHA256 78edbf3d436f3f7c62e8b721855eed2e8dabfab3e1a5150539107916e5a1c2ac
```

Run114 实机已确认四项固件嵌入（`fw=4/4`）、GPUCC 可读，且 `cx=0222f801` 的等待字段
与上游 kaanapali/glymur 完全一致。Run115 据此执行第 2 步：清零 CX GDSCR 的
`SW_COLLAPSE` 并轮询 `GDS_HW_CTRL` bit31，成功后再打开 `CX_GMU/CXO/AHB/HUB_CX_INT`
四个分支，失败立即回滚塌陷且不再开时钟。HUD 第五行变为
`GPUP gd= m= x= a= h= cx= hw=`。不上传固件、不启动 GMU、不发 HFI、不碰引擎窗口。

```sh
fastboot boot artifacts/current/run115/UniXNU-fairlady-run115-gpu-power-boot.img
```

**无需重刷unixnu**。看第五行：`gd=1 m=1 x=1 a=1 h=1` 且 `hw` 出现 bit31 即上电成功；
`GPUP FAIL ... f=` 指出失败点（1=GDSC，10..13=四个分支）。离线通过、实机待测；
[源码、模型与边界](history/run115-gpu-power.md)。

## Run114 GPUCC 只读探针 + UFS 首错保留（上一版）

```text
artifacts/current/run114/UniXNU-fairlady-run114-gpucc-probe-boot.img
90,484,736 bytes
SHA256 d0e2d38f4255faff5fb6adebf4cd1b011e3d70287823611e60f3418e3b3a34c6
```

Run113 已在实机确认 panic 报告完整渲染，渲染问题关闭。Run114 同时推进两条线：
UFS 诊断新增 `first=<首错>/<ocs>` 与 `end=Timeout|Fatal|Completed`，`!gHost.ready`
改返回 `kIOReturnNotReady`，并重新编译原生 UFS，使超时后的参数拒绝不再覆盖真正的首错；
GPU 线嵌入四项 `gen80200` 固件（`fw=` 应为 `4/4`），并在固件预检通过后对
GPUCC `0x3d90000` 窗口做一次只读扫描，HUD 变五行并新增 `GPUC cx= hw= gx= ahb= n=/at`。
不写 GPUCC、不碰 GPU 引擎窗口、不上传固件、不给 GMU 上电、不加速。

```sh
fastboot boot artifacts/current/run114/UniXNU-fairlady-run114-gpucc-probe-boot.img
```

**无需重刷unixnu**。重点看五行 HUD 最后一行是否出现 `GPUC`，`fw=4/4` 是否成立，
以及 `n`/`at` 给出的候选偏移；若再次 panic，记录诊断首行是否显示 `first=... end=Timeout`。
离线通过、实机待测；[源码、模型与边界](history/run114-gpu-bringup-plan.md)。

## Run113 panic 先捕获再重绘（上一版）

```text
artifacts/current/run113/UniXNU-fairlady-run113-panic-repaint-boot.img
90,333,184 bytes
SHA256 1d51b0a6434a43fc21c7cb7b24414b581ff06a5fde25425c0b7862fefbfb4e9b
```

Run111 的 panic 只画出三色条与半个标题。本版把 panic 文本先写入静态缓冲再绘制，
格式化前先画一次原始原因，生成完毕整屏重绘并在 halt 循环每秒重绘；三色条内新增
12 格重绘进度与最右完成块，报告新增 `fb=VA/PA WxH s Pitch`。这是可观测性修复，
不是已确认的 panic 根因修复。四行 HUD、触控 `c/x/y`、GPU `need-fw` 与根盘不变。

```sh
fastboot boot artifacts/current/run113/UniXNU-fairlady-run113-panic-repaint-boot.img
```

**无需重刷unixnu**。正常启动看 TOUCH 的 `c/x/y` 与 `e` 增长后是否恢复；若 panic，
等 10 秒以上再拍照，看标题/caller/`fb=`/`FORMAT`/`MESSAGE` 是否齐全、条带点亮几格、
最右白块是否出现。离线通过、实机待测；
[源码、模型与边界](history/run113-panic-repaint.md)。

## Run112 触点计数与 GPU 固件接入位（上一版）

```text
artifacts/current/run112/UniXNU-fairlady-run112-touch-contact-gpu-fw-boot.img
90,333,184 bytes
SHA256 fd98e537395682f0de8badd9d717675aea0e674a7203f2e04231dbed85b1cc26
```

Run111 实测 `n=f=161 b=1f e=7`，坏包后仍继续解码；本版把 TOUCH 行扩为
`n/f/c/b/e/x/y`，用 `c` 与坐标区分真实触点与空帧。GPU 预检增加固件接入位：
`out/inputs/gpu-firmware/21H461/` 四件齐全时才嵌入并显示 `need-power fw=4/4`，
本轮无固件仍为 `need-fw fw=0/4`；始终无 MMIO/上传/上电/加速。四行 HUD、固件与根盘不变。

```sh
fastboot boot artifacts/current/run112/UniXNU-fairlady-run112-touch-contact-gpu-fw-boot.img
```

**无需重刷unixnu**。按下并滑动，先确认 `c/x/y` 增长，再看 `e` 增长后能否持续；
显示结论至少等到数分钟、`copy` 非 0 后再判断。离线通过、实机待测；
[源码、模型与边界](history/run112-touch-contact.md)。

## Run111 触控阶段与 A8xx 预检（上一版）

```text
artifacts/current/run111/UniXNU-fairlady-run111-gpu-preflight-boot.img
90,333,184 bytes
SHA256 4e416e17e847e2c831fae0e97a517c35aa83b11af0407d51af0c015c57b8091d
```

触控增加 provider/meta/allocate/init/attach/start 与 wait-data/wait-keys 阶段显示，
遇 inactive IOHIDEventDriver 释放重绑；-74 恢复仅限 `stage=="corrupt"`。
GPU 首次在真实内核编译 A8xx 四组件并做只读板级/固件清单预检，RUN 行追加
`GPU A840 need-fw fw=0/4`（镜像未含 gen80200 固件，预期值）；无 MMIO、无固件上传、
无 GMU 上电、无加速。仍是四行 HUD，正确固件、根盘与内存参数不变。

```sh
fastboot boot artifacts/current/run111/UniXNU-fairlady-run111-gpu-preflight-boot.img
```

**无需重刷unixnu**。看TOUCH行的phase判断启动卡点，轻点几次看n/f/b/e；
GPU行本版预期`need-fw`，不是新panic。离线通过、实机待测；[源码、模型与边界](history/run111-gpu-preflight.md)。

## Run110 触控损坏包限速恢复（上一版）

```text
artifacts/current/run110/UniXNU-fairlady-run110-touch-start-boot.img
90,329,088 bytes
SHA256 4eeb97860c6a5688afa5fc6de83d743cc7cf9335dab8c1b524b2fa95a4476e76
```

修正Run109三次损坏后永久停timer；仅v1损坏包按8/16/32/64/128/250ms限速继续，有效帧恢复8ms。
仍真实显示recover/-74/e，其他致命错误仍停止，不宣称损坏包根因已消除。
四行HUD增加SB退出st/ns/c而不增行；正确固件、按键/显示/keystore、根盘与参数完全不变，GPU不接入。

```sh
fastboot boot artifacts/current/run110/UniXNU-fairlady-run110-touch-start-boot.img
```

**无需重刷unixnu**。轻点/滑动一阵，看recover/e增长后f/n和实际UI是否能恢复；若持续失败，拍完整四行及SB退出字段即可。
无需再补拍Run109或强制复现panic。离线通过、实机待测；[源码、模型与边界](history/run110-touch-recovery.md)。

## Run109 单点实测对照，后续损坏包停轮询

```text
artifacts/current/run109/UniXNU-fairlady-run109-touch-start-boot.img
90,329,088 bytes
SHA256 5a5886575a2a3aa606391c49b19365f431ca8be63f860e89490e2f9491317932
```

修复v1续读固定+7、不按CRC/extra RC协商的源码缺陷；连续三次损坏停止，不吞其他致命错误。
仅持有触点才释放，增加f/n/e区分解码帧/成功报告/累计损坏；panic先绘caller/原始FORMAT再格式化MESSAGE。
不是已确认panic根因修复；GPI/GPU仍未实现，整个按键/显示/keystore归档和启动参数保持。
正确Run36固件、4 GiB/1 GiB、init208与同一21H461根盘不变，**无需重刷unixnu**。

```sh
fastboot boot artifacts/current/run109/UniXNU-fairlady-run109-touch-start-boot.img
```

确认RUN109/init208，轻点/上滑看完整TOUCH行的f/n/v/e及真实UI反应；n或f非零均不单独证明触控可用。
若再次自然panic，优先拍caller、FORMAT和MESSAGE，无需强制复现。离线通过、实机待测；
[字段、上游依据与边界](history/run109-touch-protocol-panic.md)。换回Run107可撤销触控启用，根盘不改。

后续实测已确认真实单点，之后两图f/n=2736、e=41不变，显示copy/retire仍增加；用户确认触摸也不再增长。
持续触控未通过，符合三次损坏停timer路径；当前测试入口用Run110，原发布物和快照不覆盖。

## Run108 触控实测前驱，运行轮询损坏包

```text
artifacts/current/run108/UniXNU-fairlady-run108-touch-start-boot.img
90,329,088 bytes
SHA256 286df607d96ee171bd8ebb228bf168f23daa657a31caeb36dff0963a9ced6841
```

按15T实际接线接入触控初始化和原生触点报告；VDDI为L4B_E0/1.8V，AVDD为SID3 PMH0110_D GPIO9。
SE DMA为试验路径，尚无GPI/边缘事件/睡眠唤醒。GPU确认为A840v2，不强行启用A740，本轮仍是CPU显示。
按键/显示/keystore归档、init208、正确Run36固件、4 GiB/1 GiB及同一21H461根盘保持，**无需重刷unixnu**。

```sh
fastboot boot artifacts/current/run108/UniXNU-fairlady-run108-touch-start-boot.img
```

确认RUN108、init208；尝试轻点和上滑，拍完整四行HUD，重点TOUCH阶段、r/v/n/b/h。
b=1f只表示触屏身份/绑定属性齐全，n只表示内核接受报告，必须有实际界面响应才算触控可用。
若停在SMMU/供电/协议阶段，直接保留完整行，不必长时间盲等；电源页仅尝试取消，不实际关机。
发布时离线通过；随后实测`reply r=-5/v=fe/n=1/b=1f`，有效触点未证明，n1可能来自错误空释放。
用户另报底部`panic **`后冻屏，正文未捕获。当前测试用Run109；[实机补记、GPU固件输入及限制](history/run108-touch-start.md)。
原发布物不覆盖；换回Run107可撤销触控启用，根盘不改。

## Run107 按键实测对照，原生HID与15T实体键

```text
artifacts/current/run107/UniXNU-fairlady-run107-hid-buttons-boot.img
90,312,704 bytes
SHA256 b2087ab929bcb078146dd19132406941dec4f346d6e14192eaa77fc779bd0c78
```

Run106用户反馈Hello但没有输入响应、动画卡。本轮补齐原版HID/事件驱动、加入15T SPMI v8实体键，
停用旧等待栈/lsd空间采样；KEYS替代SW5，仍四行HUD。触控/GPU未启用，不保证动画流畅。
正确Run36固件、init208、RAM keystore、4 GiB/1 GiB及同一21H461根盘不变，**无需重刷unixnu**。

```sh
fastboot boot artifacts/current/run107/UniXNU-fairlady-run107-hid-buttons-boot.img
```

先看RUN107/init208与完整KEYS；只短按电源/音量，记录是否真实亮灭屏/出现音量UI，拍完整四行HUD。
s5表示timer运行，b1表示找到下游事件驱动，n表示成功报告数；初始全释放报告可使n=1，均不能单独证明UI响应。
触控尚未启用，上滑无响应不代表本轮实体键失败。[字段、来源与验收](history/run107-hid-buttons.md)。
实机补记：s5/r0、p/g489/529、v1001、n3/b1；用户确认Hello后n仍增长，并能触发部分关机页。
不再按“所有按键无效”定位硬件接线；音量UI/关机页完整呈现仍未知，下一主线是触控，原发布物不变。
回到Run106 boot并重启可撤销本轮输入驱动，无需改根盘。

## Run106 Hello反馈对照，上游RAM状态适配与4行HUD

```text
artifacts/current/run106/UniXNU-fairlady-run106-ram-keystore-boot.img
90,173,440 bytes
SHA256 a1efb74ad3a8256bfa87563dc83a0a54b43c9b3acd4fd834173d83a1b1e376cd
```

Run105用户反馈画面持续显示；本轮保留防熄屏，补齐上游严格受限的无SEP RAM状态接口，
不提供真实密钥/密码能力，不加入Setup标记。14行旧诊断缩为4行，异常/panic保持。
同一208项var、显示archive、正确Run36固件、UUID输入和4 GiB/1 GiB均不变，**无需重刷unixnu**。

```sh
fastboot boot artifacts/current/run106/UniXNU-fairlady-run106-ram-keystore-boot.img
```

先看RUN106、4096/4096M、DATA4/0、init208；关注密码页是否改变，以及完整AKS行。
AKS的on是服务发布状态，q7/17/35非零只证明查询发生，last/rc需一起记录；未实现selector仍真实报错。
约90秒后画面无变化时拍一张完整屏幕即可，不再录分页栈。发布时离线通过、实机待测。
后续用户已反馈Hello，但输入似乎无响应、动画卡；仅文本证据，不代表Setup或解锁验收，下一测试为Run107。
见[来源与验收](history/run106-ram-keystore.md)。换回Run105重启即可撤销本轮RAM适配。

## Run105 持续显示对照，上游防闲置熄屏偏好

```text
artifacts/current/run105/UniXNU-fairlady-run105-idle-display-boot.img
90,169,344 bytes
SHA256 ae6b8ee70a16e03140c8f61844b8ca5eac76bfad6036c07abb684df43bbdbf00
```

Run104视频已确认非空白锁屏，之后成功blank并填黑；why5是接受原因，不是错误。
Run105仅在原207项RAM初始化后追加mobile:mobile、0600的SpringBoard偏好文件：
SBDisableAutoDim、SBDontDimOrLockOnAC、SBDisableIdleSleep均为true。闲置熄屏是待验证假设。
不修改合法blank/解锁或导入Setup标记。正确Run36固件、整个显示archive、14行HUD、
两项服务隔离、UUID修复、4 GiB/1 GiB及同一21H461根盘不变，**无需重刷unixnu**。

```sh
fastboot boot artifacts/current/run105/UniXNU-fairlady-run105-idle-display-boot.img
```

先看RUN105、4096/4096M、Data s4/e0/init208/W=OFF。
锁屏出现后至少观察60秒；若再次只剩HUD，拍完整SW5、copy/retire/sample及异常行即可。
约90秒仍无图像时录一分钟完整HUD，不再补拍Run104或盲等十几分钟。
离线验收和Run104旧成品回归通过；用户已反馈画面持续显示，但无时长或持续刷新证据，不保证Hello。
见[来源与验收](history/run105-idle-display.md)；换回Run104重启即可撤销本轮RAM偏好。

## Run104 首帧实测组合，后续成功blank、持续显示未通过

```text
artifacts/current/run104/UniXNU-fairlady-run104-service-isolation-boot.img
90,169,344 bytes
SHA256 28e79243ac914a7dba5ea7a98c6b32d9713c8810fff2565c317199f70606c39f
```

按同版Sheng/13T记录，仅对identityservicesd/locationd做临时launchd隔离，带空disabled.migrated。
原205项var内容保持，增加两项文件；整个显示archive和SW5/三角色探针与Run103相同，不导入用户态指令fixup或整套lite策略。
正确Run36固件、UUID修复、4 GiB/1 GiB和同一21H461根盘均不变，**无需重刷unixnu**。

```sh
fastboot boot artifacts/current/run104/UniXNU-fairlady-run104-service-isolation-boot.img
```

确认RUN104、4096/4096M、Data s4/e0/init207/W=OFF，关注SW5与copy/retire是否开始变化，以及SB/CH/LA等待栈。
约90秒仍无图像时录一分钟完整HUD；出现画面/EXIT/panic优先记录全屏。无需长时间等读秒。
本轮是最小隔离实验，不承诺Hello；[来源与验收](history/run104-service-isolation.md)。换回Run103重启即可撤销RAM隔离。

10月31日视频已拍到Enter Passcode系统画面；13:49视频进一步拍到成功blank：
SW5=7/7/7/7、rc0/0、V7/7、why5，copy/retire=7/7，B:0/n7。
这不是复制错误；上层请求blank的原因尚未确证，下一测试为Run105，无需再补拍Run104。
首个非空白系统画面已确认，不等于稳定锁屏、Hello、解锁或触控；原发布镜像保留不变。

## Run103 上轮已实测，SwapEnd仍未记录、无首帧

```text
artifacts/current/run103/UniXNU-fairlady-run103-reply-swap-boot.img
90,169,344 bytes
SHA256 095f99034b432d688b91e06ce28ae6871ce6ad8963fdf5a85301ae992ff34d7b
```

本轮复用内核special-reply关联改进e5盲区，同时核对原生17呈现：第二行改为SW5阶段计数。
正确Run36固件、UUID修复、4 GiB/1 GiB和同一21H461根盘均不变，**无需重刷unixnu**。

```sh
fastboot boot artifacts/current/run103/UniXNU-fairlady-run103-reply-swap-boot.img
```

19:21视频已有两组完整主栈：SB等Chrono订阅并取得chronod/e8，CH等ActivityKit、LA等CoreDuetContext，
CH/LA仍未取得普通接收PID。SW5四阶段/验证与copy/retire/sample均0；不能据此认定显示锁内卡死。
字段与证据见[Run103记录](history/run103-reply-swap.md#实机补记2026-10-30-1921视频)。无需补拍；后继见当前Run104。

## Run102 上轮实测，接收阶段查询受限、仍无首帧

```text
artifacts/current/run102/UniXNU-fairlady-run102-mach-peers-boot.img
90,169,344 bytes
SHA256 783be3b82d8ff2f0afdbd307f723fa511c58d2f4d7db108233626a10b1377ade
```

Run101已采到MCProfileConnection/ActivityKit/CoreDuetContext同步等待，但实际接收者仍未知。
本轮在相同SB/CH/LA行显示to=PID/名称及状态，保留正确固件、UUID修复和4 GiB/1 GiB，同一21H461根盘**无需重刷unixnu**。

```sh
fastboot boot artifacts/current/run102/UniXNU-fairlady-run102-mach-peers-boot.img
```

ADB拉取的17:08视频已取得两组完整SB/CH/LA栈：SB等Chrono订阅，CH等ActivityKit，LA等CoreDuetContext。
早期有launchd/e0，后期以e5接收阶段候选为主，未可靠取得完整发送链；不能由-1判断服务不存在。
见[Run102实机记录](history/run102-mach-peers.md)，无需补拍本轮，下一步应改进发送时的目标关联。

## Run101 上轮实测，三组同步等待、仍无首帧

```text
artifacts/current/run101/UniXNU-fairlady-run101-chrono-chain-boot.img
90,165,248 bytes
SHA256 1d5958ceea95c171903701e011ff808bf32af7c12d48ae8284ee88463cb2a649
```

Run100两组SB主栈均在ChronoServices订阅同步等待，BB/LS主线程在RunLoop但仍无首帧。
本轮采SB/chronod/liveactivitiesd，保留UUID输入、正确Run36固件及4 GiB/1 GiB，同一21H461根盘**无需重刷unixnu**。

```sh
fastboot boot artifacts/current/run101/UniXNU-fairlady-run101-chrono-chain-boot.img
```

16:34视频已有两组完整三角色栈：SB等MC checkIn，CH等ActivityKit/BSXPC，LA等CoreDuetContext。
不由框架名断言实际daemon或死锁链，见[Run101记录](history/run101-chrono-chain.md)；无需继续补拍。

## Run100 上轮实测，SB等待ChronoServices、仍无首帧

```text
artifacts/current/run100/UniXNU-fairlady-run100-post-uuid-ui-boot.img
90,165,248 bytes
SHA256 66e474e3f243dda9c8085b98ed6c9a830a07f82a4d8d07bf739e8e602be633b3
```

Run99实测CD/PD主线程已越过旧等待点；Run100已取得SB两组ChronoServices等待，BB/LS主线程RunLoop，仍无首帧。
正确固件、4 GiB/1 GiB和同一21H461根盘不变，**无需重刷unixnu**。

```sh
fastboot boot artifacts/current/run100/UniXNU-fairlady-run100-post-uuid-ui-boot.img
```

15:59视频已有两组完整SB栈，无需继续补拍；见[Run100记录](history/run100-post-uuid-ui.md)。

## Run99 上轮实测，越过CD/PD旧等待、仍无首帧

```text
artifacts/current/run99/UniXNU-fairlady-run99-platform-uuid-boot.img
90,165,248 bytes
SHA256 8397792091a2b9669925be5a608035af6f8fee206aea2b1f78d70da34c148426
```

Run98确认configd持续gethostuuid，实际ADT缺chip-id/unique-chip-id。本轮源码补齐原生UUID输入，
不替换系统调用、不声称首帧已修好；正确固件、4 GiB/1 GiB、同一21H461根盘不变，**无需重刷unixnu**。

```sh
fastboot boot artifacts/current/run99/UniXNU-fairlady-run99-platform-uuid-boot.img
```

确认RUN99与4096/4096M。约90秒后录一分钟完整HUD：CD主线程是否仍t=142、PD/NE栈是否变化，
以及copy/retire/sample；出现panic或图像变化优先拍全屏。见[Run99记录](history/run99-platform-uuid.md)。

## Run98 上轮实测，configd等待gethostuuid、仍无首帧

```text
artifacts/current/run98/UniXNU-fairlady-run98-network-chain-boot.img
90,165,248 bytes
SHA256 de2af16f6f307a0c770dc5f9686dbe8b968cbab408fa799d302f67114c113262
```

Run97视频中profiled两组主栈均在NEHelper同步等待，SB仍等checkIn；尚未证明nehelper→configd。
本轮改查PD/NE/CD，不宣称修复首帧。保持正确固件、4 GiB/1 GiB及同一21H461根盘，**无需重刷unixnu**。

```sh
fastboot boot artifacts/current/run98/UniXNU-fairlady-run98-network-chain-boot.img
```

确认RUN98和4096/4096M，约90秒后录约一分钟完整HUD，重点PD/NE/CD三组。
同角色/PID/g的b0/4/8/12才能拼栈；异常或copy变化优先拍全屏，无需再补拍Run97。
见[Run98记录](history/run98-network-chain.md)。

## Run97 上轮实测，profiled等待NEHelper、仍无首帧

```text
artifacts/current/run97/UniXNU-fairlady-run97-profiled-wait-boot.img
90,165,248 bytes
SHA256 864f1c6950f571631e4e1cf16cc42ca6688807071369edb092a293393d04d2af
```

保留4 GiB/1 GiB和正确固件链，同一21H461根盘**无需重刷unixnu**。本轮定位profiled服务端，
不宣称修好首帧。Run96视频中BB已越过早期Metal初始化，SB后期等MCProfileConnection checkIn。

```sh
fastboot boot artifacts/current/run97/UniXNU-fairlady-run97-profiled-wait-boot.img
```

确认RUN97、4096/4096M；运行约90秒后录约一分钟完整HUD，重点SB/PD/CF三组。
CF的u=0与501按组交替，同角色同uid同g才拼b0/4/8/12；异常或copy变化优先拍全屏。
字段、视频分析和上游核对见[Run97记录](history/run97-profiled-wait.md)。

## Run96 上轮实测，显示阶段变化、仍无首帧

```text
artifacts/current/run96/UniXNU-fairlady-run96-display-chain-boot.img
90,165,248 bytes
SHA256 743450fb9a39375db51435bd4abe092c6ff0144268b257e630ea73ca212811dc
```

保留4 GiB/1 GiB与同一21H461根盘；**无需重刷unixnu**，正确UEFI/BootShim/DTB不变。
这是定位版，不宣称首帧修复；HUD仍14行，改为SB/BB/RB主线程及worker的同代分页等待栈。

```sh
fastboot boot artifacts/current/run96/UniXNU-fairlady-run96-display-chain-boot.img
```

确认 `RUN96 / 21H461`、`RAM=4096/4096M`；三组出现后录30–40秒完整HUD即可。
关注同角色同 `g` 的b0/4/8/12，不拼不同代；若约两分钟仍absent或出现EXIT/panic/copy变化，
拍完整屏幕，无需再盲等十几分钟。字段与验收见[Run96记录](history/run96-display-chain.md)。

## Run95 上轮实测，扩容成功、仍无首帧

```text
artifacts/current/run95/UniXNU-fairlady-run95-expanded-memory-boot.img
90,169,344 bytes
SHA256 a4a35c39232e70f17ac62db6ed6e2c5c7b45469e4d3f4cb1ee19022f0956bcfa
```

请求4 GiB真实owned RAM，Data扩为1 GiB稀疏RAM盘；保留Run94诊断。仍用下列同一21H461根盘，
**已安装时无需重刷unixnu**。正确UEFI/BootShim/DTB、trust、身份、参数和物理写入关闭状态均不变。

```sh
fastboot boot artifacts/current/run95/UniXNU-fairlady-run95-expanded-memory-boot.img
```

先确认 `RUN95 / 21H461`、`RAM=4096/4096M`，再看Data初始化和 `VAR` 容量约 `1048576K`。
Data按需消耗这4 GiB中的RAM，不是额外增加1 GiB；重启仍丢失。若UEFI报 `NO WINDOW`，
拍完整错误即可，离线测试不能保证手机当前有连续4 GiB空闲窗口。
扩容确认后再分析 `IOERR`、`FSage/ACT age` 和copy/retire/sample；见[Run95记录](history/run95-expanded-memory.md)。

23:00–23:06十一图已确认4096/4096M、1 GiB可写Data和205项初始化，末图剩余约815 MiB。
LS已到服务RunLoop；最后SettingsStore ENOENT是旧ACT，不是持续失败。约353秒仍无首帧，
下一主线转回SB/BB/显示及其服务依赖，暂不需继续拍同一HUD或重刷根盘。

## Run94 诊断前驱，未实测

```text
artifacts/current/run94/UniXNU-fairlady-run94-longrun-seeding-boot.img
83,378,176 bytes
SHA256 2d5a2216835cb97e4b84b80f2bd9da0b9bb97df0ddac60303597983895e62394
```

仍用Run92目录中的同一份21H461根盘，**无需重刷unixnu**。固件链、trust、ADT、参数和RAM seed不变。
Run94修复live64后停止采样，显示FS/ACT样本年龄，并只读查询Data空间、观察真实fd写入/提交错误。
只改诊断，不声称已修好seeding或首帧。

```sh
fastboot boot artifacts/current/run94/UniXNU-fairlady-run94-longrun-seeding-boot.img
```

顶部确认 `RUN94 / 21H461`；重点看 `VAR f/a/...K`、`IOERR`、`FSage`、`ACT age`。
空间为KiB，age为约5秒的发布pass数。VAR失败时space=NA，不解释为磁盘满。
live超过64后应仍低频取新样本；无需反复重启。完整字段、错误解释和复跑见
[Run94记录](history/run94-longrun-seeding.md)。

## Run93 上轮对照，已有十五图实测

```text
artifacts/current/run93/UniXNU-fairlady-run93-precopy-hud-boot.img
83,374,080 bytes
SHA256 87e799a62a2281478717e30a25d89d6e08b923f5598249fae9160e18dac713e2
```

使用下列 Run92 目录内同一份21H461根盘，已刷入时**无需重刷 unixnu**。
本轮修复 HUD 被首帧门控及 RPC 提前记录成功的问题，不声称修好图形启动。
顶部应为 `RUN93 / 21H461`；首帧之前应已有完整 HUD，可拍 `DATA RAM`、`LS/ACT`、`ABI17` 和 UI 行。

18:05–18:07 十图已确认 HUD 正常、`DATA RAM s=4 e=0 init=205 W=OFF`，lsd 有实际应用扫描，
但 `copy=0`、`retire=0`、`sample n=0`。尚无非空白首帧或 LS 初始化完成证据。
18:41–18:50补测已覆盖约706秒：LS sc到46944，明确采到数据库seeding waiter，仍无首帧。
`live=64` 已耗尽普通路径采样，`FS/ACT` 停在Setup.app是旧记录，不是卡在该应用的证据。
这版继续拍同一FS行不能定位末期活动；下一次源码诊断须先解决长时采样过期并标明样本年龄。
不要求再重刷根盘或反复重启等待同一画面；出现HARD/EXIT、panic或copy变化时才有新的直接证据。
同一 ACT generation 的不同页才可拼栈，新启动的 PID/slide 不能沿用旧值。详见本轮长时补测记录。

```sh
fastboot boot artifacts/current/run93/UniXNU-fairlady-run93-precopy-hud-boot.img
```

## 同版根盘与 Run92 上轮对照

```text
artifacts/current/run92/UniXNU-fairlady-run92-21H461-boot.img
83,374,080 bytes
SHA256 2065f5baa77eef9a074d57b5037b55146c38c8a6c439de0b38652dc9d7f6bda5

artifacts/current/run92/unixnu-root-21H461.img
9,382,658,048 bytes
SHA256 fd43ee7035ce185ce4215ac93fdc006fd784a54b3b7442e21457c226cbe03093
```

这是 iPadOS 17.7.11 / 21H461，不存在已确认的同 build iPhone 恢复包。软件身份为
iPad7,1 / J120 / pad，物理 compatible 和正确 UEFI 不变。原生17接口、同版初始 var、
原始 trust 和两个真正签名的根策略已离线核验；Data 是独立 32 MiB RAM，重启丢失。
Run92 已实测只有旧面板，未出现完整 HUD；Run93 已实测将其提前显示。同版 var 完成行为
`21H461 DATA RAM s=4 e=0 init=205 W=OFF`，不等于 LaunchServices 完成或图形首帧成功。

必须先安装配套 21H461 根盘，不能在旧 20H392 根盘上直接运行 Run92。
切换前确认已有可恢复的旧 unixnu 备份：`fastboot flash unixnu` 可能擦除整个分区，
包括镜像文件字节范围之外的旧 Data。本次整理未执行任何手机操作。

以下仅为用户确认备份与数据丢失风险后的手动指令，工作目录为本仓库：

```sh
fastboot flash unixnu artifacts/current/run92/unixnu-root-21H461.img
fastboot boot artifacts/current/run100/UniXNU-fairlady-run100-post-uuid-ui-boot.img
```

## Run90 唯一实测回归基准

```text
artifacts/baseline/run90/UniXNU-fairlady-run90-persistent-data-boot.img
76,881,920 bytes
SHA256 d50d02159d988f6bb9a6052940ca63483024fcbb2d315c9e52ec3ddf98b52fac

artifacts/baseline/run90/unixnu-root-full.img
8,380,219,392 bytes，20H392
```

Run90 仍是混版内核/用户态，只作为此前实测的回归组合。已有首次持久化及一次强制重启恢复
证据，不代表任意断电安全或 LS 数据库完成。显示最新观察仍是 B:0，无非空白 UI。
恢复 Run90 需要相应旧根盘；只换 boot 不构成回滚，保留的根盘文件也不包含手机运行后的 overlay。

两组文件的清理前后校验值都在 `archive/maintenance/retained-sha256.json`；同目录的
`boot.img.sha256` 可在对应产物目录中用 `sha256sum -c` 检查。

## 固件输入，不是回归版本

`artifacts/firmware/run36-boot.img` 只供构建器取固定 Shim、UEFI FD、DTB 和容器模板。
Run37/38 的撤回结论保留在历史文档中，危险镜像不再留在工作目录。
