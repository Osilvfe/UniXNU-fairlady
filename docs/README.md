# 当前状态与文档导航

项目首页仅维护当前状态。原首页中的阶段沿革、构建与目录说明、历史验证命令已移至[截至 Run227 的首页存档](history/readme-through-run227.md)；各轮详细记录继续保存在 `history/`。

阶段性源码备份（2026-11-14）：[截至 Run227 的实际进展、检查与重建限制](checkpoint-2026-11-14.md)。Run227 仍为待测诊断候选，Metal compute 尚未完成；旧轮次说明保留当时假设。

当前候选[Run227 每一拍都带上阶段摘要](history/run227-live-digest.md)：Run226 证明实时行可用，但关键信息只在最后一秒。本轮把 `ST/SB` 放进每拍，并让发布函数追加 `Q` 计数，任何一帧都能读出提交路径卡点。六项回归与全链审计通过，实机待测。只换 boot，见[当前 boot](current-boot.md)。以下为历史记录。

当前候选[Run226 等待期间的实时进度行](history/run226-live-progress.md)：Run225 在显示交接前没有出现 GPUE，既有“16 秒后才写”的原因，也有“交接后 HUD 未必刷新”的原因。本轮让运行时在设备就绪、提交返回与每拍计时时实时重写错误文件，HUD 一秒内可见 `device ready`、`C2 committed` 与逐秒计数。六项回归与全链审计通过，实机待测。只换 boot，见[当前 boot](current-boot.md)。以下为历史记录。

当前候选[Run225 阶段环与提交路径计数](history/run225-stage-trace.md)：Run224 显示批次已交出、线程已唤醒，但一趟未完成。本轮打开运行时阶段环，失败行携带最新阶段 `ST`、提交开始/返回/驱动返回计数 `SB`，以及 Turnip 的提交入口/内核调用/返回 `Q`，直接定位卡点位置。六项回归与全链审计通过，实机待测。只换 boot，见[当前 boot](current-boot.md)。以下为历史记录。

当前候选[Run224 调度器交接与通道推进计数](history/run224-scheduler-progress.md)：Run223 证明 `nanosleep` 定义生效，但提交为零且六项持有原因全为零。本轮改报调度器交接与推进计数 `O=handed/taken/passes`、`L=sleeps/wakes/gpuwaits`、`S=submitted`、`A=arms/parks`、`D=notifies`，直接区分“没交出批次”“线程没跑”“趟跑了没提交”。六项回归与全链审计通过，实机待测。只换 boot，见[当前 boot](current-boot.md)。以下为历史记录。

当前候选[Run223 提交前持有原因与进程内 nanosleep](history/run223-completion-holds.md)：Run222 实测围栏 17 次全成功、完成跟踪却从未武装（`ca=0 tl=0 fw=0`），批次没有进入监视队列。本轮失败行携带 `S=submitted/at_commit/by_waiters` 与 `H=hoststeps/gate/checks/checksignals/eventvalues/earliercommits`，直接指出队首被哪个门闩按住；`nanosleep` 改为探针内直接定义（`__interpose` 无效）。六项回归与全链审计通过，实机待测。只换 boot，见[当前 boot](current-boot.md)。以下为历史记录。

当前候选[Run222 完成跟踪轮询计数与围栏等待计数](history/run222-completion-poll.md)：Run221 仍停在 `Committed`，且 16 秒等待走 `Condvar` 而非 `nanosleep`，问题在完成跟踪。本轮把 `work_counts()` 的时间线/围栏等待、错过唤醒、武装与停泊次数写进失败行，并由 Turnip 导出内核 `WaitFence` 与同步信号计数，一并显示；panic 摘要前移避免被 74 列截断。六项回归与全链审计通过，实机待测。只换 boot，见[当前 boot](current-boot.md)。以下为历史记录。

当前候选[Run221 进程级 nanosleep 剩余时间转接](history/run221-nanosleep-interpose.md)：Run220 的 `SLP m=0 s=0 r=16 u=0 c=0 t=31` 表明整秒和 1 ms 形状都可用，唯一失败的是带剩余时间指针的形状（`16=EBUSY`），而标准库 `thread::sleep` 恰好总是这样调用。本轮以 `__DATA,__interpose` 在探针进程内转接 `nanosleep`，丢弃剩余时间指针，使运行时线程恢复睡眠。六项回归与全链审计通过，实机待测。只换 boot，见[当前 boot](current-boot.md)。以下为历史记录。

当前候选[Run220 nanosleep 参数形状与跨线程 panic 可见性](history/run220-nanosleep-shapes.md)：Run219 的 `SLP n=0 u=0 c=0 t=31` 说明 Mach 信号量正常（`0x31=KERN_OPERATION_TIMED_OUT`），EINVAL 只可能出在标准库的 `{1s,0}` 形状。本轮分开测量四种 `nanosleep`/`usleep` 形状，并把任意线程的首个 panic 摘要追加到失败信息，使完成线程的死亡可见。六项回归与全链审计通过，实机待测。只换 boot，见[当前 boot](current-boot.md)。以下为历史记录。

当前候选[Run219 完成跟踪停滞与阻塞原语自检](history/run219-sleep-survey.md)：Run218 解决了 jetsam 击杀，但 16 秒内状态一直是 `Committed`（`q=1/1` 表示 GPU 提交已退休），说明完成跟踪线程未推进。本轮让内核每次刷新重读错误文件，并由探针输出 `SLP n=<errno> u=<errno> c=<kr> t=<kr>`，一次定位 `nanosleep`/`usleep`/Mach 信号量哪一步不可用。六项回归与全链审计通过，实机待测。只换 boot，见[当前 boot](current-boot.md)。以下为历史记录。

当前候选[Run218 每进程内存上限与受控预算](history/run218-jetsam-budget.md)：Run217 的 `R=1/7` = jetsam `JETSAM_REASON_MEMORY_PERPROCESSLIMIT`，探针提交后越过每进程内存上限被 SIGKILL。本轮让探针用 `memorystatus_control(6,...)` 申请 1536 MiB 有界预算（只影响本进程，系统 jetsam 不变），并新增 `com.apple.private.memorystatus` 授权；内核在退出行显示 `FP=<峰值>/<上限>M`。六项回归与全链审计通过，实机待测。只换 boot，见[当前 boot](current-boot.md)。以下为历史记录。

当前候选[Run217 读取内核退出原因](history/run217-exit-reason.md)：Run216 已改用阻塞等待却仍在 `65bc` 收到同样的 `X=9`，且 `op=4`(BoFree)/`kg=f` 显示崩溃前已进入收尾，因此需要内核自己的原因记录。本轮读取 `p_exit_reason` 的 `osr_namespace/osr_code` 并以 `GPUE X=.. R=ns/code` 显示（1=jetsam，23=guard，30=port space）。六项回归与全链审计通过，实机待测。只换 boot，见[当前 boot](current-boot.md)。以下为历史记录。

当前候选[Run216 CPU 上限击杀与阻塞等待](history/run216-cpulimit-blocking-wait.md)：Run215 的 `GPUE X=9` 在内核 `W_EXITCODE(ret,sig)=(ret<<8)|sig` 下即 SIGKILL/退出码 0，触发者是 `jetsam_on_ledger_cpulimit_exceeded`（`JETSAM_REASON_CPULIMIT`）——1 秒 100% CPU 自旋撞上 launchd 作业的线程 CPU 上限。本轮换成 `Condvar::wait_timeout`，首次等待后以 `0x65bd/0x65be` 报告是否真的阻塞；不阻塞就只轮询，绝不自旋。六项回归与全链审计通过，实机待测。只换 boot，见[当前 boot](current-boot.md)。以下为历史记录。

