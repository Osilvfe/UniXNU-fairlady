# Run172之后：从真实CP执行到系统渲染

当前[Run227](history/run227-live-digest.md)：上一轮的实时行可用但关键行易错过，本轮把阶段摘要与提交计数放进每一拍，以下为历史记录。

当前[Run226](history/run226-live-progress.md)：上一轮在交接前看不到 GPUE，本轮改为等待期间实时发布设备就绪、提交与逐秒计数，便于在任何显示窗口内观察，以下为历史记录。

当前[Run225](history/run225-stage-trace.md)：Run224 证明调度线程被唤醒却没跑完一趟，本轮用阶段环与提交路径计数确定卡点在提交前、驱动调用内还是调用之后，以下为历史记录。

当前[Run224](history/run224-scheduler-progress.md)：Run223 证明提交为零且没有持有原因，本轮用调度器交接/推进计数把“没交出批次”“线程没跑”“趟跑了没提交”分开，以下为历史记录。

当前[Run223](history/run223-completion-holds.md)：Run222 证明围栏正常而完成跟踪从未武装，本轮把提交计数与六项队首持有原因写进失败行，定位批次卡在提交前还是提交后，以下为历史记录。

当前[Run222](history/run222-completion-poll.md)：Run221 证明 16 秒等待走 `Condvar`、且提交已退休，本轮把运行时完成跟踪计数与 Turnip 围栏等待计数并入失败行，直接定位轮询是否发生、围栏是否被观察到，以下为历史记录。

当前[Run221](history/run221-nanosleep-interpose.md)：Run220 证明只有带剩余时间指针的 `nanosleep` 形状失败（`r=16`），本轮在探针进程内转接 `nanosleep` 丢弃该指针，让完成跟踪线程恢复睡眠，推动命令缓冲离开 `Committed`，以下为历史记录。

当前[Run220](history/run220-nanosleep-shapes.md)：Run219 证明 Mach 信号量可用，本轮把问题收敛到 `nanosleep` 的参数形状，并让失败信息携带其它线程的 panic 摘要，以便定位完成线程。仍待手机确认 compute 是否完成，以下为历史记录。

当前[Run219](history/run219-sleep-survey.md)：内存问题解决后暴露出完成跟踪停滞（`Committed` 16 秒、`q=1/1`）。本轮用 `SLP n/u/c/t` 自检直接测出 `nanosleep`/`usleep`/Mach 信号量各自状态，为修复运行时等待线程提供依据，以下为历史记录。

当前[Run218](history/run218-jetsam-budget.md)处理 Run217 确认的死因：`R=1/7` 是每进程内存上限，与等待方式无关。探针改为申请 1536 MiB 有界 jetsam 预算并显示 `FP=峰值/上限`，仍待手机确认 compute 是否完成，以下为历史记录。

当前[Run217](history/run217-exit-reason.md)把 `65bc` 处的击杀原因交给内核自己回答：读取 `p_exit_reason` 的命名空间与代码并显示在 `GPUE`，从而区分内存、CPU 上限、端口空间与 guard/JIT 违约。仍待手机确认 compute 是否完成，以下为历史记录。

当前[Run216](history/run216-cpulimit-blocking-wait.md)解决 Run214/215 的真实死因：不是探针崩溃，而是 100% CPU 自旋触发 `JETSAM_REASON_CPULIMIT` 被 SIGKILL。等待改为条件变量阻塞，并报告是否真的阻塞。仍待手机确认 compute 是否完成，以下为历史记录。

当前[Run215](history/run215-probe-liveness.md)先确证 Run214 的“消失”究竟是什么：以内核保存的 proc 引用读 `p_stat`/`p_xstat`，只在僵尸时报告退出状态，避免把一次查表失败当成进程死亡；自旋也已不再使用 `yield_now`。仍待手机判定 compute 是否完成，以下为历史记录。

