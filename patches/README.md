# 补丁目录与状态

2026-11-14 阶段性推送保存至 Run227；当前状态与索引摘要刷新说明见 `docs/checkpoint-2026-11-14.md`。目录和旧状态标签保留历史含义，不能作为当前启用或实机通过的证明。

当前 Run227 为逐拍阶段摘要组，源码/回归/真实探针反汇编在 run227/。实时行每拍携带 `ST/SB`，并由发布函数追加 `Q=进入/内核调用/返回`；任意一帧即可定位提交卡点。原 80 列六行 HUD、保护拒绝与物理写入 OFF 保持，详见 docs/history/run227-live-digest.md。

当前 Run226 为实时进度组，源码/回归/真实探针反汇编在 run226/。Run225 在交接前没有 GPUE，本轮让运行时在 `device ready`、`C2 committed` 与每拍重写错误文件，HUD 一秒内可见进度与 `O/S` 计数，最终行仍含 `ST/SB/Q/W`。原 80 列六行 HUD、保护拒绝与物理写入 OFF 保持，详见 docs/history/run226-live-progress.md。

当前 Run225 为提交路径阶段诊断组，源码/回归/真实探针反汇编在 run225/。Run224 的 `O=1/0/0 L=1/1/0` 表明调度线程已唤醒但未跑完一趟。本轮打开 `SHENG_DIAG` 阶段环、导出 `ST/SB` 摘要，并给 Turnip 增加 `Q=进入/内核调用/返回` 计数。原 80 列六行 HUD、保护拒绝与物理写入 OFF 保持，详见 docs/history/run225-stage-trace.md。

当前 Run224 为调度器交接诊断组，源码/回归/真实探针反汇编在 run224/。Run223 的 `r=0 C2 S=0/0/0 H=0/0/0/0/0/0 A=0/1` 表明 nanosleep 定义生效、提交为零且无持有。本轮失败行携带 `O=handed/taken/passes`、`L=sleeps/wakes/gpuwaits`、`S=submitted`、`A=arms/parks`、`D=notifies`。原 80 列六行 HUD、保护拒绝与物理写入 OFF 保持，详见 docs/history/run224-scheduler-progress.md。

当前 Run223 为提交前持有原因诊断组，源码/回归/真实探针反汇编在 run223/。Run222 的 `r=16 C2 tl=0 fw=0 ca=0 pw=1 W=17/17/0` 表明围栏全部成功、完成跟踪从未武装。本轮失败行携带 `S=submitted/at_commit/by_waiters` 与 `H=hoststeps/gate/checks/checksignals/eventvalues/earliercommits`，并把 `nanosleep` 改为探针内直接定义。原 80 列六行 HUD、保护拒绝与物理写入 OFF 保持，详见 docs/history/run223-completion-holds.md。

当前 Run222 为完成跟踪轮询计数组，源码/回归/真实探针反汇编在 run222/。Run221 仍停在 `Committed`，而 16 秒等待使用 `Condvar` 而非 `nanosleep`，瓶颈在完成跟踪线程。本轮让失败行携带 `work_counts()` 的 `tl/fw/mw/ca/pw`，并由 Turnip 导出 `tu_fairlady_sync_counters`（`WaitFence` 调用/成功/超时、同步信号与条件等待）合并为 `W=/X=`；panic 摘要前移。原 80 列六行 HUD、保护拒绝与物理写入 OFF 保持，详见 docs/history/run222-completion-poll.md。

当前 Run221 为 `nanosleep` 剩余时间转接组，源码/回归/真实探针反汇编在 run221/。Run220 的 `SLP m=0 s=0 r=16 u=0 c=0 t=31` 表明只有带剩余时间指针的形状失败（`16=EBUSY`），而 Rust 的 `thread::sleep` 总是这样调用；本轮用 `__DATA,__interpose` 在探针进程内转接 `nanosleep`，丢弃剩余时间指针并保留 `errno`。原 80 列六行 HUD、保护拒绝与物理写入 OFF 保持，详见 docs/history/run221-nanosleep-interpose.md。

当前 Run220 为睡眠形状与跨线程 panic 诊断组，源码/回归/真实探针反汇编在 run220/。Run219 的 `SLP n=0 u=0 c=0 t=31` 说明 Mach 信号量正常，EINVAL 只可能来自标准库的 `{1s,0}` 形状。本轮分别测量四种睡眠形状，并把任意线程首个 panic 摘要追加到失败信息。原 80 列六行 HUD、保护拒绝与物理写入 OFF 保持，详见 docs/history/run220-nanosleep-shapes.md。

当前 Run219 为完成跟踪停滞诊断组，源码/回归/真实探针反汇编在 run219/。Run218 的内存预算生效后，命令缓冲 16 秒停在 `Committed` 而 `q=1/1` 表明 GPU 提交已退休。本轮让内核每次刷新重读错误文件，并由探针写入 `SLP n/u/c/t`，显示 `nanosleep`、`usleep`、`semaphore_create`、`semaphore_timedwait` 返回码。原 80 列六行 HUD、保护拒绝与物理写入 OFF 保持，详见 docs/history/run219-sleep-survey.md。

当前 Run218 为每进程内存预算组，源码/回归/真实探针反汇编在 run218/。Run217 的 `R=1/7` 是 jetsam `JETSAM_REASON_MEMORY_PERPROCESSLIMIT`，探针提交后越过自身内存上限被 SIGKILL。本轮以 `memorystatus_control(6,...)` 申请 1536 MiB 有界预算（仅本进程）、新增 `com.apple.private.memorystatus` 授权，并在退出行显示 `FP=峰值/上限`。系统 jetsam、80 列六行 HUD、保护拒绝与物理写入 OFF 保持，详见 docs/history/run218-jetsam-budget.md。