当前候选[Run215 探针存活性的内核确证](history/run215-probe-liveness.md)：Run214 在 `65bc` 后无 panic、无 `CRASH`、无新 tick，但旧逻辑用一次 `proc_find` 失败就永久宣称 “exited”。本轮保留 proc 引用直接读 `p_stat`/`p_xstat`，只在僵尸时给出内核记录的退出状态（`X` 高 8 位为信号、低 8 位为退出码），并把自旋里的 `yield_now` 去掉。六项回归与全链审计通过，实机待测。只换 boot，见[当前 boot](current-boot.md)。以下为历史记录。

当前候选[Run214 睡眠 EINVAL 与无阻塞等待](history/run214-sleep-einval.md)：Run213 的 panic 显示 `unix.rs:594` 的 `assert_eq!(r, EINTR)` 收到 22(EINVAL)，即 `std::thread::sleep` 的 `__semwait_signal` 在 Mach 信号量定时等待处失败。本轮把 tick 间隔改为 `spin_wait`（`Instant` 预算 + 自旋/yield + 4000 万次上限），不再依赖阻塞睡眠，用 `status()` 轮询确认 compute 是否完成。六项回归与全链审计通过，实机待测。只换 boot，见[当前 boot](current-boot.md)。以下为历史记录。

当前候选[Run213 panic 首因捕获与逐秒细分](history/run213-panic-cause.md)：Run212的`65fe`说明panic已被捕获、探针存活，但`fail(0x65fe, "panic")`丢弃了根因。本轮以固定160字节缓冲记录首个panic的payload、`文件:行`与最后检查点（不分配内存、原hook继续写stderr），并把提交后等待细分为`65b0..65bb`与`65bc`，使`m=`能区分commit内部/status读取/tick间隙。宿主Rust用例与真实探针归档验证通过，实机待测；只换boot，见[当前boot](current-boot.md)。以下为历史记录。

当前候选[Run212完成等待分段观测与崩溃自证](history/run212-wait-crash-probe.md)：Run211的`M=65ac`把失败点锁定在`commit()`之后的完成等待，`op=13`证明没有发出fence等待，`q=1/1`证明提交已退休，探针却无错误文件地消失。本轮加致命信号处理器（备用栈+`CRASH s=.. m=.. pc/lr`）、compute每秒tick`0x65b0..0x65bb`、内核回显`fgpu-stderr.log`末行。本地测试与真实探针反汇编通过，实机待测；只换boot，见[当前boot](current-boot.md)。以下为历史记录。

当前候选[Run211运行期同步与全阶段进度](history/run211-runtime-sync-progress.md)：Run210的M6503既可能是compute入口也可能是一次未报告失败；原轮询忽略status=0时的错误文件。修正Turnip PENDING/WAIT_ANY/零数量/有限超时语义，为compute、render、host import与实际IOSurface路径加0x65a0/0x65c0/0x65d0/0x65e0段检查点，并区分`GPUE PROBE exited`与Metal错误正文。本地回归与真实签名探针反汇编通过，实机待测；只换boot，见[当前boot](current-boot.md)。以下为历史记录。

当前候选[Run210上下文/IB入口修复](history/run210-native-context-entry.md)：Run209已确定RAW/ACK成功后idle超时、f0/1。按myron A8xx与13T将BOTH选择移到进入IB前，补每owner一次上下文与双SRAM初始化/完成等待、IFPC边界；31/30词消息保留32词上限和保护拒绝。生产/参考逐词回归与构建审计通过，实机待测；只换boot，失败拍GPUE/GPUR，见[当前boot](current-boot.md)。以下为历史记录。

当前候选[Run209原生IB层级/运行期闭环](history/run209-native-ib-runtime.md)：Run208为op5/IOError、q0/0而非CHK；修复额外封装把Turnip降到IB2/IB3的布局缺陷，按序拼合私有IB1、保留子IB2，补GPU缓存入口和分阶段失败信息。生产路径回归与构建/封装审计通过，实机原因与shader/Metal仍待验收。只换boot，失败拍GPUE/GPUR，见[当前boot](current-boot.md)。以下为历史记录。

当前候选[Run208发包清单/整批预检](history/run208-packet-preflight.md)：不再只补Run207的CP_BARRIER，固定Tu直发的53个名字/52种opcode有显式dispatcher与正常样例，成组补查询/内存/计算/绘图辅助包；内核保护项仍拒绝。整批可汇总5个不同拒绝头且失败不送GPU。只换boot，看CHK全部h与GPUR；镜像见[当前boot](current-boot.md)，手机shader/Metal仍待验收。以下为历史记录。

当前候选[Run207 Turnip起步与amble生命周期](history/run207-native-control.md)：Run206标准BO映射已过，现为提交前缺少CP_BV_BR_COUNT_OPS。同步补typed起步包、BR/BV amble不可变快照和fence前清理，原32词raw/19词封套及隔离保持。只换boot，看b/op/q，镜像见[当前boot](current-boot.md)，真实GPU/Metal仍待手机验证；以下为历史记录。

当前候选[Run206标准BO映射的定向MIG权限](history/run206-native-kobject.md)：Run205租约成功、完整map调用返回0x35/KERN_DENIED。原策略回调之后只为签名探针/Native owner/leased公共BO补map2863与unmap2864授权，原MIG/VM检查和渲染器字节保持。只换boot，看kg/cm及GPUE；实际门控命中和Metal仍待手机验证，镜像见[当前boot](current-boot.md)。以下为历史记录。

当前候选[Run205 Turnip映射内部首因](history/run205-turnip-transport.md)：Run204仍为-5/cm0，不能确定是否到达映射。已核对目标IOKit确实发送MIG2863；实际重编译Turnip并把原始租约/映射kr与长度/地址条件输出到GPUE，另修短映射回收。只换boot，当前根因尚待实机确认，镜像见[当前boot](current-boot.md)；以下为历史记录。

当前候选[Run204公共BO映射合同修复](history/run204-native-bo.md)：Run203已越过dlopen，报Vulkan内存映射失败。按上游命名VM对象先固定页、kernel/user统一WC；只换boot，GPUR新增完整map RPC的cm成功/已返回次数/首错，失败拍GPUE＋GPUR。镜像见[当前boot](current-boot.md)，真实shader/Metal仍待实机验收；以下为历史记录。

当前候选[Run203精确Turnip库沙箱映射修复](history/run203-library-mmap.md)：Run202照片已证实库预检通过、Sandbox禁止mmap；仅对原签名探针与固定库private映射定向授权，其他MAC/AMFI/签名保持。只换boot，失败看GPUE＋GPUR，镜像见[当前boot](current-boot.md)。真实Turnip/Metal离屏与系统合成尚未实机通过；以下保留历史发布记录。

当前候选[Run199真实Turnip／Metal离屏验收](history/run199-turnip-metal.md)：固定源码编译IR3／Vulkan／Metal runtime，接入Native ABI2 HWSCHED和真实IOSurface，目标`GPUR M=650f b=0 q=N/N`。只换boot；硬件待测，尚非系统Metal合成。以下为历史记录。

当前待测[Run198三源驻留缓存](history/run198-surface-cache.md)：固定最新上游3组件参考，以跨帧保留/多源/完整物理背书别名复用优化导入；64MiB GPU虚拟窗口、3源＋GOP，不改变CPU内存或分区。只换boot，观察r类型/源数、t/ms/h，见[当前boot](current-boot.md)。

当前待测[Run197整帧驻留与单次提交](history/run197-resident-scanout.md)：真实系统帧一次IB/fence，GOP与最近源导入缓存；只换boot，观察ms/t/r/h，见[当前boot](current-boot.md)。Run196实机n127/v127持续输出通过，但worker318ms；本轮直接做结构优化，非Metal/60fps资格。