当前[Run214](history/run214-sleep-einval.md)处理 Run213 暴露的阻塞睡眠故障：`std::thread::sleep` 在本用户态必定 panic，本轮以 `spin_wait` 替代，让 compute 轮询能真正跑满等待窗口，从而判断完成通知是否到达。仍待手机验收，以下为历史记录。

当前[Run213](history/run213-panic-cause.md)拿到Run212被丢弃的panic根因：固定缓冲记录首个panic的payload、位置与最后检查点，并把提交后等待细分到`65b0..65bc`。宿主Rust用例与真实归档验证通过，仍待手机确认compute是否验收，以下为历史记录。

当前[Run212](history/run212-wait-crash-probe.md)处理Run211暴露的下一步：提交成功后探针在完成等待中无错误文件地消失。探针现在自证致命信号与PC/LR，compute等待改为每秒tick，内核在无错误文件时回显stderr末行；仍待手机确认compute是否验收，以下为历史记录。

当前[Run211](history/run211-runtime-sync-progress.md)修复运行期同步语义并把compute/render/import拆成有序检查点，解决Run210的M6503既可能是入口也可能是未报告失败的问题；status=0时也读取Metal错误，探针退出单独显示。同步回归与真实签名探针反汇编通过，仍待手机shader/Metal验收，以下为历史记录。

当前[Run210](history/run210-native-context-entry.md)将BOTH选择真正移到RAW进入IB之前，并补原生owner的上下文计数/时间戳/资源表及双SRAM初始化/完成等待。Run209 s4/t0/ack0/i4/f0/1确认是运行期idle停滞，不是预检；不能把x0当作核心无故障。31词KMD与30词用户入口逐词对照实际A8xx参考通过，仍待手机shader/Metal验收，以下为历史记录。

当前[Run209](history/run209-native-ib-runtime.md)修复已确认的额外IB层：Turnip顶层重新保持IB1、子IB2，补UCHE入口维护/双线程选择和私有根逐词封装证明。Run208无CHK、op5/e00002ca、q0/0；cache/RAW/idle原来同码，尚不能据此认定shader已执行或锁定实际原因。新GPUE RUN给出阶段与传输/idle/fence，主机验证不等于手机Metal通过，以下为历史记录。

当前[Run208](history/run208-packet-preflight.md)从逐包修复转为成组预检：固定Tu常量直发的53个名字/52种opcode逐项分派/正常样例，补查询、传输、计算与绘图辅助包，保护项仍拒绝。错误可安全解析时继续走完整批，原第五行CHK汇总最多5个不同拒绝头；任一失败都不发送GPU。Run207仍q0/0，shader/Metal未验收，以下为历史记录。

当前[Run207](history/run207-native-control.md)以Run206 kg3/cm5/5/0确认映射已过；b709b0002来自提交前校验器缺少BV/BR计数包。按实际Mesa同时补有类型的起步控制和BR/BV amble递归快照、fence前双线程清理，KMD/未知字段仍拒绝。重点看b/op/q，真实shader/Metal仍待实机；以下为历史记录。

当前[Run206](history/run206-native-kobject.md)针对Run205真实kr=0x35/KERN_DENIED，在原策略回调之后补原签名探针/Native owner/有lease公共BO的标准map2863与unmap2864权限，原MIG/VM检查保留。kg确认门控是否命中，cm确认映射，仍待真实shader提交；本轮复用真实库，不改硬件。以下为历史记录。

当前[Run205](history/run205-turnip-transport.md)不把Run204 cm0/0/0当作映射函数已执行或没有调用：真实重编译Turnip Darwin backend并输出原始lease/MIG返回值与映射后置条件，修复短成功映射的回收顺序。当前Vulkan -5具体根因仍待测，未改变GPU VM/硬件或全局沙箱，以下为历史记录。