当前 Run217 为退出原因可视化组，源码/回归/真实探针反汇编在 run217/。Run216 已用阻塞 Condvar 仍在 `65bc` 收到 `X=9`，且 `op=4`(BoFree)/`kg=f` 显示已进入收尾；本轮读取 `p_exit_reason` 的 `osr_namespace/osr_code` 并显示 `GPUE X= R=ns/code`，覆盖 jetsam/guard/port-space 三类。原 80 列六行 HUD、保护拒绝与物理写入 OFF 保持，详见 docs/history/run217-exit-reason.md。

当前 Run216 为 CPU 上限击杀修复组，源码/回归/真实探针反汇编在 run216/。Run215 的 `GPUE X=9` 按 `W_EXITCODE(ret,sig)=(ret<<8)|sig` 即 SIGKILL/退出码 0，对应 `JETSAM_REASON_CPULIMIT`：100% CPU 自旋绕过不了 launchd 作业的线程 CPU 限额。本轮以 `Condvar::wait_timeout` 阻塞并以 `0x65bd/0x65be` 报告是否真阻塞；不阻塞则纯轮询。原 80 列六行 HUD、保护拒绝与物理写入 OFF 保持，详见 docs/history/run216-cpulimit-blocking-wait.md。

当前 Run215 为探针存活性确证组，源码/回归/真实探针反汇编在 run215/。Run214 在 `65bc` 后无 panic、无错误文件、无新 tick；旧逻辑一次 `proc_find` 失败即永久宣称退出。本轮保留 proc 引用直接读 `p_stat`/`p_xstat`，仅在僵尸时显示 `GPUE X=<信号/退出码>`，并去掉自旋里的 `yield_now`。原 80 列六行 HUD、保护拒绝与物理写入 OFF 保持，详见 docs/history/run215-probe-liveness.md。

当前 Run214 为阻塞睡眠故障规避组，源码/回归/真实探针反汇编在 run214/。Run213 的 panic 定位到 `std::thread::sleep` → `__semwait_signal` → Mach 信号量定时等待失败返回 EINVAL，标准库断言必须是 EINTR。本轮把 compute tick 间隔改为 `spin_wait`（Instant 预算、自旋/yield、迭代上限），其余检查点与判定不变。原 80 列六行 HUD、保护拒绝与物理写入 OFF 保持，详见 docs/history/run214-sleep-einval.md。

当前Run213为panic首因捕获组，源码/宿主Rust用例/真实签名探针反汇编在run213/。Run212的`M=65fe`说明panic已捕获但payload被丢弃；本轮以`panic-record.rs`固定缓冲记录首个panic的payload、`文件:行`与最后检查点，原hook继续写stderr，并把compute等待细分`0x65b0..0x65bb`与`0x65bc`。原80列六行HUD、像素/完成判定、保护拒绝与物理写入OFF保持，详见docs/history/run213-panic-cause.md。

当前Run212为完成等待观测与崩溃自证组，源码/回归/真实签名探针反汇编在run212/。Run211的`M=65ac`表明`commit()`已返回、失败在等待；`op=13`说明未发出fence等待，`q=1/1`说明提交已退休。本轮加六个致命信号处理器与备用栈、`CRASH s=.. m=.. pc/lr/sp/fp`错误文件、compute每秒tick`0x65b0..0x65bb`，并在探针消失且无错误文件时回显`fgpu-stderr.log`末行。原80列六行HUD、像素/完成判定、保护拒绝与物理写入OFF保持，详见docs/history/run212-wait-crash-probe.md。

当前Run211为运行期同步语义与全阶段进度组，源码/回归/真实签名探针反汇编在run211/。Run210 M6503同时表示compute入口和失败，且原轮询忽略status=0时的metal-error.txt；本轮修复Turnip PENDING假成功、WAIT_ANY吞device-lost、零数量与有限超时，fence等待移出submit_mutex，并为compute/render/import/IOSurface加有序检查点及`GPUE PROBE exited`。原80列六行HUD、像素/完成判定、保护拒绝与物理写入OFF保持；原真实库/探针/签名及旧发布物不改，详见docs/history/run211-runtime-sync-progress.md，硬件待测。

当前Run210为Native上下文/IB入口修复组，源码/80项合并固定输入与生产/参考回归在run210/。Run209 ACK成功后idle超时；按myron A8xx/13T补31词一次上下文RAW、将用户30词RAW的BOTH选择移到IB前，并加入IFPC边界。原32词上限、保护拒绝/完整预检/未知DMA保留、超时与六行HUD保持；不新增RAW期间受限GX读。原真实库/探针/签名及旧发布物不改，详见docs/history/run210-native-context-entry.md，硬件待测。

当前Run209为原生IB层级/运行期提交闭环组，源码/固定参考/生产submit和execute回归在run209/。修复额外IB列表使Turnip顶层降级的问题，拼合私有IB1、保留子IB2，补UCHE缓存入口和BOTH选择；原19词RAW/32词限制、完整预检、双线程清理/私有fence/未知DMA保留不变。Run208实测op5/IOError，具体触发原因仍待实机，原第五行GPUE RUN区分cache/RAW/idle/fence；六行HUD不变。只换boot，详见docs/history/run209-native-ib-runtime.md，旧发布物不改。

当前Run208为固定Turnip发包清单与整批预检组；源码、74项输入pin、生产函数/83组正常包及错误/形状回归在run208/。不只补70d90001，覆盖直发53个名字/52种opcode和其他辅助形式；保护/SMMU/KMD保持拒绝，整个batch任一失败不送GPU，原第五行CHK汇总最多5个不同拒绝头。真实库/探针/签名/trust/addon及旧发布物不改，详见docs/history/run208-packet-preflight.md，硬件待测。

当前Run207为真实Turnip起步控制与amble生命周期组，源码/固定Mesa与PM4输入/生产回归在run207/。Run206 kg3/cm5/5/0确认BO map已通过，b709b0002是提交前缺少计数包；本轮同时补typed控制、BR/BV amble递归快照、固定双线程清理尾，拒绝KMD类型3，保留32词raw/19词封套与未知DMA引用。旧发布物不变，详见docs/history/run207-native-control.md，硬件待测。