当前待测[Run196持续GPU扫描输出](history/run196-continuous-scanout.md)：Run195实机64帧/704band通过，按上限回CPU；本轮取消该限制并补齐HFI序号回绕、独立32位fence、严格队列/ACK与有界提交前Busy处理。只换boot，观察n>64及后续w；镜像见[当前boot](current-boot.md)。尚非Metal层合成，以下为历史记录。

当前待测[Run195系统Surface导入修正](history/run195-system-surface.md)，只换boot。Run194实测首band前参数无效并回CPU，未取得GPU扫描成功资格；本轮修正私有descriptor/标准pin/cache与源RO共享页合同，保留具体失败阶段。镜像与观察见[当前boot](current-boot.md)，以下为历史记录。

当前待测[Run194真实系统帧GPU扫描输出试跑](history/run194-gpu-scanout.md)：真实显示descriptor→GPU COPY→GOP→原swap退休，前两帧全像素验收，最多64帧后回原CPU。看GPUD n/v增长与实际系统画面；Metal/Turnip层合成尚未接入。原Run193纹理/Alpha实测通过，证据`patches/run193/hardware-20261108-1307.json`；原boot/冻结源码/归档保持。镜像见[当前boot](current-boot.md)，以下为历史记录。

当前待测 [Run193 真实GPU纹理与Alpha合成](history/run193-gpu-compose.md)：不再只填色，改由GPU读取两张非均匀IOSurface并执行裁剪/预乘透明叠层，四帧/10新IB。成功`C4/4 L7/7 g36/54/36 v24/<正数> m3 a4 ok1 p0 e0 u57/0`，图案为棋盘底纹与渐增橙色叠层；只换boot，系统Metal路由尚未接入。Run192资源阶段已实测通过。

当前待测版 [Run192 多资源驻留／MB级BO／只读CPU映射](history/run192-resource-vm.md)：4资源独立IOVA同时驻留、8程序交错12帧、全部同伴像素/保护区核对和释放。成功`L4/4 R12/12 g26/44/26 m2 a4 v20/<正数> ok1 p0 e0 u48/0`；四图块改左右两色，只换boot。原Run191实测基线不覆盖，尚非Hello/Metal/3D GPU加速。

当前实测基线 [Run191 可变布局与用户接口通过](history/run191-resource-layout.md)：23:16照片alive61秒、`L4/4 R12/12 g42/68/42 v20/8 ok1 p0 e0 u48/0`及四块2×2四色格，四布局/二维pitch/XY/offset/12帧48新IB、全保护区/设备fence/CPU呈现及释放关闭通过。最大实测Surface为256×256/73页，129页仅主机回归；原boot/冻结源码/归档保持，证据`patches/run191/hardware-20261107-2316.json`，尚非系统GPU合成或长期稳定证明。镜像见[当前boot](current-boot.md)。

当前实测基线 [Run190 持久GPU命令直接取指通过](history/run190-command-bo.md)：21:06照片alive65秒、`g10/20/10 b8/8 n16/16 i2/8 v8/1 ok1 p0 e0 u21/0`及4/3/2/1色带。创建时一次发布、批次期间GPU主体不变、20个IB直接持久地址取指和显式WAIT后释放通过；正确UEFI/原显示/panic/物理写入OFF保持。原实测boot/native字节及Run189基线保留，实测证据见`patches/run190/hardware-20261107-2106.json`，镜像见[当前boot](current-boot.md)。尚非通用BO/异步队列或系统GPU合成。

当前实测基线 [Run189 命令资源/多IB分区批次通过](history/run189-multi-ib.md)：20:43照片alive59秒、`n16/16 i2/8 b8/8 q20/10/10 v8/1 ok1 p0 e0 u21/0`及4/3/2/1色带，8批20个IB、10份命令复用/释放、逐分区像素、显式fence和CPU呈现/关闭通过。原boot/冻结源码/归档保持，证据`patches/run189/hardware-20261107-2043.json`；尚非Hello/Turnip/Metal、交接后补绘或长期稳定证明。镜像见[当前boot](current-boot.md)。

当前IB实测基线 [Run188 IB/设备fence/可见测试通过](history/run188-ib-framing.md)：19:16照片四块实际可见，`n16/16 i2/8 b8/8 v8/1 ok1 p0 e0 u21/0`，alive60秒。原BO、8轮IB/设备完成、共享页/保护区/回读、CPU呈现及释放/关闭通过；当时系统copy0、未交接，不代表交接后补绘、系统GPU合成或长期稳定通过。原boot/编译源码/归档保留，证据`patches/run188/hardware-20261107-1916.json`。
Run187随后实测首IB的gpuIdle失败e212（n8/8、i2/0、b0/0），没有IB完成/呈现成功；以下为原发布时记录，不将本地测试当作实机通过。证据`patches/run187/hardware-20261107-1855.json`。

Run187发布时配置 [Run187 IB提交与显式设备fence验收](history/run187-ib-submit.md)：45词规范PM4经内存IB和5词RAW执行，surface8轮改用新路径，合并共享页检查/设备fence/可见呈现/释放验收。成功`n16/16 i2/8 b8/8 v8/<正数> ok1 u21/0`，只换boot。本地回归/重链/正确Run36拆包通过、硬件待测；同步受限2D，非NativeAdreno ABI2/通用异步队列或Hello/Metal/3D加速。镜像见[当前boot](current-boot.md)。

当前可见测试实测基线 [Run186 GPU产物可见测试带](history/run186-gpu-visible.md)：18:03照片四块蓝/浅蓝/棕/深蓝实际可见，`n16/16 i2/8 v8/1 ok1 u21/0`，alive71秒；GPU完成的真实surface像素经内核快照和CPU显示复制的闭环通过。当时系统copy0、未交接，不代表交接后补绘、零拷贝、Hello/Metal/3D或系统合成器GPU加速通过。原boot/源码归档保留，证据`patches/run186/hardware-20261107-1803.json`，镜像见[当前boot](current-boot.md)。

当前实测基线 [Run185 IOSurface导入与GPU直接写入通过](history/run185-iosurface-lock.md)：14:27照片 `c1 n16/16 i2/8 ok1 u21/0 x4/0`，真实surface创建/锁/导入、八轮GPU写入、直接共享页/保护区检查、释放/关闭通过，原BO八轮自检保留。
尚非Metal/3D/Hello GPU合成或长期稳定证明，UFS超时是否消失仍待实测；下一步转向GPU产物呈现链，原boot/源码快照不覆盖。证据 `patches/run185/hardware-20261107-1427.json`。
前驱 [Run181](history/run181-gpu-open.md) 为用户态私有BO八轮2D实测基线。
Run184实测创建/布局通过，u13/35为初始锁或解锁KERN_DENIED、未导入。另一次UFS根盘超时panic已记录，支线改30秒读期限但不重试/复位或改panic渲染。
Run183实测n8/8、i0/0、u12/1，第一张makeSurface返回空，未进入导入；不是已经确认的Sandbox错误。原发布物保持，详见 `patches/run184/hardware-run183.json`。
按13T参考仅对固定签名/原进程身份开放诊断访问；Run179 panic画布已撤回，Run184照片确认原正文正常显示，UFS根盘超时另行记录。
用户随后确认Run181显示交接只是较慢。[IOSurface接入记录](gpu-iosurface-next.md)保留Run182源码准备；后续Run183已经产出集成测试boot，不是Hello GPU合成版。
Run180已实测进入用户程序，IOServiceOpen返回NotPermitted（u3/e00002e2）；CPU显示交接恢复（copy6/0），尚无用户GPU连接/绘制。
Run179实测alive206秒、MAC exec EPERM、无显示交接；AMFI原指令排查和新定向测试/重链/拆包通过，不宣称显示恢复或用户GPU已成功。
Run178实测入口触发后exec返回EPERM，仍无用户连接；一次panic照片模糊，原因未知。修正输出机制不等于已修复原崩溃。
[Run177](history/run177-user-2d.md) 的 `c/n/ok` 经用户观察持续不变；addon/union 可见不等于执行，不能归咎于已通过的 A2D/VM，也不能宣称用户态加速已完成。