当前[Run204](history/run204-native-bo.md)修正公共BO的CPU映射合同：Run203真实库已加载，失败移至Vulkan -5且q0/0。按上游命名对象prepare固定页、kernel/user统一WC，并记录实际map RPC结果cm；保留私有arena/import、原VM/沙箱/签名边界。尚未通过真实shader或系统Metal，以下为历史记录。

当前[Run203](history/run203-library-mmap.md)处理Run202已证实的库映射Sandbox拒绝：原签名探针与固定Turnip vnode/CDHash/private R/RW/RX局部授权，其他MAC/AMFI和原逐页签名不动。仍需真正进入Vulkan并完成M650f/E0/b0/q=N/N，不能将Note或装载通过当作Metal渲染。以下为历史发布记录。

当前[Run202](history/run202-library-load.md)处理已证实的Turnip动态装载失败：加载前核对实际签名库完整性，GPUE提取首个tried路径的真正原因；LIB错误带原安装计数。尚未进入Vulkan，不猜改电源或取消验证，真实Metal资格待测。

当前[Run201](history/run201-vulkan-device.md)针对Run200明确的device阶段6501／q0失败，先闭环真实dyld／nmb错误采集；不将Note成功当作Vulkan成功。另按实际CNT与64位语义修复寄存器回写BO范围，保留压缩空间与所有页表／权限／隔离边界。实机Metal渲染待测。

当前[Run200](history/run200-native-packed-root.md)修复Native入口误用初始自检固定generation/sync计数和GPUR被扫描行遮挡的问题，原签名表无损压缩为后续驱动腾出约4.16MiB预链接空间。目标`M=650f E=0 b=0 q=N/N`且N>0；仍需真实Turnip／Metal离屏实机验收，未接系统合成器。以下保留历史发布时记录。

当前[Run199](history/run199-turnip-metal.md)进入真实编译器／用户态渲染阶段：Turnip／IR3／metal2vulkan与Native ABI2有界HWSCHED后端、Metal计算／绘制／host import和真实IOSurface逐像素验收候选，目标`GPUR M=650f b=0 q=N/N`。硬件待测，系统插件／多客户端VM／合成器路由尚未接入。Run198已实测三源缓存命中及10ms扫描worker样本，不能当作UI FPS。以下为历史记录。

当前[Run198](history/run198-surface-cache.md)参照最新上游的存活Surface导入复用/维护去重，采用3源＋GOP/64MiB准备图、严格物理backing核对和有界LRU，保留全部实际图变更审计与整帧栅栏。Run197实测n174、worker23ms、t13/5/4/r0，性能仍待优化；新缓存及64MiB图硬件待测，尚非系统Metal合成。

当前[Run197整帧驻留/单次提交](history/run197-resident-scanout.md)替换逐band临时映射：源缓存/GOP常驻、全帧一个IB/fence、真实分项worker时间；图变更审计与未知DMA保留不删。Run196照片n127/v127但worker318ms，已证明持续输出而非流畅帧率。Metal/Turnip系统图层路径仍待接入，以下为历史记录。

当前[Run196持续扫描输出](history/run196-continuous-scanout.md)补齐真实64帧试跑后的HFI回绕/32位设备fence与排空/ACK合同，不简单删除计数上限。Run195实机64帧/704band闭环通过，实际系统源为WCOMB；本轮持续模式/回绕待测，新增worker毫秒值指导后续映射/导入优化。Metal/Turnip系统层合成仍未接入，以下为历史记录。

当前[Run195](history/run195-system-surface.md)修正真实系统Surface导入：原只读map→标准kernel任务pin，区分WB/NC缓存、保留bias、只读共享PA和GPU RO PTE。Run194首offer到达但首band前参数无效，CPU回退正常，尚未证明GPU扫描输出；新HUD保留失败原阶段/细因/属性。以下为历史发布记录。