当前Run206为标准map2863/unmap2864的Native owner定向kobject权限组；Run205真实kr35为KERN_DENIED而非errno35。源码、原ipc_kobject/编译配方、生产decoder/owner/lease政策回归在run206/；原回调及其他拒绝码、MIG/task转换/VM检查不省略。真实Turnip/探针/签名/trust/addon逐字复用，旧发布物不变。只换boot，kg确认是否命中实际门控，硬件待测，详见docs/history/run206-native-kobject.md。

当前Run205为Turnip内部映射原始首因与短映射回收组，代码/原TU源码与编译链接输入/实际生产mapper回归在run205/。真实重编译一个ARM64 backend对象与dylib，其他566个对象/档案保持；只对泛化Vulkan device失败输出TU原始kr/阶段/长度/地址。Run204仍-5/cm0，当前根因未确认，不扩大沙箱/VM。另附同版IOKit原签名/反汇编核对，详见docs/history/run205-turnip-transport.md；旧发布物不改。

当前Run204修复Native公共BO的共享VM对象/CPU缓存属性合同，代码、IOKit定向补丁与生产函数ASan/UBSan回归在run204/。Run203已越过dlopen，现为Vulkan -5；公共BO按上游命名pageable对象prepare固定后kernel/user同WC，私有arena/import不动；仅本client map RPC检查owner/task/cache/flags并记录cm。旧发布物不改，详见docs/history/run204-native-bo.md，硬件待测；以下为历史记录。

当前Run203为已确认Turnip库mmap沙箱拒绝的定向修复组，源码/原security文件与编译配方/补丁/生产函数正反回归在run203/。仅原签名探针与固定库vnode/CDHash/private R/RW/RX获Sandbox局部例外，其他MAC/AMFI/原逐页签名不变；不禁用全局沙箱，不允许W+X。Run202照片/哈希单独追加，旧发布物不改。详见docs/history/run203-library-mmap.md，硬件待测；以下为历史记录。

Run199为当前真实Turnip／Metal离屏候选：固定源码的IR3／Vulkan／Metal runtime、Native ABI2有界HWSCHED后端、真实IOSurface逐像素验收；源码／回归／上游原件在`run199/`。硬件待测，不注册系统Metal空壳。详见`docs/history/run199-turnip-metal.md`，以下为历史发布记录。

Run198为当前多源驻留缓存补丁组，代码/回归与上游固定参考在run198/。3个源＋GOP、64MiB GPU低VA/34页表，新descriptor只有完整pin/PA向量/属性/bias/几何一致才复用，LRU只淘汰已完成源；28类worker回归，不减本地审计/提前退休/套A740 coherent。Run197追加n174/ms23/t13/5/4/r0实机证据，原发布物保持。详见docs/history/run198-surface-cache.md。

Run197为当前整帧驻留/源导入缓存/单次GPU提交补丁组，源码及真实Frame API/VM/worker回归在run197/。原32MiB图内双16MiB跨度、单583词IB/整帧fence、稳定源零页表变更，保留源RO、图变更审计/双context同步及未知DMA保留；不放大公开用户ABI权限。Run196追加n127/v127/ms318/641实机证据，原发布物不变。详见docs/history/run197-resident-scanout.md，性能待测。

Run196为当前持续GPU扫描输出补丁组：受控HFI模4096回绕/64位主机计数、严格排空/ACK、32位显示fence和提交前Busy等待，撤销64帧上限。源码/实际生产路径与257连续模拟帧回归在`run196/`，原厂/13T参考hash固定；Run195实测64帧/704band通过，证据`run195/hardware-20261108-1439.json`晚于原归档。见`docs/history/run196-continuous-scanout.md`，尚非Metal层合成。

Run195为当前系统Surface导入修正补丁组：原只读map→标准kernel任务pin，真实WB/NC缓存维护、页内bias、GPU源RO PTE与只读重复PA、失败原阶段/细因/属性；源码/生产路径回归在`run195/`。Run194首band前拒绝并回CPU，证据`run194/hardware-20261108-1351.json`追加，原编译源/boot/归档保持。见`docs/history/run195-system-surface.md`。

Run194为当前真实系统帧GPU扫描输出待测补丁组：异步Legacy offer/complete、真实descriptor逐页导入、256行分band COPY直达注册GOP、私有guard/fence、禁止提前退休、未知DMA保留，64帧后回CPU。源码/生产路径回归在`run194/`，完整边界与观察见`docs/history/run194-gpu-scanout.md`。Run193纹理/Alpha于13:07实测通过，证据`run193/hardware-20261108-1307.json`晚于冻结归档；原发布物不改。尚非Metal/Turnip层合成。

Run193为当前GPU纹理/Alpha合成待测补丁组：FGPU ABI11、SOURCE_COMMIT/COMPOSE、53词纹理IB、真实IOSurface输入、1–4层复制/裁剪/预乘source-over与独立输出BO验收；不是原填色测试或系统Metal加速。Run192资源阶段已实测通过，原发布物保持。详见`docs/history/run193-gpu-compose.md`。

Run192为当前资源/VM阶段待测补丁组：32MiB/18页下半区、四资源稳定独立IOVA驻留、动态MB级BO、当前签名拥有者只读NC映射、8程序交错12帧和全同伴内存/释放验收；FGPU ABI10。源码与本地回归在`patches/run192`，发布说明`docs/history/run192-resource-vm.md`，原Run191发布物/冻结源码/归档保持。仍非NativeAdreno ABI2/Metal/3D或系统GPU合成。

当前实测基线`run191/`：23:16照片alive61秒、L4/4、R12/12、g42/68/42、v20/8、ok1/e0/u48/0及四块2×2四色格，可变布局/pitch/XY/offset、四资源/八程序/12帧48新IB、全像素/保护区/fence/读回/CPU呈现与释放关闭通过。证据`run191/hardware-20261107-2316.json`，最大硬件导入73页，129页仍为主机测试。原boot/冻结编译源码/归档及Run190基线保持，证据晚于原归档；尚非NativeAdreno ABI2/异步队列或系统GPU合成。