当前实测基线 [Run176 动态 BO / 双 context VM](history/run176-live-vm.md)：20:32照片 `s10/0 n8/8 A8da0f6000 B8da0fa000 ok1/p0`，alive=7秒。
同一 IOVA 换不同物理 BO 并各四轮 A2D 绘制、双 context 同步与回收通过；不是用户态 3D 或系统 GPU 呈现完成，不据短时照片认定长期稳定。

最新实测基线[Run175 A2D离屏填充](history/run175-2d-chunks.md)：19:46照片`s36/0 n4/4 t2 h0/0 f47320004 pxff20c0e0 ok1 p0`，alive8秒。
真实像素引擎四轮填充、4096像素结果与CACHE_CLEAN完成戳通过；不是系统用户态GPU或屏幕呈现已接通。
原固件Thumb/生产拆包测试、真实重链/正确Run36拆包通过；源码/镜像保留为基线，不再要求重复旧CP/2D自检。

前驱[Run173](history/run173-serial-submit.md)：19:11照片确认256/256独立写回、整页记录和保护区通过，alive=31秒；不据单张照片认定长期稳定。

前驱[Run172 SID1与NSH](history/run172-lpac-nsh.md)：`s=30/0 cp=1 zap=1 fence=47505538`，
用户随后确认alive继续增长、未进入900e；首次确认真实CP执行/设备写回，不是2D/3D或系统渲染通过。
下一阶段为[提交、VM与用户态呈现接入](gpu-render-next.md)，不再要求重测旧900e对照。
本版根据新13T参考与SM8850原厂合同，
补独立SID1/CB1首取指前置，并修正S2CR漏写SHCFG_NSH；不开LPAC队列，不改PTE/owner/签名/频点。
新内存/RAW入口/四stream watch/33种安全后端与原回归、真实重链/正确Run36拆包通过，不宣称根因已定位。
只换boot，根盘和六行HUD不动；镜像与观察点见[当前boot](current-boot.md)。

前驱[Run171](history/run171-smmu-store.md)在C4328/S319、s26/TX后900e，r31修正未消除失败。
[Run170](history/run170-memory-preflight.md)为C=4328、S=319后仍900e：两项新门控均通过，
仍无RAW ACK/CP执行；转换通过不是secure DMA/XPU证明，下一版不重复这些探针。

前驱[Run169异步故障](history/run169-async-fault.md)：用户已确认仍进入900e。
16:40照片alive4、s26/TX=83/v1300b83/B2，未见GMUC/GPUF、RAW ACK或CP执行；不是GPU渲染版。
[全链路复盘](history/run169-full-chain-review.md)包含原厂/myron/13T核对、九组原固件指令实验及53次冻结回归，
明确CPU现场属性、SID2转换和真实CP/XPU通路仍未闭环；Run170补前两项验收，没有根因证明、不要求重测失败版。
已发布boot和源码归档保持；状态与历史配置见[当前boot](current-boot.md)。

前驱[Run168 RAW故障观察](history/run168-raw-fault-watch.md)，用户已确认仍进入900e。
最后为alive4、s26/TX=83/v1300b83/B2，没有RAW ACK或CP执行证明；TX是预期保留的绘制点，不是故障PC；无GPUF不证明SMMU干净。
[首取指复查](history/run165-cp-first-fetch-review.md)固定固件RAW次序与下一步边界，不建议重测Run164/165。

Run165原发布配置：
修复旧CSW地址4GiB落在已配置trusted窗口之外的合同错误，移入既有窗口而不扩大范围，RAW提交前读回核验边界。
明确纠正PAS元数据例外：独立、连续、4KiB对齐、非缓存，不能主动注册SHM bridge。
21组更新后的实际安全后端、512组安全START、TSB边界/适配器及CP/ZAP回归、真实XNU重链/Run36拆包通过，但实机仍900e，不是UI加速版。
镜像与GPUX阶段/cp/zap/fence说明见[当前boot](current-boot.md)。

前驱[Run164](history/run164-hwsched-cp.md)同样在CP初始化阶段进入900e，未见RAW ACK、ZAP或fence；最后检查点不等于故障PC。
最近通过的[Run163安全CSW与完整START](history/run163-hfi-secure-csw.md)：ack7、aq1、sec1、mem10/rq10、rst0，照片alive0x26（38秒）。
真实保护CSW回复和完整握手通过，尚无secure DMA、CP或渲染证明。Run162/160仍保留为历史对照。
[原厂GPU只读对照](stock-gpu-reference.md)已保存：频表含222MHz、LPAC/抢占/GMU_AB/LLCC开启，原始寄存器尚未采集。
Run161补安全移交源码基础并纠正SMMU参考来源，Run162接真实后端；以下保留历史发布说明。
Run159实测ret1/ctl0/0/n0/fs400，由本地未证实的HALT读回要求拒绝116，随后复位GMU；用户确认继续计时。
这不是900e或HALT成功，fs400仅FORMAT。本轮零读回为117/OBS2，保留1秒观察、真实FSR快照且正常停止不复位。
仍不请求启用/首CP包；关注GPUQ OBS2/FAIL、n及fs，再看约20秒alive，不代表渲染成功。
Run158正常停止的fs0此前是未采样默认字段，不可等同于原始FSR读数；其持续计时反馈仍有效。

此前Run154照片仍为同一s26/W检查点，无CP完成证据，未明确确认900e。
当轮暂停试探构建并完成[Run150–154复盘](history/run154-bringup-retrospective.md)：
AP总线底票/带宽归属遗漏、跨代AP路线假设及下一轮门槛；本轮据此产出Run155。
[Run154历史说明](history/run154-bootstrap-va.md)保留，不建议重复旧版。

Run132时钟已实测通过。Run133实机在非缓存arena的bzero/DC ZVA中panic，未到CM3/HFI。
Run134实机已通过NC访存及167页/SID5，停在AO屏蔽寄存器7f回读误拒绝，未释放CM3。
Run135实测越过AO/冷配置，CM3释放回读0通过；FW ready超时后重新复位，根因未确认。
Run136的原生标记证明CM3已执行，捕获IOVA4000的特权指令权限故障，原数据翻译不能证明取指权限。
Run140五步ACK及Run141 START已实测通过。Run143用户确认进入900e，
全部67项dump已落盘校验，但关键诊断段有加密侧车，未取得明文PC或确定根因。
Run145在s26/TX83之后再次进入900e，无ACK或CP完成证明。
Run146末行s26/W=3d7e650后报告崩溃，最后记录点不是故障PC。
Run147实测停START的kind4/33f/13f000本地误拒绝，AQE协商通过，未到CP。
Run148的非安全kind4已通过，但下一项secure kind5/1007分配被正确拒绝，未到CP。
当前Run149用显式AQE-off ACK隔离完整AQE模式，仍保留SQE/AQE0硬件基址和安全拒绝；
22:48实测已越过START，但s26/W后再次崩溃；无CP/ZAP完成证明。
[安全参考核查](history/run149-security-review.md)区分真实ownership/secure domain与CP/ZAP顺序，尚未定位崩溃PC。
[13T成功路线核查](history/run149-pagani-reference.md)确认旧版已有真实GPU提交/呈现记录，
采用AP ring而非本地HWSCHED RAW；新standalone集成仍待测，A840v2尚未验证该替代路线。本轮无新boot。