当前[Run194真实系统帧GPU扫描输出试跑](history/run194-gpu-scanout.md)：复用已链接Legacy异步offer/complete，真实系统Surface→分band GPU COPY→GOP→原swap退休，成功路径无CPU像素复制；最多64帧后回原CPU，未知DMA保留源与swap。观察GPUD n/v增长。原Run193纹理/Alpha于13:07实测通过，证据`patches/run193/hardware-20261108-1307.json`。这一步仍不是Metal/Turnip接入或Hello层GPU渲染；以下是各版发布时记录。

Run193待测：[真实纹理/Alpha合成阶段](history/run193-gpu-compose.md)已实现类型化SOURCE_COMMIT/COMPOSE、TPL1纹理读取、裁剪、预乘source-over、独立输出BO与显式WAIT/实际像素验收，CPU不写合成目标。四帧/10新IB，累计36/54/36；原Run192资源阶段12:35实测通过。下一缺口仍是NativeAdreno ABI2/Turnip/Metal和系统合成器路由，而非再扩大色带或注册空壳。

Run192待测：已推进完整资源/VM阶段——4资源稳定独立IOVA同时驻留，动态MB级BO、私有fence隔离、只读NC用户映射、8程序交错12帧、全部同伴像素/guard检查和线性分段读回。原64KiB共享池/固定IOVA限制不再用于通用资源（旧回归保留）；容量为32MiB VA、4×8MiB槽、1025页资源。详见[Run192](history/run192-resource-vm.md)。FGPU ABI10仍不等于NativeAdreno ABI2；没有Turnip/Metal/shader或系统合成加速。

当前实测基线 [Run191 可变布局与类型化渲染通过](history/run191-resource-layout.md)：23:16照片`L4/4 R12/12 g42/68/42 v20/8 ok1 p0 e0 u48/0`及四色格，四布局/二维pitch/XY/offset、8程序0/1/0复用、12帧48新IB及全资源/保护区/fence/CPU呈现与关闭通过。最大硬件Surface为256×256/73页，129页仍为主机测试；原发布物不覆盖，不重复同一探针。仍有界串行完整矩形覆盖，BO共享原64KiB池（用户分配≤60KiB含guard），不是完整NativeAdreno ABI2或生产级多任务异步队列。后续转大BO/通用VM地址空间、A840v2用户态驱动和系统渲染路由，不发布空壳插件代替这些工作。

当前实测基线 [Run190 持久GPU命令直接取指通过](history/run190-command-bo.md)：21:06照片`g10/20/10 b8/8 v8/1 ok1 p0 e0 u21/0`，原已映射分配第三页的16个256字节槽、创建时一次发布、8批20个IB直接稳定地址取指、WAIT后双引用退休/释放及CPU呈现通过。批次不再复制/清空命令主体，无新SMMU图或安全改动；不是通用尺寸BO、多任务异步队列或Turnip/Metal/系统GPU合成。原Run190实测字节/Run189基线保留，不再重复同一探针，后续转通用资源尺寸/布局和匹配A840v2用户态提交合同。

当前实测基线 [Run189 命令资源/多IB批次通过](history/run189-multi-ib.md)：20:43照片alive59秒、`q20/10/10 b8/8 v8/1 ok1 p0 e0 u21/0`及4/3/2/1色带。8批20个IB、10份CPU端不可变命令资源创建/源区覆盖后复用/释放、完整分区像素、显式fence退休和CPU可见测试通过。原Run189及Run188发布物保持，不再重复同一探针；后续转通用资源尺寸、真实GPU命令BO/提交合同与匹配A840v2用户态接口。尚非持久GPU命令BO、异步通用队列、系统GPU合成或长期稳定证明。

当前IB实测基线 [Run188 IB/设备fence/可见测试通过](history/run188-ib-framing.md)：19:16照片四块实际可见，`n16/16 i2/8 b8/8 v8/1 ok1 p0 e0 u21/0`，alive60秒。36词主体/15词父流的8轮IB、设备完成、共享页/保护区/回读、CPU呈现及释放/关闭通过，Run187的e212已越过；联合分层方案通过，未单独隔离线程同步/完成戳/WFI的唯一因果。原发布物保留，不重复同一探针；尚非NativeAdreno ABI2/Turnip/Metal/3D或系统GPU合成。