当前实测基线`run190/`：持久GPU命令子分配创建时发布、稳定地址直接IB取指、不再每批暂存/清空；21:06照片g10/20/10、b8/8、v8/1、ok1/e0及4/3/2/1色带，显式WAIT双引用退休、资源释放和CPU可见测试通过。证据`run190/hardware-20261107-2106.json`，原实测boot/native字节及Run189基线保持；本次归档包含实测证据，尚非通用BO/异步队列或系统GPU合成。

当前实测基线`run189/`：20:43照片alive59秒、b8/8、q20/10/10、v8/1、ok1/p0/e0/u21/0及4/3/2/1色带。8批20个IB、10份不可变规范命令创建/复用/释放、逐分区像素、显式fence退休和CPU呈现/关闭通过。证据`run189/hardware-20261107-2043.json`晚于原归档，原boot/冻结编译源码/归档保持；非持久GPU命令BO/通用异步队列、系统GPU合成或长期稳定证明。

当前IB/可见测试实测基线`run188/`：19:16照片b8/8、v8/1、n16/16、i2/8、ok1、u21/0及四块实际可见，8轮IB/设备fence、共享页/保护区/回读、CPU呈现、释放/关闭通过。联合分层方案越过Run187首IB e212，但不认定唯一根因；非系统GPU合成/Metal/3D/长期稳定证明。原boot/编译源码/归档保留，本次证据晚于原归档。

Run187发布时实现`run187/`（后续首IB空闲检查e212失败）合并规范用户PM4验证/重定位、45词内存IB取指、显式当前设备fence与共享面可见呈现；本地回归/8对象重链/正确Run36拆包通过，硬件待测。新增b提交/栅栏计数、不加HUD行；同步受限2D，非NativeAdreno ABI2/通用异步队列或Hello GPU加速，Run186实测发布物保留。

当前可见测试实测基线`run186/`：18:03照片四块GPU完成像素经CPU复制实际可见，n16/16、i2/8、v8/1、ok1、u21/0，alive71秒。原系统copy0、未交接，交接后补绘尚未验收；不是零拷贝或系统GPU合成。原发布boot/编译源码/归档保持，本次证据晚于原归档；原Run185基线/panic/UFS失败隔离保持。

整理日期：2026-11-06。**目录存在不等于补丁启用。** 当前实测基线`run181/`通过真实用户态IOKit、八轮GPU绘制/回读/释放与关闭（c1/n8/8/ok1/u11），顺带撤回Run179 panic画布；尚非系统GPU呈现，panic回退后的实机重绘未复测。Run180已进入用户程序但IOServiceOpen被拒，CPU显示交接恢复。前驱资源基线`run176/`通过动态BO/换页/回收，`run175/`通过真实A2D像素与完成戳。
当前实测基线`run185/`已通过真实IOSurface导入与GPU直接共享页检查：14:27照片n16/16、i2/8、ok1、u21/0，创建/锁/导入/绘制/回读/释放/关闭完成。不是Metal/3D/Hello GPU合成；长期稳定与UFS超时是否解决仍未确认。原发布物保持，下一阶段转呈现链。
前驱实测基线 `run172/` 补SID1/CB1首取指前置及原厂NSH路由，已到s30/cp1/zap1/fence47505538且用户确认后续alive增长、未900e。真实CP执行通过，不是系统GPU渲染。原boot/源码归档不覆盖。
`archive/` 保留所有旧补丁、失败方案、测试及构建器，不因停用而删除。
旧构建器使用当时的路径/对象和 `parents[2]` 假设，移动后不得直接重放；需要追溯时读取
历史源码归档与迁移表，不能把它们重新套到当前内核或原始用户态。

“源码链”表示相关功能已进入当前源码快照或复用对象，不表示整份旧 patch 原样再次应用。
准确字节以 `out/current/run92/analysis/source-build.json`、`reused-link-inputs.json` 和
`archive/maintenance/retained-sha256.json` 为准；前两者保留发布时路径，通过迁移表解析。

## 当前