更新：2026-11-04，Run113 的 panic 重绘已实机确认；Run114 实机确认四项 GPU 固件嵌入与 GPUCC 可读，
其偏移与上游 kaanapali/glymur 一致；Run115 实机把 CX GDSC 成功上电（gd=1、hw bit31=1），
AHB 判据用错（该分支无 halt 位）；Run116 修正该判据，但 GCC 页基址算错触发 data abort；
Run117 从 DTB 推导 GCC 地址并让 memnoc 先只读，实机全绿；Run118 的 TCM 写入/回读已实机通过；Run119 确认 SMMU 可读和 4K 支持，但 ATOSNS=1；Run120 接入 ECATS，实机停在bank筛选；Run121 已通过bank20配置/清理，旧TBU接口预检失败；Run122已取得QTB500的DONE/非fault结果并清理通过，PA比较漏移位；Run123已实机通过全部142页及清理；Run124已实机通过162页、常驻SID5及HFI/log指针回读。Run125实测SCM成功；Run126触控初始化/绑定通过；Run127实测CX/live AO/162页链闭环。Run128建立共享CX/MX默认ARC投票和RSC互斥，仍不升频/启动GMU。历史文档、补丁与诊断结果均保留，
但旧文档中的原始路径和“待实测”结论只代表当时状态，不是当前启动指令。

## 当前组合

| 角色 | 位置 | 已知边界 |
| --- | --- | --- |
| 当前实测基线 Run175 | `artifacts/current/run175/` | 四轮真实A2D离屏填充、像素/保护区及CACHE_CLEAN设备完成戳通过；尚无系统GPU呈现 |
| 失败 Run174 | `artifacts/current/run174/` | s34/151、n0；46词RAW超过固件32词上限，保留原产物 |
| 前驱 Run173 | `artifacts/current/run173/` | 实机256次受控提交与独立写回、完整记录/保护区通过；不是GPU绘制 |
| 前驱 Run172 | `artifacts/current/run172/` | s30/cp1/zap1/fence47505538及后续alive增长；真实CP写回，不是系统GPU渲染 |
| 最新实测失败 Run171 | `artifacts/current/run171/` | C4328/S319后仍900e，r31修正未消除失败 |
| 最新实测失败 Run170 | `artifacts/current/run170/` | C4328/S319通过后仍900e，无RAW ACK/CP执行证明 |
| 最新实测失败 Run169 | `artifacts/current/run169/` | alive4/s26/TX后仍900e，未见GMUC/GPUF/RAW ACK；全链复盘未定位根因 |
| 最新实测失败 Run168 | `artifacts/current/run168/` | alive4/s26/TX后900e，无GPUF/CP执行证明 |
| 历史失败 Run165 | `artifacts/current/run165/` | 修正trusted CSW后仍900e，无CP执行证明 |
| 历史对照 Run157 | `artifacts/current/run157/` | SQE暂停值3对照，核对ctl；HALT不是GPU成功 |
| 实测失败 Run156 | `artifacts/current/run156/` | 空ring、无首包仍900e；无SQE-RET或CP完成证明 |
| 实测失败 Run155 | `artifacts/current/run155/` | B=2后仍在同一s26/W附近900e，无CP完成证明 |
| 最新反馈 Run154 | `artifacts/current/run154/` | 同一s26/W，无CP完成证据；复盘后转向总线合同 |
| 实测失败 Run153 | `artifacts/current/run153/` | 同一s26/W后确认900e，无CP完成证明 |
| 实测失败 Run151 | `artifacts/current/run151/` | s25/W后确认900e，CP执行未证明 |
| 最新实测失败 Run150 | `artifacts/current/run150/` | 最后s25/W=3d02054后900e，无CP完成证明 |
| 唯一实测基准 Run90 | `artifacts/baseline/run90/` | 20H392 根盘；持久 Data 一次强制重启恢复通过，LS 完成与非空白 UI 未证实 |
| 最新实测失败 Run149 | `artifacts/current/run149/` | 已越过START，s26/W后报告崩溃，无CP完成证明 |
| secure请求前驱 Run148 | `artifacts/current/run148/` | 非安全kind4通过；kind5/1007安全内存未实现，受控停90 |
| START分配前驱 Run147 | `artifacts/current/run147/` | ack6，kind4/33f/13f000被本地拒绝，未到CP |
| 最后doorbell前记录 Run146 | `artifacts/current/run146/` | s26/W之后报告崩溃，无ACK或故障PC |
| RAW阶段前驱 Run145 | `artifacts/current/run145/` | s26/TX83之后再次900e，无ACK证明 |
| CP入口前驱 Run144 | `artifacts/current/run144/` | s26之后报告崩溃；CP完成未证实 |
| 900e前驱 Run143 | `artifacts/current/run143/` | 67项dump完整保存，尚未解密PC；不建议重复启动 |
| Run141 实测前驱 | `artifacts/current/run141/` | START、5项分配/80KiB、ack6、rst0 |
| Run140 实测前驱 | `artifacts/current/run140/` | 五步ACK、三slice/ctx已吻合、rst0 |
| 特权指令权限故障 Run136 | `artifacts/current/run136/` | b01141516，fs408/va4000/sy70063；固件已执行，未到HFI |
| FW ready超时 Run135 | `artifacts/current/run135/` | AO/冷配置/CM3释放回读通过；s4/75/fw0后重新复位，未到HFI |
| NC/167页实测 Run134 | `artifacts/current/run134/` | NC/SID5通过，s2/74在AO读回7f误拒绝；未释放CM3 |
| CPU访存失败 Run133 | `artifacts/current/run133/` | bzero+44/DC ZVA实测panic，未到CM3/HFI |
| 时钟实测组合 Run132 | `artifacts/current/run132/` | s8/0、lock1、gv1、475/150配置；原产物保留 |
| 共享父投票实测 Run131 | `artifacts/current/run131/` | USER25/vote11/lock通过，本地L_VAL全字比较拒绝 |
| 时钟前置实测 Run130 | `artifacts/current/run130/` | s2/53、gp600、OPMODE0，尚未写时钟 |
| ARC完整完成实测 Run129 | `artifacts/current/run129/` | s5/0/a3/h1/1/TCS0/reset1，162页/SID5保持 |
| ARC实测前驱 Run128 | `artifacts/current/run128/` | 地址/index查询和a3，s4/37，整体完成未证实 |
| CX/timer/内存实测 Run127 | `artifacts/current/run127/` | s4/0/t1/hz19200000，全162页及SID5/HFI准备通过 |
| 触控初始化实测 Run126 | `artifacts/current/run126/` | T1/05、ATTN/r0/b1f，真实触点未证实；timer误读播种寄存器 |
| 安全CX实测 Run125 | `artifacts/current/run125/` | query/init9成功；timer内联汇编缺MRS导致检查26，触控身份不一致 |
| HFI准备实测 Run124 | `artifacts/current/run124/` | 162/162页、常驻SID5及HFI/log指针回读通过；触控AVDD失败 |
| DDR/QTB实测 Run123 | `artifacts/current/run123/` | 全142页匹配真实owned PA，完整清理通过 |
| QTB500实测 Run122 | `artifacts/current/run122/` | DONE/非fault输出与清理通过；PA软件比较错误，未验证完整142页 |
| Context实测 Run121 | `artifacts/current/run121/` | bank20配置/使能/清理通过，旧ARM TBU预检返回14，未执行转换 |
| ECATS前驱实测 Run120 | `artifacts/current/run120/` | s=4/3、cb=ffffffff；未编程context或执行ECATS |
| SMMU实测 Run119 | `artifacts/current/run119/` | SMMU可读/4K支持；ATOSNS=1使标准ATS不可用，未编程context |
| TCM实测 Run118 | `artifacts/current/run118/` | it=127/dt=16/m=3、core/pwr/hfi版本回读正确；DDR块跳过 |
| GPU供电实测 Run117 | `artifacts/current/run117/` | CX域+三分支+GCC memnoc 全绿；无TCM写入 |
| 触控恢复实测 Run111 | `artifacts/current/run111/` | 照片n=f=161、b=1f、e=7后仍持续解码；未区分空帧 |
| 触控恢复实测 Run110 | `artifacts/current/run110/` | 照片n/f=25、b=1f、e=2；全零未复现，持续触控未通过 |
| 单点实测对照 Run109 | `artifacts/current/run109/` | 用户确认单点；后续f/n2736、e41固定，持续触控未通过 |
| 触控实测前驱 Run108 | `artifacts/current/run108/` | 运行轮询0xfe、n1可能为空释放；用户报panic冻屏，正文未捕获 |
| 按键实测对照 Run107 | `artifacts/current/run107/` | 实机s5/r0/b1，Hello后报告仍增长，用户反馈部分关机页；原发布物保留 |
| Hello反馈对照 Run106 | `artifacts/current/run106/` | 用户文本报告Hello、无输入响应及卡顿；保留原发布物和快照 |
| 持续显示对照 Run105 | `artifacts/current/run105/` | 用户反馈画面持续显示；无时长/新HUD，不提升全面运行资格 |
| 首帧实测组合 Run104 | `artifacts/current/run104/` | 非空白锁屏后成功blank，copy/retire=7/7、B:0/n7；上层请求原因待查 |
| 当前已实测 Run103 | `artifacts/current/run103/` | SB取得chronod/e8，CH/LA未识别普通接收PID；SW5全零，无首帧 |
| 上轮实测 Run102 | `artifacts/current/run102/` | SB等Chrono订阅、CH等ActivityKit、LA等CoreDuetContext；后期e5不能确认完整发送链，仍无首帧 |
| 上轮实测 Run101 | `artifacts/current/run101/` | SB等MC checkIn、CH等ActivityKit/BSXPC、LA等CoreDuetContext；仍无首帧 |
| 上轮实测 Run100 | `artifacts/current/run100/` | SB后期等待ChronoServices，BB/LS主线程RunLoop；仍无首帧 |
| 上轮实测 Run99 | `artifacts/current/run99/` | CD/PD主线程已越过旧等待点到RunLoop；仍无首帧 |
| 上轮实测 Run98 | `artifacts/current/run98/` | configd持续gethostuuid；实际ADT缺UUID输入，仍无首帧 |
| 上轮实测 Run97 | `artifacts/current/run97/` | SB等checkIn，profiled两组主栈等NEHelper；仍无首帧 |
| 上轮实测 Run96 | `artifacts/current/run96/` | 视频确认BB越过早期Metal，SB后期等MCProfileConnection；仍无首帧 |
| 上轮实测 Run95 | `artifacts/current/run95/` | 已实测4 GiB RAM/1 GiB可写Data、LS服务RunLoop；约353秒仍无首帧 |
| 诊断前驱 Run94 | `artifacts/current/run94/` | 长时采样、样本年龄、Data空间与I/O首错，未实测；由Run95继承 |
| 上轮实测 Run93 | `artifacts/current/run93/` | 完整HUD、Data205项通过；有扫描与seeding waiter，约706秒无首帧 |
| 上轮对照/同版输入 Run92 | `artifacts/current/run92/` | 已实测用户态客户端调用；首帧前 HUD 被错误门控，Data/LS 状态尚未取得 |
| 固定固件输入 Run36 | `artifacts/firmware/run36-boot.img` | 仅供提取正确 Shim/UEFI/DTB，不是第三个推荐回归 boot |