Run187发布时配置 [Run187 IB提交与显式设备fence验收](history/run187-ib-submit.md)：8轮surface使用45词内存IB，由5词RAW信封执行；同时落实用户规范PM4逐词验证/重定位、旧fence/跨session拒绝、设备fence验收前禁止读/呈现/重用/释放、未知DMA保留资源。原BO与可见呈现验收保持，成功增加`b8/8`。本地回归/真实重链/拆包通过，硬件待测，仍是同步受限2D，不是完整NativeAdreno ABI2或Metal/3D。

当前可见测试实测基线 [Run186可见测试带](history/run186-gpu-visible.md)：18:03照片四块蓝/浅蓝/棕/深蓝实际可见，`n16/16 i2/8 v8/1 ok1 u21/0`，alive71秒；GPU → 真实IOSurface → 内核完成快照 → **CPU复制显示**已闭环。当时系统copy0、未交接，交接后补绘尚未验收；不是零拷贝、Metal/3D或系统合成器GPU加速。证据`patches/run186/hardware-20261107-1803.json`，原发布物保留。

当前实测基线 [Run185 IOSurface导入闭环通过](history/run185-iosurface-lock.md)：14:27照片 `n16/16 i2/8 ok1 u21/0`，两张真实surface的GPU写入、用户直接共享页/保护区检查、交叉回读、释放/关闭全部通过；原BO路径保持。证据 `patches/run185/hardware-20261107-1427.json`，原发布物不覆盖。

下一阶段转向匹配用户渲染接口、surface尺寸/格式扩展与真实提交合同，不再重复CP/BO/导入或同一色块诊断。CPU复制的可见测试通过不能称作零拷贝合成或Hello GPU加速；Metal/3D、系统合成器接入和长期稳定仍需单独验收，也不认定UFS超时已解决。

## Run186之后：系统接入的实际缺口

本地固定13T参考`8c1829588f75490093c74d42143305d292c26114`的`Adreno830/README.md`明确走Metal→metal2vulkan→Turnip→NativeAdreno ABI2。`NativeAdrenoABI.h`要求BoAlloc/BoMap/BoCpuMap/BoImport、Submit的IB列表、WaitFence、DeviceInfo和队列等真实语义；`NativeAdrenoAccelerator.cpp`提供原IOAcceleratorES发现/插件接口，不能只拷贝注册壳。

本机`patches/run186/GpuUserWire.h`是**不同的FGPU ABI4**：固定32×32像素、16KiB导入、受控fill/read/present，且内核底层仍由至多32词的HWSCHED RAW包驱动。它不是把版本号改成2、注册MetalPluginName或搬来13T的AGXAccelerator就能兼容的接口；仍缺安全的通用IB提交/完成与资源合同、匹配A840v2的Turnip用户态及系统插件集成。

Run187在这些缺口上先实现受控CP_INDIRECT_BUFFER及设备fence验收，解决完整45词流不能直接塞入32词RAW的传输边界；不声称多IB资源、异步队列、通用尺寸或Turnip接口已经完成。
后续继续在不发布空壳系统加速器、不改变HWSCHED/SID/安全所有权的前提下落实匹配的资源/提交后端及受控验证，再接入原插件和合成器。不能直接放开任意PM4、套A830 AP ring或把CPU测试带包装成系统GPU加速。