| 目录 | 作用 | 状态 |
| --- | --- | --- |
| `run189/` | 不可变命令资源、1–4个IB批次、分区检查、fence后引用退休与4/3/2/1图案 | 本地原路径与新生命周期/丢分区/不返回/缓存/完成隔离回归、8对象重链/拆包通过，硬件待测；q20/10/10为新目标 |
| `run188/` | 36词IB主体、15词父流线程/完成协议、空闲分支/AO/fence与80列失败行 | 实测8轮IB/设备fence/共享面检查/可见呈现/释放通过，b8/8、v8/1、ok1；非系统GPU合成或长期稳定 |
| `run187/` | 规范用户PM4/重定位、45词CP_INDIRECT_BUFFER、当前对象设备fence显式验收与共享面呈现 | 实测原BO8/8及导入2个通过，但首IB空闲检查e212、b0/0；IB完成/呈现未通过 |
| `run186/` | GPU完成IOSurface像素的内核自有快照、有界CPU可见测试带、交接后补绘 | 实测四块可见、v8/1、n16/16、i2/8、ok1、u21/0；交接后补绘未验收，非Hello/Metal/3D加速 |
| `run185/` | Mach100精确surface锁/解锁、真实IOSurface持久导入/直接GPU写入；UFS读期限支线 | 实测n16/16、i2/8、ok1、u21/0；导入/共享页检查/释放关闭通过，UFS与长期稳定未确认 |
| `run184/` | 固定签名探针IOSurfaceRoot授权、provider/client双匹配、实际创建错误 | 实测创建/布局通过、u13/35初始锁或解锁KERN_DENIED；另有UFS超时panic |
| `run183/` | persistent IOSurface页面导入、逐页映射/双TLB、私有fence/cache、有界IOKit与实际用户测试 | 实测原BO8/8，第一张makeSurface返回空、i0/0、u12/1；未进入导入 |
| `run182/` | 持久调用者页导入的独立源码准备 | 源码/测试/ARM64对象保留，无本轮boot；后续已在Run183集成 |
| `run181/` | 自有GPU端口按固定签名/原进程身份授权；回退Run179 panic画布 | 实测c1/n8/8/ok1/u11，有界用户态2D闭环通过；尚非系统GPU呈现 |
| `run180/` | 原缓存任务路径的只读RAM alias、完整SHA/签名门控、Static0/System1原静态语义 | 实测x4/0、u3/e00002e2，CPU copy6/0；进入用户程序但GPU打开被拒 |
| `run179/` | 显式CS_ADHOC签名、不可变首exec拒绝阶段；panic画布已在Run181撤回 | 实测alive206秒x12/1、c/n为0、HUD copy0；原画布保留仅作历史 |
| `run178/` | 精确IOKit缓存路径、一次性缓存任务入口、CDHash锁定的非系统启动类别、只读RAM报告 | 实测入口触发但exec EPERM，c/n仍0；随后panic照片模糊，不认定GPU调用崩溃 |
| `run177/` | 有界root IOKit ABI、真实签名用户程序、BO/填充/像素回读、RAM addon | 服务/安装/目录可见通过，但用户确认c/n/ok持续为0；自动启动未闭环 |
| `run176/` | 64KiB BO 池、真实活页表、双 context TLB 同步、A/B 同 IOVA 绘制与引用/回收 | 实机 GPUVM s10/0 n8/8、A/B 物理地址不同、ok1/p0，受控换页/回收通过；未接用户态 GPU |
| `run175/` | 按固件32词上限拆A2D为30/17词，逐片ACK/idle；统一RAW边界拒绝 | 实机s36/0、n4/4、f47320004、pxff20c0e0、ok1/p0；真实离屏2D通过，尚非系统GPU加速 |
| `run174/` | 匹配A840 gen2 CCU的四轮A2D离屏填充；原46词RAW未遵守固件上限 | 实机s34/151、n0；静态已确认长度违规；保留原产物，不重测 |
| `run173/` | 既有HWSCHED控制权上的256次单飞提交、自有槽白名单、独立完成与整页保护区检查 | 实机n256/256、f47510100、ok1、p0；连续设备写回通过，不是GPU绘制 |
| `run172/` | 新13T参考与原厂合同：NSH路由、独立SID1/CB1、数据/指令验收及四stream watch | 实机s30/cp1/zap1/fence47505538及后续alive增长、未900e；CP写回通过，不是系统GPU渲染 |
| `run171/` | 按高通hypervisor勘误禁止SMMU/TBU STR使用r31源，保留原值/宽度/DSB | 实机s26/TX/C4328/S319后仍900e，未见RAW ACK/CP执行，旧产物保持 |
| `run170/` | CPU现场PAR/物理同一性、SID2 319页转换/原TBU恢复门控及C/S计数 | 实机C4328/S319后仍900e，无RAW ACK/DMA/CP/渲染证明，旧产物保持 |
| `run169/` | 独立CM3 bit15、有界RAW队列/期限/observer和debug公平性、不可变首错立即显示 | 实机alive4/s26/TX后仍900e，未见首错/RAW ACK/CP执行；全链复盘和原固件指令实验无根因证明 |
| `run168/` | RAW/HFI有序DMB、关键路径延后绘屏、只读首故障锁存、pending失败不复位；fault策略/权限不改 | 实机alive4/s26/TX后仍900e，未见GPUF/RAW ACK/CP执行，旧产物保持 |
| `run167/` | GPU全局TTBR1/49位地址、真实空TTBR0、独立GPU虚拟池；secure/GMU/CP/ZAP不改 | 本地验证通过，但实机s26/W后仍900e；旧boot/源码归档保留，无CP执行证明 |
| `run166/` | 共用GPU/secure几何min(UBS,39)，遵守本板三级表限制；GMU32及地址/权限不变 | 本地验证通过，但实机s26/W后仍900e；原boot/源码归档保留，无CP执行证明 |
| `run165/` | CSW/页表/HFI与既有TSB窗口统一布局、提交前读回门槛；修正空执行报告 | 本地回归/真实重链通过，但实机s26/W后仍900e；修正未消除故障，无CP执行证明 |
| `run164/` | 厂商HWSCHED RAW CP、私有非缓存PAS元数据、签名ZAP及真实写回；删除AP/SQE试写 | 实机阶段26/doorbell检查点后900e，未见RAW ACK或fence；不是故障PC，旧产物保留 |
| `run163/` | 严格保护CSW绑定、真实64位地址回复、HWSCHED/KPROF/AQE/START及健康轮询 | 实机七ACK/aq1/sec1/mem10/rq10/rst0，照片alive0x26；无secure DMA或CP证明 |
| `run162/` | 真实IOKit独立分配、SHM bridge、逐页页表共享、CSW移交和SID2上下文 | 实机GPUS READY、4/4页表、319页数据、SID2/CB2，用户确认后续计时；无secure DMA或CP证明 |
| `run161/` | 专用安全数据页/共享安全页表的SCM64移交编码、状态及失败隔离 | 源码阶段；ASan/UBSan与ARM64编译通过，真实IOKit/SHM bridge/SID2未接入，无boot |
| `run160/` | 零读回117/OBS2、1秒AO/SMMU观察与不复位的真实FSR快照 | 实测OBS2/n582/fs400；新增原厂对照，仍无HALT/CP/渲染证明 |
| `run159/` | SQE只写HALT位2一次，真实前后值/RET及1秒AO/SMMU观察 | 实测ret1/ctl0/0，软件116提前拒绝并复位GMU；用户确认继续计时 |
| `run158/` | 保留前置但不写SQE，只读原值、1秒AO/SMMU观察及保守GX隔离 | 实测PRE、原值0，用户确认持续计时；原发布物保留 |
| `run157/` | SQE暂停值3及同寄存器真实前/后值、HALT位和有界观察 | 实测仍900e，无SQE-RET/读回；原发布物保留 |
| `run156/` | 只启用空ring SQE、store后RET及有界AO/SMMU观察 | 实测无首包仍900e，未见SQE-RET；原发布物保留 |
| `run155/` | 本板AP CNOC/DDR启动IB底票、fresh完成/共享RSC/失败门控 | 实测B=2后仍900e，无CP完成证明；原发布物保留 |
| `run154/` | 六个独立低GPU启动VA、commit前容量/对齐/碰撞校验 | 实测仍同一s26/W，无CP完成证据；复盘后转向AP总线合同 |
| `run153/` | GPU IDR2.UBS页表几何、HUPCF非stall策略、本板DT ACTLR核对 | 同一s26/W后再次900e，无NOTIFY/CP完成证明；原发布物保留 |
| `run152/` | 首CP命令先发布、SQE/WPTR连续写、无处理器IRQ投递关闭、GMEM保护延后 | 实机s26/W后报告崩溃，无NOTIFY或CP完成证明；原发布物保留 |
| `run151/` | 两级halt、真实空闲CB0、64保护槽和ring检查 | 实机仍在s25/W后900e；原发布物保留，不建议重复启动 |
| `run150/` | 不启用HWSCHED/KPROF/AQE，独立AP ring/真实fence/签名ZAP | 实测最后s25/W=3d02054后900e，无CP完成证明 |
| `run149/` | 显式AQE-off并保留硬件微码基址的SQE/CP-only隔离 | 实测已过START，s26/W后崩溃；新增安全及13T成功AP ring参考核查，无新boot |
| `run148/` | START非安全CSW kind4 RAM分配，原池/权限/安全边界不变 | 实测kind4通过，下一secure kind5/1007受控拒绝90，未到CP |
| `run147/` | AQE feature29/微码基址/两组管线掩码、完整固件错误解析 | 实测ack6、START kind4/33f/13f000被误拒绝90，未到CP |
| `run146/` | CP SMMU安全窗口、实际bank与RAW发布闭环 | 实测s26/W之后报告崩溃，无ACK；原发布物不改 |
| `run145/` | GPU微码RO/EXEC权限、非特权ECATS、CP忙时GX隔离 | 实测s26/TX之后900e，无ACK；原发布物不改 |
| `run144/` | GX租约、五项AHB超时、安全回读和现有末行checkpoint | 实测CP入口s26，随后报告崩溃；原发布物不改 |
| `run143/` | GX真实状态、完整191项配置写入及完整CP执行候选 | 用户确认900e；67项dump已保存，未解密PC；原发布物不改 |
| `run142/` | GPU MMU/微码/vote/OOB/Gen8.2配置/CP/ZAP/真实写回 | 实测s23/104未进入CP；旧BCR误判和写窗口缺陷在Run143修复 |
| `run141/` | START、受限RAM服务和后台健康 | 已实测ack6、5项分配/80KiB、rst0；原镜像/快照不改 |
| `run140/` | 真实SQE/slice上下文VRB及HWSCHED/KPROF/CORE | 五ACK已实测通过；三slice/ctx吻合、rst0；旧产物不改 |
| `run139/` | 命令特定ACK、队列/故障合同及HWSCHED审查 | 已实测PERF/BW双成功ACK、rst0；历史产物，无CORE/START/GX/CP |
| `run138/` | Gen8 PERF/BW表、实时command DB、受限222/475MHz单档 | 实测PERF三字ACK被本地四字要求误拒绝81；d/e未解析，历史产物 |
| `run137/` | 厂商GMU特权映射、保持数据NX、真实138页指令ECATS及失败回滚 | 实测FW/HFI/ACK通过；GPUCLK查询NO_ENTRY，历史镜像不改 |
| `run136/` | 厂商时钟先行顺序、全TCM回读与复位前FW/SMMU只读快照 | b01141516证明固件已执行；fs408/va4000/sy70063特权指令权限故障 |
| `run135/` | AO屏蔽保留UINT_MAX写入、7位有效读回核验、精确旧版反例/逐位安全拒绝 | AO/冷配置/CM3释放回读实测通过；s4/75/fw0超时后重新复位，未到HFI |
| `run134/` | NC arena对齐volatile32清零/复制/回读、HFI/VRB/trace及目标指令回归 | NC/167页/SID5实测通过；s2/74在AO回读7f误拒绝，未释放CM3 |
| `run133/` | Gen8冷配置/VRB/trace、CM3启动、HFI控制器与真实GET_VALUE应答 | 实测CPU bzero/DC ZVA panic；尚未到CM3/HFI，原镜像/快照保留 |
| `run132/` | PLL有效字段mask回读、按需23:16校准及真实硬件mask回归 | 实机s8/0、lock1、gv1、475/150配置通过；原产物保留 |
| `run131/` | 厂商USER25共享PLL投票/手动分流、AP vote等锁与父稳定检查 | 实机共享vote/lock通过；本地L_VAL冷写高字节回读误拒绝 |
| `run130/` | GMU475/HUB150、Taycan/Lucid校准/lock、共享GPLL0保护及有界RCG | 实机s2/53、软件OPMODE0拒绝，尚未写时钟；原产物保留 |
| `run129/` | 自有TCS完成门控、GIC SPI37只读禁用检查、h状态及mask模型 | 实机完整完成/清理通过，s5/0/a3/h1/1/reset1；原产物保留 |
| `run128/` | CX/MX ARC默认档、AUX index映射、fresh active ACK及共享RSC锁 | 实机地址/index和a3；s4/37超时，屏蔽通知逻辑错误，原产物保留 |
| `run127/` | 按Gen8实时AO接口读回、独立seed/live模型及旧版反例 | 实机CX/timer/162页准备通过，t1/reset1；原产物保留 |
| `run126/` | 真正生成CNTPCT MRS、Mach-O负/正回归、成对稳定PMIC身份 | 实机触控初始化/绑定通过；timer错误27来自误读播种口，原产物保留 |
| `run125/` | 安全CX初始化、CX timer与legacy GPIO1/9的AVDD布局 | 实机SCM成功，timer软件错误26；实际缺MRS，触控身份未证实，原产物保留 |
| `run124/` | Gen8 HFI/log、162页比较、常驻SID5/context、reset下指针回读 | 实机162/162、SID5附着、cfg1/reset1；触控AVDD1001失败，原产物保留 |
| `run123/` | QTB500 PA字段mask+右移、真实编码模型、失败raw/got/want单行 | 实机142/142页与清理通过；原产物保留 |
| `run122/` | QTB500专用64位fence/输入/trigger/DONE/输出，临时SID5与142页转换 | 实机fence/DONE/清理通过；PA软件解码错误，原产物保留 |
| `run121/` | 按上游SCTLR.M筛选、clear-first回读、临时SID5/142页ECATS | 实机bank20配置/清理通过；旧ARM TBU接口预检14，原产物保留 |
| `run120/` | Qcom TBU ECATS、临时精确SID5路由、142页硬件转换与完整恢复 | 实机s=4/3停在bank筛选，未进入ECATS；原产物保留 |
| `run119/` | 7段DDR、ArmSmmu4K页表、独立GPU SMMU空闲bank硬件ATOS测试 | 实机SMMU可读/4K支持；ATOSNS=1拒绝标准ATS，context未改 |
| `run118/` | GMU `gen80200_gmu.bin` 的ITCM/DTCM上传、版本回读、DDR块延迟 | 实机it=127/dt=16/m=3，版本正确；不启动GMU |
| `run117/` | GCC 地址由DTB推导、memnoc只读采样、三分支失败语义收紧 | 实机全绿（gm=88000003/a=8000000）；不做TCM写入 |
| `run116/` | AHB按`BRANCH_HALT_DELAY`语义、GCC memnoc、读-改-写使能 | 实机GCC页基址错误触发data abort；证据保留 |
| `run115/` | GPU CX GDSC与分支上电、失败回滚、宿主序列模型 | 实机GDSC上电成功、AHB判据有误；证据保留 |
| `run114/` | GPUCC只读探针、四项GPU固件嵌入、UFS首错/end保留 | 实机确认fw=4/4与GPUCC可读；本版不写GPUCC |
| `run113/` | panic先捕获再重绘、条带进度与`fb=`现场 | 实机确认完整渲染；根因仍待查 |
| `run111/` | 触控阶段/inactive重绑定诊断、A8xx四组件与固件清单预检 | 历史实测；无MMIO/上传/加速，GPU未启用 |
| `run110/` | 损坏包限速恢复、计数饱和、实际timer模型及SB退出原因 | 当前待测、离线通过；原始损坏包根因未知，GPU不接入 |
| `run109/` | v1协商尾部读长、f/n/e计数及panic原始原因优先 | 实测真实单点，后续损坏包停轮询；持续触控未通过，原快照保留 |
| `run108/` | S3910触控启动/原生13/4触点、Canoe供电/时钟、A840核查及只读采集 | 实测运行轮询0xfe，n1可能为空释放；另报panic正文未显示，原快照保留 |
| `run107/` | 原生HID/15T SPMI v8实体键、停旧采样、KEYS四行HUD | 报告实测增长，用户反馈部分关机页；触控/GPU未启用 |
| `run106/` | 上游RAM状态适配、严格门控、4行HUD；不跳Setup、不提供真实密钥操作 | 用户反馈Hello、无输入响应和动画卡；未完成Setup/输入验收 |
| `run105/` | 上游三项防闲置熄屏偏好；208项initial-var，保留合法blank | 用户反馈持续显示；未提供时长或刷新/输入验收 |
| `run104/` | 上游两项RAM服务隔离；207项initial-var源码数据，显示链不变 | 视频确认非空白锁屏及后续成功blank；上层blank原因待查 |
| `run103/` | 原生special-reply关联＋原生17 SwapEnd阶段观察 | 已实测SB→chronod/e8，CH/LA下游未识别，SW5全零，无首帧 |
| `run102/` | 保留SB/CH/LA，查询Mach2接收PID/名称和状态 | 已实测，后期receive-only/e5限制完整链定位；仍无首帧 |
| `run101/` | 保留UUID修复，跟进SB/chronod/liveactivitiesd | 已实测MC/ActivityKit/CoreDuetContext同步等待，仍无首帧 |
| `run100/` | 保留UUID修复，SB/BB/LS同代等待栈 | 已实测SB等待ChronoServices，BB/LS主线程RunLoop，仍无首帧 |
| `run99/` | 补齐生成器/打包器的原生平台UUID输入，保留PD/NE/CD | 已实测越过CD/PD旧等待，仍无首帧 |
| `run98/` | PD/NE/CD同代16帧四页；容量/固件不变 | 已分析视频，configd等待gethostuuid且ADT缺UUID输入 |
| `run97/` | SB/profiled/CF双uid，同代16帧四页；容量/固件不变 | 已分析视频，profiled等NEHelper；仍无首帧 |
| `run96/` | SB/BB/RB主线程与worker、同代16帧四页；保留扩容和14行HUD | 视频已实测阶段变化，MCProfileConnection后期等待；仍无首帧 |
| `run95/` | 4 GiB真实RAM＋1 GiB上游稀疏RAM Data，保留Run94诊断 | 扩容已实测，LS服务RunLoop；353秒仍无首帧 |
| `run94/` | 长时低频采样、FS/ACT年龄、Data空间与真实fd I/O首错 | 冻结诊断前驱，未实测；Run95完整继承 |
| `run93/` | 首帧前完整 HUD、三个真实 RPC 返回观测点 | 上轮实测/必要源码输入；Data初始化通过，live64后停止普通采样由Run94替代，无首帧 |
| `run92/` | 同版 21H461、原生17接口、匹配身份/var/trust、独立 RAM Data | 上轮实测/共用基础；旧 rc=0 不代表方法成功，HUD 门控由 Run93 修正 |