本机项目已出现视频确认的非空白系统画面，Run105收到持续显示反馈、Run106收到Hello文本反馈；长期刷新、触控、Setup完成或正常重启仍未验收。
不能把首次画面、存活计时、copy/retire非零、最近一次B:0或一次持久恢复当作稳定图形启动。

- [当前文件与切换注意事项](current-boot.md)：文件名、哈希、配对要求。
- [目录与清理策略](workspace-layout.md)：保留输入、历史恢复、清理清单和验证。
- [补丁状态表](../patches/README.md)：包含停用/替代项，不删除曾经失败的方案。
- [组件目录与发布准备](component-repositories.md)：独立UFS/GPU源码、A8xx参考和实际15T GPU资源核查，不改变Run109。

## 当前源码与安全边界

Run92 的相关 XNU 对象从源码编译，使用同版原始 21H461 组件；移除 iOS16 registered-port/
display wire 适配，重新生成 native17 MIG。无 Apple 用户态指令 fixup、伪造 LS 数据库或 Setup 标记。
当前源快照与 1009 项复用链接输入集中在 `out/current/run92/`、`out/build-support/`，
不再从一整排旧构建目录取依赖。移动不会改变已发布 boot/root 字节。
Run93 仅在此基础上重编两个诊断相关对象；`rc=0` 的旧观察位置在方法调用前，不能代表
设备方法成功。实机的 selector 50 跟踪为 `e00002c7`，尚未证明它是 UI 停止根因。
Run93 十图及五图长时补测已确认同版 Data 初始化、lsd应用扫描与明确数据库seeding waiter；
约706秒仍无首帧。live64采样耗尽，末尾Setup.app是旧样本；调用量增长不能代替有效进展证明。
下一次需先修正长时观测，再定位执行者/存储结果，不再只等待过期路径变化或认定Setup.app阻塞。
见 [Run93 实测与 Run92 四图分析](history/run93-precopy-hud.md)。

Run94已完成上述观测修正：64次后改为每四个pass低频续采；独立只读VFS线程查询匹配UUID的RAM
Data空间，既有返回hook观察真实fd写入/提交错误。仍14行，无服务绕过、签名放宽或根盘改动。
见 [Run94源码、验收及测试字段](history/run94-longrun-seeding.md)，尚未实机验证。