当前实测基线 [Run181](history/run181-gpu-open.md)：23:27照片确认 `c1 n8/8 ok1 u11/0 x4/0 g7/0`，真实用户进程已完成IOKit、两块BO交替八轮GPU绘制/回读、8192像素验收、释放/Finish/关闭。后续主线转向IOSurface/合成呈现与渲染接口，不再重复CP或用户态2D自检；尚不是Metal/3D/Hello GPU加速。
本版按13T参考只对已固定签名/root/原PID与uniqueid/执行vnode匹配的探针开放自有FairladyGpu2D/type0，顺带撤回Run179 panic画布。原panic原因未知，回退后的实机panic重绘未复测。
Run180实测已完成exec并进入用户程序，停在IOServiceOpen NotPermitted（u3/e00002e2）；CPU显示交接已恢复copy6/0。Run181本地测试/重链/拆包与用户态2D实测通过，不据37秒照片认定长期稳定。
用户后续确认Run181在1xxs后发生显示交接，仅此次较慢；不为此继续增加显示诊断镜像。[IOSurface接入说明](gpu-iosurface-next.md)保留Run182准备、Run183集成及实机创建失败记录，Run184继续修复。
前驱Run178修正实际用户程序启动：21H461 launchd使用签名任务缓存，系统LaunchDaemons union本身不会触发新程序；同时修正IOKit目标缓存路径。
首次root DumpPanic缓存任务定向到已签名RAM探针，确切CDHash约束下纠正该程序的启动类别，正常MAC/签名路径保留；报告读回原HUD。实机尚待验收。
Run177已实现有界IOKit/BO/填充/读回及真实用户C程序，但用户确认 `c/n/ok` 不变，不能宣称用户程序或加速已成功。

当前实测资源基线 [Run176](history/run176-live-vm.md)：已实现受控内核 BO 池、共享双 context 根图的实际增量更新、
同 IOVA 的 A/B 物理换页与八轮 A2D 绘制验收、引用/撤映射/回收；本地生产适配层和故障回归通过。
20:32照片已确认 `GPUVM s10/0 n8/8 A8da0f6000 B8da0fa000 ok1/p0`，受控动态资源/VM 实机通过，alive=7秒，不认定长期稳定。
有界用户态ABI已在后续Run181实测闭环；shader/3D和IOSurface/呈现尚未接入，不能称为通用GPU服务。

2026-11-06。Run172已实测`s=30/0 cp=1 zap=1 fence=47505538`，用户随后确认alive继续增长、未进入900e。
固定基线为`artifacts/current/run172/UniXNU-fairlady-run172-lpac-nsh-boot.img`，
SHA256 `0df8936df0a992ce17e582004f78b4ecf058e684ac8669a987f548288fe2d6c6`。
不覆盖其源码、测试、构建器、boot和原归档；不为拆分SID1/NSH因果要求用户重跑旧900e版本。

## 已闭环与尚未闭环

| 层 | Run172证据 | 还不能宣称 |
| --- | --- | --- |
| 电源/GMU/HFI/SMMU | 已越过全部启动门控 | 完整DVFS/休眠恢复或所有DMA场景健康 |
| 命令处理器/安全启动 | CP初始化、ZAP、安全退出以及真实device-written fence通过 | 保护CSW独立DMA、长期稳定 |
| 绘制 | 目前只有CP_MEM_WRITE，不是像素着色 | 2D/3D渲染或Hello加速 |
| 用户态/呈现 | Run172未新增GPU服务或驱动接口 | Turnip/Metal/IOSurface/GOP交接已接通 |

此前零帧、Hello与触控均仍属于原CPU显示链，不能把出现画面当作GPU渲染里程碑。

## 接入顺序与验收

1. **可复用提交与完成接口。**在已通过的HWSCHED RAW控制权之上先落实串行提交、序列/完成计数、
   有界等待及不可变首错；用多次递增且仅设备能写出的哨兵确认不是旧值。RAW引导接口只服务受控自检，
   不能直接作为允许用户任意PM4/地址的IOUserClient接口；不混入AP ring的SQE/WPTR写入。
2. **真实资源/VM生命周期。**现有普通GPU图在首次激活后冻结，激活后分配会被拒绝。
   需实现可审计的真实映射更新、CPU cache发布、GPU TLB同步、在途引用及静止后的回收，
   才能接BO分配/导入。不能只发布myron的ABI壳或用伪成功绕过冻结门槛。