## 完整历史索引

| 目录 | 原目的 | 当前处理 |
| --- | --- | --- |
| `archive/run37/` | 初次 Linux 源码内核、平台适配、预链接 | 已撤回；保留失败记录，禁止使用旧成品 |
| `archive/run38/` | 入口/预链接与启动拼接尝试 | 已撤回；含 900e 危险方案，禁止重放 |
| `archive/run45/` | owner/root rwlock 诊断 | 历史探针，不整份重放 |
| `archive/run47/` | owner init/exec 认证规则 | 源码演进来源，当前使用签名根策略 |
| `archive/run48/` | 原始缓存签名 carrier | 源码演进来源，不恢复旧二进制替换 |
| `archive/run49/` | init/cache 加载观测 | 历史诊断，保留原始停止点 |
| `archive/run50/` | 原生双卷/union root | 源码链；新根窗口身份在 Run92 重建 |
| `archive/run54/` | iOS16 Mach registered-port 适配 | Run92 停用，原生17 MIG 替代 |
| `archive/run56/` | vnode 引用观测 | 历史探针，不宣称相关根因均已修复 |
| `archive/run57/` | keybag/reboot 观测 | 历史探针，非 SEP 实现 |
| `archive/run58/` | 原始 APFS RAM Data/ephemeral | 源码链；Run92 使用新的独立 seed |
| `archive/run59/` | 时区父目录 | 后续 initial-var 源码演进来源 |
| `archive/run60/` | watchdog 退出定位 | 历史诊断，后续由真实服务适配推进 |
| `archive/run61/` | UX exception/退出/panic 标识 | 观测源码演进来源，旧版本标签停用 |
| `archive/run62/` | watchdog service 发现/open | 源码链，后续原生服务版迭代 |
| `archive/run63/` | PMU 属性类型与紧凑 panic | 源码链，旧冗余输出不恢复 |
| `archive/run64/` | 静默 exec、降低绘屏开销 | 控制台策略演进来源 |
| `archive/run65/` | GOP/legacy 显示路径 | 显示源码链，不是完整 GPU 驱动 |
| `archive/run66/` | open/RPC/transfer 观测 | 显示诊断演进来源 |
| `archive/run67/` | UI 进程状态 | 通用 UI 观测演进来源 |
| `archive/run68/` | UI 退出原因 | 通用退出观测演进来源 |
| `archive/run69/` | UI fault/线程现场 | 共享源码 SDK 的历史来源；只保留必需 SDK/链接输入 |
| `archive/run70/` | MMU-off 对齐 | 当前源码与最终预链接均继续执行对齐验收 |
| `archive/run71/` | backboardd 异常/原始信息 | 历史诊断；固定 cache 地址必须检查 UUID |
| `archive/run73/` | 服务 home 目录 | initial-var/身份演进来源 |
| `archive/run74/` | containermanager 调用错误 | 通用异常对象留在共享依赖；旧 cache 专用解码不通用 |
| `archive/run75/` | 服务状态/依赖核查 | 历史诊断，不把 errno 51 直接认定为单一根因 |
| `archive/run76/` | container worker 采样 | 历史诊断，不能由缺样推断无工作线程 |
| `archive/run77/` | iPhone 软件身份 | Run92 被同版 iPad7,1 / J120 / pad 替代 |
| `archive/run78/` | 原版 initial-var 内容/权限 | Run92 被同版 21H461 的 205 项输入替代 |
| `archive/run79/` | XPC/Sandbox 缺失接口定位 | 历史探针；后续使用真实 Sandbox 路径 |
| `archive/run80/` | Sandbox/AppleMatch 策略支持 | 相关真实内核接口对象保留在共享依赖 |
| `archive/run81/` | 原生 watchdog/keystore 事件与配置表 | 三项既有原生对象/库保留；不导入状态替身 |
| `archive/run82/` | iOS16 display wire 转换 | Run92 移除桥对象、关闭宏，改走原生17接口 |
| `archive/run83/` | 显示时间戳诊断 | 历史观测；不能把旧 ABI 面板当原生17验收 |
| `archive/run84/` | 小范围 scanout HUD | 控制台演进来源，保留有界绘制与 panic 优先级测试 |
| `archive/run85/` | BB/SB/LS 等待栈 | 通用观测；旧 cache 固定地址不直接移植 |
| `archive/run86/` | lsd syscall/worker 采样 | 复用 syscall 对象保留；旧地址诊断受版本限制 |
| `archive/run87/` | 实际 seeding 执行线程/安装内容扫描 | 通用活动探针保留；未证明 seeding 完成 |
| `archive/run88/` | 物理窗口只读预检、写入拒绝 | Run92 保留写入拒绝；只读验收已提取为共用验证器 |
| `archive/run89/` | 候选窗口全量只读扫描 | Run92 关闭 STORE_SCAN；历史实测报告保留 |
| `archive/run90/` | 限定窗口持久 Data | 仅实测基准启用；Run92 persist=0，不打开旧 overlay |

Run72 等没有独立 patch 目录的轮次仍有 [历史文档](../docs/history/)，不虚构缺失的源码补丁。
每个历史文件的路径、SHA256、类型及所属轮次见 `catalog.json`；目录内原 README 保持历史语境。

## 非目录形式的早期补丁

`scripts/patch-fairlady-kernel.py`、`scripts/patch-run36-native4k.py` 等仍因旧 wrapper/测试引用
保留原路径，归为历史兼容工具，不是 Run92 的构建入口。早期源树副本、未采用的上游对照、
原始 .patch/.diff 及构建日志也已纳入历史源文件归档，没有因为“不再使用”而丢弃。