Run95按用户要求先扩容：申请4 GiB真实owned RAM，1 GiB Data以既有上游稀疏盘按需驻留，
计入系统总RAM。23:00–23:06十一图已确认真实RAM/容量，剩余约815 MiB，无已观察lsd写入失败。
LS主线程已到服务RunLoop，与旧初始化等待不同；全部seeding仍未验收，约353秒仍无首帧。
下一主线回到SB/BB/显示及真实依赖，不再盯旧SettingsStore ENOENT；见[Run95记录](history/run95-expanded-memory.md)。
Run96已构建：14行改为显示/ABI、Data/VAR/IO及SB/BB/RB主线程和worker；同g的16帧分四页，
避免误拼跨采样的栈。正确固件/根盘/trust/ADT/参数/seed原样保留，见[Run96记录](history/run96-display-chain.md)。
Run96视频进一步区分两个阶段，不能将早期Metal栈认作持续根因；Run97针对后期ManagedConfiguration
同步调用采集profiled与cfprefsd的root/mobile实例，不改服务行为。见[Run97记录](history/run97-profiled-wait.md)。
Run97视频进一步取得profiled的NetworkExtension配置读取同步等待，CF未提供直接阻塞证据；
[Run98](history/run98-network-chain.md)转查profiled/nehelper/configd，尚未证明nehelper→configd这一跳。
Run98视频和最终ADT审计取得明确平台UUID输入遗漏，[Run99](history/run99-platform-uuid.md)
修生成器/打包参数、保留PD/NE/CD，不伪造gethostuuid成功或UUID资源；实际服务恢复和首帧待实测。
Run99视频已取得CD/PD主线程越过旧等待的证据；全部请求完成和首帧仍未证实。
[Run100](history/run100-post-uuid-ui.md)保留修复，观察SB/BB和存在客户端查询等待的lsd。
Run100视频已取得两组SB的ChronoServices订阅等待，BB/LS主线程在RunLoop，但没有所有seeding完成的证明。
[Run101](history/run101-chrono-chain.md)跟进SB/chronod/liveactivitiesd，不照搬上游整套服务停用。
Run101视频确认三个不同同步等待；Run99的PD RunLoop不等于所有后续MC请求都完成，不因此撤销已核对的UUID输入。
[Run102](history/run102-mach-peers.md)沿上游Mach2查询设计直接记录接收PID/名称，不再只凭框架名猜daemon。
17:08视频已确认早期e0可查询launchd，但后期主要为receive-only/e5，不能恢复CH/LA完整下游。
下一步应在原生发送阶段保留目标/关联，不把e5当成功发送边，也不以-1认定服务缺失；本次仅ADB拉取分析，无新镜像。
[Run103](history/run103-reply-swap.md)核对匹配XNU后优先复用已有special-reply服务PID/目标关联，避免发送热路径hook；
同时显示SwapEnd进入、锁后、原方法返回、RPC最终返回及后端验证，重新验收新用户态缺少的呈现闭环。
原生17实际ARM64分派验证通过，不能代替实机；旧ABI17的rpc/sel为十进制，四份历史转录字段名已纠正。
19:21视频已实测早期launchd/e7和后期SB→chronod/e8，但CH/LA仍是-1/e8，不能由此认定daemon缺失。
两组完整主栈重复，SW5四阶段/验证及copy/retire/sample均0；不是显示方法内锁死的证据。
Run103视频分析指出后续需区分端口类别/转交及服务check-in，当时未构建后继，无需补拍Run103。
[Run104](history/run104-service-isolation.md)先核对上游，选择同版已记录的最小两项RAM隔离作为对照，暂不继续增加端口探针。
保留SW5和三角色栈，仅重编控制台标签与追加两项initial-var文件的数据对象；不照搬整套禁用、指令fixup或Setup状态。
该实验不等于已确认具体服务根因；init207/s4/e0只证明策略初始化，不直接证明launchd消费override。
10月31日13:01视频已确认Enter Passcode系统画面，SW5三次成功、copy/retire=3/3和S:3210240/n3；
CH/LA主线程已出现RunLoop样本。13:49独立启动视频进一步拍到成功blank后退回HUD：
copy/retire=7/7、B:0/n7、SW5七次成功，why5是合法blank原因，不是复制错误。
上层为何请求blank仍未知；[Run105](history/run105-idle-display.md)只追加固定13T上游三项防闲置熄屏偏好，
208项初始化/实际内核/封装和Run104旧成品回归已通过，用户反馈不再熄屏。无需再补拍Run104或重刷同版根盘。
不导入Setup标记、watchdog例外或解锁替身，整个显示archive和14行HUD保持，避免同时改变观察变量。
首帧里程碑通过，收到持续显示反馈但无时长/刷新证据；无SEP锁状态、Hello/Setup和触控仍未知。
[Run106](history/run106-ram-keystore.md)核对固定上游及实际21H461 ARM64查询，确认旧事件服务缺少状态连接接口，
加入显式、严格限于已初始化RAM Data的临时状态兼容，不提供真实密码或加密操作。
HUD14行缩为4行，旧LS/IO与SB/CH/LA栈不再常驻，异常及完整panic保持；后续用户反馈Hello，原报告资格不改写。
[Run107](history/run107-hid-buttons.md)补原先缺失的原版IOHIDFamily/事件驱动，按实际15T DTB适配SPMI v8实体键，
严格核对原生207槽ABI；不写PMIC配置。停用旧等待栈/空间worker，以KEYS替代SW5，仍四行HUD。
4 GiB/1 GiB、init208、RAM keystore和正确Run36固件不变；触控/GPU均未启用，单核CPU显示仍可能很卡。
[Run108](history/run108-touch-start.md)接入S3910触控启动、真实触点及独立13/4身份；实际DTB确认AVDD为PMH0110_D SID3 GPIO9，
VDDI为L4B_E0/1.8V，TLMM GPIO基址需加0x100000。SE DMA仅用独立stream/bank，已有映射拒绝，不冒充完整GPI。
GPU实际A840v2/Gen8.2.1及gen80200固件组合已核对，不能直接启用A740驱动。只读Android采集脚本已准备，未执行或重启手机。
仍四行HUD，TOUCH替代KEYS；原按键/显示/keystore归档不变，触控与GPU分别验收，不保证动画改善。
Run108照片确认运行轮询收到损坏包0xfe，旧n1可能只来自错误释放，不证明有效触点；用户另报panic冻屏，无正文/caller。
[Run109](history/run109-touch-protocol-panic.md)按vendor修复已重现的v1协商尾部读长、限制连续三次损坏，
区分解码帧f/成功报告n/累计损坏e；panic不先整屏清除，在formatter前绘caller和原始FORMAT。
不宣称已确认实机FE或panic唯一根因；四行HUD、根盘、启动参数、按键/显示/keystore与正确固件均不变，待实测。
Run109随后实测真实单点，但损坏包后n/f/e冻结而显示继续；[Run110](history/run110-touch-recovery.md)
修正三次损坏永久停timer，按8–250ms延迟继续，仍显示真实错误，补SB首个退出st/ns/c。
Run110照片显示绑定已建立、坏包累计e=2，“最初点击全零”重启后未复现；
[Run111](history/run111-gpu-preflight.md)补启动阶段与inactive事件重绑定诊断，并把A8xx四组件预检
编入内核；实机`n=f=161 b=1f e=7`且坏包后继续解码，限速恢复生效。当前
[Run112](history/run112-touch-contact.md)用`c`与`x/y`区分真实触点与空帧，并给GPU预检加入
“有gen80200固件才嵌入”的接入位；`need-fw`不是GPU已运行。
Run111随后在Hello界面后panic，只画出三色条和半个标题；[Run113](history/run113-panic-repaint.md)
把panic文本先写入静态缓冲再绘制，格式化前先画原始原因，生成后整屏重绘并每秒重绘，
条带内加12格进度与完成块，报告加`fb=`现场；实机确认完整渲染。当前
[Run114](history/run114-gpu-bringup-plan.md)把UFS首错与`end`状态保留到panic，并嵌入四项GPU固件、
对GPUCC做只读探测；实机确认`fw=4/4`与`cx=0222f801`后，[Run115](history/run115-gpu-power.md)
执行CX GDSC与分支时钟上电。Run115 实机`gd=1`上电成功、`m=1 x=1`，但仅因把 AHB 当成有 halt 位
而报`f=12`；[Run116](history/run116-gpu-clocks.md)按上游`BRANCH_HALT_DELAY`语义改为写使能+延时，
并补上 GCC 的`gcc_gpu_memnoc_gfx`，但页基址算错触发 data abort；[Run117](history/run117-gpu-gcc-address.md)
改为从 DTB 推导地址、memnoc 先只读采样，实机全绿（`gm=88000003`、`a=8000000`）；
[Run118](history/run118-gmu-tcm.md) 按厂商 `gen8_gmu_load_fw()` 语义把 `gen80200_gmu.bin`
的 ITCM/DTCM 块写进 GMU（127+16 字、DTCM 版本回读），DDR 块跳过；仍未启动GMU、无加速，
当前以六行紧凑 HUD 采样。