3. **用户态GPU绘制闭环。**对照新13T驱动及myron的native17/Turnip/Metal接口，
   核验A840v2支持的用户态与真实内核ABI，再在离屏缓冲完成一次可校验的填充/绘制及完成栅栏。
   CP写入常量不是绘制；shader/渲染命令必须来自匹配的编译器与硬件合同，不猜A830寄存器包。
4. **IOSurface到现有显示。**确认离屏结果后再接真实surface导入/同步/呈现，并用非零、变化的GPU绘制帧，
   加上实际提交/完成/呈现计数证明backboardd/系统在使用GPU；保留CPU回退，未验收前不删除关键首错/panic路径。

这是后续实现与验收顺序，不是承诺以上接口已经完成，也不估计还要几个镜像即可实现系统加速。
非必要的旧电源/转换诊断可在后续版本收敛到既有HUD，保留当前执行阶段、首错及真实完成计数，不加滚屏。

## Run173提交闭环已实测

[Run173](history/run173-serial-submit.md)实现第一项的受控内核子集：复用原HWSCHED RAW传输，
256次单飞、逐次不同槽值、真实ACK/idle/设备写回与完整记录验收；整轮结束后停止发送，继续健康/记录检查。
命令仅允许既有fence页中的固定槽与值，不能提交任意PM4、任意地址，也没有新增BO/动态映射或用户接口。
本地模拟固件通过两次命令环回、一次ACK环回和异常/隔离回归；19:11照片已确认实机256/256、f47510100、ok1、p0。
因此它是提交与完成的基础，不是通用渲染队列或第二至四项已经完成；后续仍需资源/VM及匹配的真实绘制链。

## Run174离屏像素引擎候选

为快速验证真实像素引擎，[Run174](history/run174-2d-fill.md)先复用既有静态映射的闲置AP缓冲，
不等待完整动态BO/VM实现：四轮A2D R32_UINT填充、不同颜色、CACHE_CLEAN设备完成戳和逐像素/全页保护区验收。
按匹配的A840 gen2/18MiB GMEM布局计算CCU，不复制13T的A830常量；缩短重复CP自检至8次。
仍只有受控内核流，不是通用用户提交、动态资源/VM或Turnip/Metal/IOSurface接入，尚待本机硬件实测。

Run174实测首条2D请求s34/151。已确认其46词RAW超过原固件32词上限，先前模拟固件遗漏该边界。
[Run175](history/run175-2d-chunks.md)按PM4完整包边界拆为30/17词并逐片ACK/idle，另执行原Thumb入口边界回归；发布时像素引擎尚未验收，后续实测如下。

19:46实测更新：Run175的四轮实际A2D填充、4096像素结果、CACHE_CLEAN设备完成戳和保护区验收通过（s36/0、n4/4、ok1/p0）。
保留该版为像素引擎基线，不再重复CP/2D受控自检；后续工作是动态资源/VM、匹配的用户态GPU接口与IOSurface/显示呈现。
仍未执行用户态shader/3D，不以该单张alive8秒照片认定系统加速或长期稳定。

## 参考边界

- 新13T：`Shad0w23333/UniXNU-OnePlus13T`，固定`8c1829588f75490093c74d42143305d292c26114`；
  已有作者实机运行记录，但其A830 AP ring不能直接替换本地A840v2 HWSCHED所有权。
- myron/a8xx：固定`5bbeb3b8d049a637a595090319835a49e58a8b56`；可参考ABI、ring、内存及用户态合同，
  必须与本地真实后端逐层衔接，不能整体套用A740/sheng电源或GMU常量。
- 本机`../NativeAdreno-fairlady/`仍含Run111阶段的旧预检说明，不能把它视作Run172的现状或直接可发布驱动。
  当前可执行基线以本项目Run172组装源码、构建清单和实测记录为准。