[Run119](history/run119-gmu-ddr.md) 补齐固件 7 段 DDR，但因 ATOSNS=1 停在通用 ATS 能力检查；
[Run120](history/run120-gmu-ecats.md) 改用 Qcom TBU ECATS 逐页核对，并恢复临时路由和测试 context。
实机停在空闲 bank 筛选；[Run121](history/run121-gmu-context.md) 修正后已通过context配置/清理，
旧ARM TBU预检失败。[Run122](history/run122-gmu-qtb500.md)切换QTB500后，实机fence/DONE/清理通过；
[Run123](history/run123-qtb500-pa.md)修正后已实机通过142/142页与清理。
[Run124](history/run124-gmu-hfi-prepare.md)已实机验证Gen8 HFI/log准备与常驻SID5，全162页匹配；尚未执行GMU固件。
[Run125](history/run125-gmu-cx-prereq.md)实机已通过安全CX调用；timer错误26来自未生成MRS指令，不证明硬件计数器故障。
[Run126](history/run126-counter-identity.md)修复Mach-O汇编分隔并检查实际机器码；PMIC身份改为成对读取和稳定性门控。
[Run127](history/run127-timer-readback.md)按厂商gen8_read_alwayson读取GMUCX AO，不再把播种口当实时计数器。
[Run128](history/run128-arc-rails.md)按匹配Canoe时钟/ARC源码建立板级默认CX/MX请求，并互斥触控/GPU的RSC操作。
[Run129](history/run129-arc-completion.md)修复完成门控矛盾，19:15实机s5/0/a3/h1/1/TCS0/reset1，完整完成及清理已通过。
[Run130](history/run130-gmu-clocks.md)实机在共享GPLL0软件OPMODE0判据拒绝，未写时钟，162页/SID5保持。
[Run131](history/run131-gpll0-vote.md)实机共享投票/lock已通过；本地L_VAL冷写高字节未回显，旧全字比较拒绝。
[Run132](history/run132-pll-readback.md)已实机通过PLL/475/150配置。
[Run133](history/run133-gmu-coldboot.md)合并Gen8冷配置/CM3/HFI后，实机在CPU非缓存arena清零中panic，未执行固件。
[Run134](history/run134-nc-word-access.md)的NC访存与167页/SID5已实测通过，停在AO读回7f的全32位验证误拒绝。
[Run135](history/run135-ao-mask-readback.md)实测AO门槛和冷配置通过，CM3释放回读0后FW ready超时；根因未确认。
[Run136](history/run136-gmu-vendor-order.md)已捕获真实原生标记及特权指令权限故障，不再只剩fw0。
[Run137](history/run137-gmu-privileged.md)实测越过权限故障，FW/HFI/ACK通过，查询NO_ENTRY。
[Run138](history/run138-hfi-tables.md)实测PERF三字ACK被本地长度门槛误拒绝。
[Run139](history/run139-hfi-protocol.md)已实测PERF/BW双成功ACK、rst0。
[Run140](history/run140-hwsched-core.md)五步控制核前缀已实测通过；
[Run141](history/run141-hfi-start.md)已实测START/5项分配/80KiB；
[Run142](history/run142-gpu-exec.md)实测s23/104、CP未进入；
[Run143](history/run143-gx-status.md)修复GX_BCR误判和高位配置写丢失，但随后用户报告900e。
[dump采集](history/run143-900e-dump.md)已完成，尚无明文PC；
[Run144](history/run144-gx-guard.md)补GX租约、AHB超时和安全回读，最后照片到CP入口s26但随后崩溃。
[Run145](history/run145-cp-start.md)修正GPU微码权限并隔离CP忙时GX，仍不宣称故障根因已由PC证明或系统渲染可用。
[Run146](history/run146-cp-aperture.md)补CP安全窗口，但仍报告崩溃；
[Run147](history/run147-aqe-contract.md)补整套AQE前置，实测START遇非安全CSW RAM误拒绝；
[Run148](history/run148-csw-memory.md)仅允许kind4，实测后续kind5确实要求secure内存；
[Run149](history/run149-aqe-off.md)显式关闭GMU AQE功能以验证SQE/CP，保留硬件微码基址和secure拒绝，不伪造保护内存。
[GPU后续启动风险与合并验收](gpu-start-audit.md)记录实际HWSCHED路线、动态服务/VRB/GPU MMU/IRQ/安全固件缺口。
Run128照片缺少独立ready/IRQ值，不能单凭a3认定整体完成；新版h字段区分二者，不增加HUD行。
Run127已实机确认CX、live AO和162页链闭环；本轮不把共享rail ACK称为实测毫伏或动态DVFS，也不升频。
Run126实机已越过AVDD并绑定HID，未证明实际触点；新版保留触控源码及真实timer推进门控。
先前据单张v1001认定实机为legacy subtype1不充分，Run125的v0115使身份仍待证实。时钟频率/电压角及DDR带宽投票仍待实现。

保持正确 UEFI、原签名/根盘认证、真实 Sandbox；不关闭 jetsam，不提供硬件密钥替身。
无 SEP、无密码/数据加密保护；Run92–94为32 MiB RAM Data，Run95为1 GiB，均重启丢失。
预链接五项资格仍为 false；整理和离线回归不构成新的实机资格。

## 历史按阶段查阅

| 阶段 | 代表记录 | 当前解释 |
| --- | --- | --- |
| 内核/缓存入口 | [Run36 签名根因](history/launchd-cache-signature-run36.md)、[Run37](history/run37-regression.md)、[Run38](history/run38-boot-chain-audit.md)、[Run39](history/run39-native4k.md) | 16K 签名/4K 内核不是路径错误；Run37/38 已撤回，二进制替换不再是主线 |
| 源码与根认证 | [Linux 构建](history/linux-source-build.md)、[Run40](history/run40-source-prelink.md)、[Run50](history/run50-source-union-root.md)、[Run55](history/run55-owner-boot-manifest.md) | 功能沿源码链保留，不照搬旧窗口 UUID 或旧内核指令偏移 |
| 临时 Data/服务 | [Run58](history/run58-ephemeral-data.md)、[Run59](history/run59-timezone-parent.md)、[Run62](history/run62-watchdog-compat.md)、[Run63](history/run63-pmu-compact.md) | 已越过这些旧停止点；无 SEP 环境与实际内存限制仍存在 |
| 图形与身份 | [Run65](history/run65-gop-display.md)、[Run77](history/run77-ios-identity.md)、[Run78](history/run78-initial-var.md)、[Run80](history/run80-sandbox-policy.md)、[Run84](history/run84-scanout-hud.md) | 已有打开/复制观察，不代表非空白首帧；Run92 重做匹配身份、var 与接口 |
| LaunchServices | [Run85](history/run85-ui-waits.md)、[Run86](history/run86-lsd-diagnostic.md)、[Run87](history/run87-seeding-activity.md) | 观察到真实扫描执行者；尚未证明持续闭环死锁或 seeding 完成 |
| 存储与同版对照 | [Run88](history/run88-store-readonly.md)、[Run89](history/run89-store-fullscan.md)、[Run90](history/run90-persistent-data.md)、[Run91](history/run91-matched-userland.md)、[Run92](history/run92-matched-boot.md) | Run90 保留作回归基准；Run92 使用隔离 RAM Data 排除混版因素 |

全部逐轮记录都在 `history/`；清理前的完整交接页是 [status-through-run92.md](history/status-through-run92.md)。
旧补丁、失败尝试、原始源码/报告归档与已删除生成物清单见维护说明，不再推荐启动旧版本。
