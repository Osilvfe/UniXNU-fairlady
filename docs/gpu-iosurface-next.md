# Run181之后：IOSurface资源导入与呈现准备

当前[Run227](history/run227-live-digest.md)继续真实 Turnip 离屏主线：本轮只改可见性与采样频率，IOSurface 检查点与提交路径保持不变，以下为历史记录。

当前[Run226](history/run226-live-progress.md)继续真实 Turnip 离屏主线：本轮只改可见性（实时进度行），IOSurface 检查点与提交路径保持不变，以下为历史记录。

当前[Run225](history/run225-stage-trace.md)继续真实 Turnip 离屏主线：调度器卡点收敛到首次提交路径，本轮给出阶段环与 `Q` 计数，IOSurface 检查点保持不变，以下为历史记录。

当前[Run224](history/run224-scheduler-progress.md)继续真实 Turnip 离屏主线：瓶颈已缩到调度器交接与首趟推进，本轮给出 `O`/`L`/`D` 计数，IOSurface 检查点保持不变，以下为历史记录。

当前[Run223](history/run223-completion-holds.md)继续真实 Turnip 离屏主线：瓶颈已收敛到 metal2vulkan 提交前的队首持有，本轮给出 `S`/`H` 两侧计数，IOSurface 检查点保持不变，以下为历史记录。

当前[Run222](history/run222-completion-poll.md)继续真实 Turnip 离屏主线：完成线程停在 `Committed` 的原因收敛到完成跟踪的轮询与围栏可见性，本轮给出一行内的两侧计数，IOSurface 检查点保持不变，以下为历史记录。

当前[Run221](history/run221-nanosleep-interpose.md)继续真实 Turnip 离屏主线：完成线程此前因 `nanosleep` 剩余时间形状返回 EBUSY 而 panic，本轮以进程级转接修复，IOSurface 检查点保持不变，以下为历史记录。

当前[Run220](history/run220-nanosleep-shapes.md)继续真实 Turnip 离屏主线：GPU 提交已退休而运行时状态停在 `Committed`，本轮给出睡眠形状与跨线程 panic 两组证据，IOSurface 检查点保持不变，以下为历史记录。

当前[Run219](history/run219-sleep-survey.md)继续真实 Turnip 离屏主线：GPU 提交已退休但运行时状态停在 `Committed`，本轮先定位阻塞原语可用性，IOSurface 检查点与完成判定保持不变，以下为历史记录。

当前[Run218](history/run218-jetsam-budget.md)继续真实 Turnip 离屏主线：内存预算不足会让进程在提交后被 jetsam 结束，本轮给出有界预算与占用/上限读数，同时保留 IOSurface 检查点。仍需 M650f 及实际像素验收，以下为历史记录。

当前[Run217](history/run217-exit-reason.md)继续真实 Turnip 离屏主线：在保留 IOSurface 检查点的同时，把进程退出原因写入 HUD，避免继续用推断解释 `65bc` 的停滞。仍需 M650f 及实际像素验收，以下为历史记录。

当前[Run216](history/run216-cpulimit-blocking-wait.md)继续真实 Turnip 离屏主线：把等待从自旋改为条件变量阻塞，避免 CPU 上限击杀，同时保留 IOSurface 检查点与完成判定。仍需 M650f 及实际像素验收，以下为历史记录。

当前[Run215](history/run215-probe-liveness.md)继续真实 Turnip 离屏主线：Run214 的 `65bc` 停滞需要区分“退出”与“活着但卡住”，本轮用内核记录的退出状态取代推断，并保留全部 IOSurface 检查点。仍需 M650f 及实际像素验收，以下为历史记录。

当前[Run214](history/run214-sleep-einval.md)继续真实 Turnip 离屏主线：把 tick 循环改为不依赖 Mach 信号量的 `spin_wait`，保住 IOSurface 检查点并让完成轮询不再被 `sleep` 打断。仍需 M650f 及实际像素验收，以下为历史记录。

当前[Run213](history/run213-panic-cause.md)继续真实Turnip离屏主线：Run212证明提交成功后用户态等待路径panic，本轮把payload、位置与最后检查点带回HUD，并细分`65b0..65bc`。IOSurface路径`0x65e0..`保持，仍需M650f及实际像素验收，以下为历史记录。

当前[Run212](history/run212-wait-crash-probe.md)继续真实Turnip离屏主线：Run211的`65ac`把问题定位到提交后的完成跟踪，本轮以崩溃自证、每秒tick与stderr回显取代盲目增加探针。IOSurface路径`0x65e0..`保持，仍需M650f及实际像素验收，以下为历史记录。

当前[Run211](history/run211-runtime-sync-progress.md)继续真实Turnip离屏主线：保留Surface/import/私有fence与未知DMA引用，新增compute、render、host import和实际IOSurface路径的0x65a0/0x65c0/0x65d0/0x65e0段检查点，并区分探针退出与Metal错误。Run210 q=1/1只证明一份提交退休，不能当IOSurface渲染通过；仍需M650f及实际像素验收，以下为历史记录。

当前[Run210](history/run210-native-context-entry.md)继续真实Turnip离屏主线：修复BOTH-before-IB并补一次上下文/双SRAM初始化，保留Surface/import/私有fence和未知DMA引用。Run209 ACK成功但f0/1仍未完成，不能当IOSurface渲染通过。看GPUE的阶段/ao/c和GPUR q，仍须M650f及像素验收，以下为历史记录。

当前[Run209](history/run209-native-ib-runtime.md)继续真实Turnip离屏主线：修正顶层被额外封装降到IB2/子IB3的缺陷，保留不可变快照/import/私有fence及未知DMA引用；补缓存入口和运行期阶段报告。Run208 q0/0与IOError不能当IOSurface渲染已通过，仍需M650f及实际像素验收，以下为历史记录。

当前[Run208](history/run208-packet-preflight.md)成组补Turnip发包校验及整批拒绝收集，保留Surface/import/私有fence。Run207的70d90001仍在提交前，不能宣称进入Turnip IOSurface渲染；固定发包种类覆盖不等于全部shader/descriptor语义或手机执行通过。看GPUE/CHK的全部h与GPUR b/op/q，以下为历史记录。

当前[Run207](history/run207-native-control.md)先补Turnip起步命令流：Run206五次BO映射成功，但CPU快照拒绝0x709b0002，q0/0，尚未开始Turnip IOSurface渲染。新补typed控制、amble递归快照和完成前指针清理，保留原Surface/import/fence隔离；不能把已过映射当Metal/导入通过。以下为历史记录。

当前[Run206](history/run206-native-kobject.md)补齐同一Native owner公共BO的标准MIG map/unmap定向权限；Run205租约已过、映射返回0x35/KERN_DENIED，q仍0/0，尚未到Turnip IOSurface渲染。保留原Surface/import/私有fence，依kg/cm及真实提交结果验收，不把主机测试当手机通过。以下为历史记录。

当前[Run205](history/run205-turnip-transport.md)取得Turnip内部租约/MIG/映射长度与地址条件；Run204仍停device打开、q0/0，不能宣称开始shader或Turnip IOSurface渲染。保持原共享BO/import/私有fence与沙箱边界，失败看GPUE的TU摘要和GPUR；以下为历史记录。

当前[Run204](history/run204-native-bo.md)先修正Vulkan device打开时的公共BO映射：已通过Turnip加载，尚无shader提交。共享命名对象固定后统一WC，原IOSurface/host import固定页面及私有fence隔离不动。失败看GPUE/GPUR/cm，不能把旧IOSurface 2D通过等同Turnip导入通过；以下为历史记录。

当前[Run203](history/run203-library-mmap.md)先修复Run202明确的Turnip mmap沙箱拒绝，保留真实IOSurface测试；目前q0/0，没有证据表明已进入Turnip的Surface渲染。只对精确签名探针/库增加局部private映射例外，不改已有IOSurface授权或硬件VM。以下保留旧版记录。

当前[Run202](history/run202-library-load.md)先解决Turnip库装载资格与失败原因可见性。Run201仍在dlopen失败、q0/0，并非IOSurface导入新失败；保持已编译的真实渲染测试，待库装载通过后继续验收。

当前[Run201](history/run201-vulkan-device.md)保留真实IOSurface测试，但Run200尚未越过Metal device阶段，不能宣称开始IOSurface渲染。本轮GPUE固定显示真实错误摘要，配合GPUR判定下一步，不增加滚屏或放宽签名／内存校验。

当前[Run200](history/run200-native-packed-root.md)修复Native在FGPU资源测试之后仍要求早期固定计数的服务打开拒绝，并持续显示6500段早期失败／最终结果。只压缩原签名表的存储，根盘、原逐块认证和真实Surface路径不变；实机目标`M=650f E=0 b=0 q=N/N`且N>0，不宣称系统Metal合成。

当前[Run199](history/run199-turnip-metal.md)把真实IOSurface交给Metal runtime／Turnip生成shader及渲染流，Native ABI2执行后双侧核对4096个BGRA像素。不是继续复制CPU已合成帧，亦未宣称系统合成器已切换。硬件待测，目标`GPUR M=650f b=0 q=N/N`；下列保持历史发布时状态。

当前[Run198](history/run198-surface-cache.md)把最近1源缓存扩为3源驻留，候选descriptor经只读标准pin后完整核对PA/属性/bias才能复用，按上游思路避免每帧导入/映射/释放及重复范围维护。64MiB GPU低VA不扩公开资源权限，LRU和未知完成保留严格；本轮手机性能待测。

当前[Run197](history/run197-resident-scanout.md)把真实显示源的只读map/pin与GPU绑定缓存到安全换源，GOP常驻；每帧整帧IB/fence后再退休，未知DMA保留所有引用。不改变公开Surface资源上限/权限，真实缓存维护仍每帧执行。Run196持续输出n127/v127已实测，新的驻留性能尚待手机验证；以下为历史记录。

当前[Run196](history/run196-continuous-scanout.md)在Run195实机64帧/704band导入→GPU→GOP通过的基础上转持续扫描，补齐HFI12位回绕/64位主机计数、32位设备fence、严格排空和Busy处理，原pin/cache/RO源合同保持。持续模式硬件待测；尚非Metal层合成，以下为历史记录。

当前[Run195](history/run195-system-surface.md)规范化显示系统Surface而非重复探针导入；只读map/标准pin、真实WB/NC属性、页内bias与源RO重复PA。Run194实测首band前拒绝并回CPU，不将独立WB探针通过等同系统descriptor合同通过。以下为历史记录。

当前[Run194](history/run194-gpu-scanout.md)接入真实显示descriptor→GPU→GOP扫描输出试跑，关闭early-retire并保留完整源帧到全部band/fence退休。成功路径CPU不拷贝像素，最多64帧后回原CPU；真实系统层仍未切换Metal/Turnip。原Run193纹理/裁剪/Alpha合成已实测通过，证据`patches/run193/hardware-20261108-1307.json`；以下保留发布时记录。

Run193待测：[IOSurface纹理输入与GPU Alpha场景合成](history/run193-gpu-compose.md)。两张真实非均匀source面、512×384独立BO输出，1–4层完整复制/裁剪/预乘透明覆盖，源数据/保护区/目标像素/设备fence与依赖释放验收；CPU仅上传、验证及复制真实缩略图。原Run192资源/映射实测通过；仍不是系统Metal路由或零拷贝。

Run192待测：[资源/VM大阶段](history/run192-resource-vm.md)合并4资源独立IOVA常驻、动态MB级BO与只读NC用户映射。真实Surface扩大到512×384和720×1280，与两块约1MiB BO一起交错绘制、每次检查全部同伴像素/guard；资源上限1025页的主机回归与线性IPC读回通过。原Run191硬件上限73页的记录保留，本轮新范围硬件待测，仍为CPU复制呈现。

## Run191实测：Surface尺寸/行跨度与类型化渲染通过

[Run191](history/run191-resource-layout.md)由32×32扩展到真实192×96和256×256 IOSurface及不同尺寸/偏移/行padding的两个BO。23:16照片alive61秒、L4/4、R12/12、g42/68/42、v20/8、ok1/e0/u48/0及四块2×2四色格，程序0/1/0复用、12帧48新IB、全像素/前缀/行padding/尾部guard/设备fence/分段读回/CPU呈现与释放通过。最大硬件导入73页；最大129页＋私有fence仍为主机回归。原boot/冻结源码/归档保持，不要求重测同一探针；尚非零拷贝/系统GPU合成或完整NativeAdreno/Turnip接口。

## Run190实测：共享面通过持久GPU命令绘制

[Run190](history/run190-command-bo.md)不改变surface布局或导入策略；将Run189的每批暂存命令改为持久GPU地址子分配。21:06照片alive65秒、`n16/16 i2/8 b8/8 g10/20/10 v8/1 ok1 p0 e0 u21/0`及4/3/2/1色带，10次发布/20个IB/10次释放、共享页像素/保护区/设备fence/CPU呈现与关闭通过。原实测boot/native字节保持，证据`patches/run190/hardware-20261107-2106.json`；系统当时未显示交接，不据此认定显示回归。surface仍32×32/16KiB，下一步为通用资源布局和用户态合同；尚非零拷贝或系统GPU合成。

## Run189实测：多IB分区写入同一共享面通过

[Run189](history/run189-multi-ib.md)一次加入10份不可变规范命令的复用/释放、8批20个IB及逐分区像素验收；各IB写非重叠范围并完整覆盖1024像素，避免只验证最后一次覆盖。保留两张真实IOSurface/非连续页/cache/保护区、fence、CPU可见呈现及释放，原BO8轮作对照。
20:43实机照片alive59秒：`n16/16 i2/8 b8/8 q20/10/10 v8/1 ok1 p0 e0 u21/0`，四图块4/3/2/1色带实际可见，资源/批次/像素/fence/CPU呈现/释放关闭通过。证据`patches/run189/hardware-20261107-2043.json`。当时系统未显示交接，交接后补绘尚未验收。原Run189及Run188发布物保持；surface仍32×32/16KiB，不宣称通用尺寸、零拷贝或系统GPU合成已完成。

## Run188实测：IB/设备fence/可见测试通过

Run187实测原BO8/8和两个导入通过，但首IB的gpuIdle失败e212，未完成surface填充或呈现。不能把这一失败归为导入回退，也不能据212确定唯一硬件根因。
[Run188](history/run188-ib-framing.md)将同步/最终设备fence移到IB外层，36词主体经15词RAW执行；19:16实机四块实际可见、`n16/16 i2/8 b8/8 v8/1 ok1 p0 e0 u21/0`、alive60秒，8轮IB/设备完成、共享页/保护区/回读、CPU呈现及释放/关闭通过，Run187的e212已越过。
证据`patches/run188/hardware-20261107-1916.json`。当时系统未显示交接，交接后补绘/系统GPU合成/长期稳定/UFS问题未验收；原boot/冻结源码/归档与Run186基线保持，不重复同一IB/色块探针。后续转可复用命令资源/多IB提交和匹配用户态接口，而非继续电源/CP初始化排查。

## Run187发布时配置：共享surface的IB提交

[Run187](history/run187-ib-submit.md)保留Run186的实际可见基线，将8轮surface改为用户规范PM4验证/重定位、45词内存IB取指、当前对象设备fence显式验收；随后原直接共享页/保护区/回读/可见呈现/释放一并执行。原BO8轮直接RAW作为对照。
成功`n16/16 i2/8 b8/8 v8/<正数> ok1 u21/0`及四块实际可见。只换boot，本地回归/重链/拆包通过、硬件待测；不是NativeAdreno ABI2、通用异步队列或Metal/3D/Hello GPU合成，旧发布物保持。

## Run186实测：GPU产物经CPU复制可见

[Run186](history/run186-gpu-visible.md)在Run185已通过的导入之上增加八次完成快照，复制实际GPU像素到内核自有存储，经原CPU显示链画四块测试带，并在显示交接后补绘。用户surface释放后不再引用用户映射；呈现器不伪造填色。
18:03照片已实际看到蓝/浅蓝/棕/深蓝及`n16/16 i2/8 v8/1 ok1 u21/0`，alive71秒：可见测试闭环实机通过。当时原系统copy0、未交接，交接后补绘尚未验收；不是零拷贝、Metal/3D或Hello GPU合成。证据`patches/run186/hardware-20261107-1803.json`。原Run186及Run185发布物保留，不再重复导入或同一色块探针。

## Run185实机：真实IOSurface导入闭环通过

14:27照片 `GPUUSR s=5/0 c=1 n=16/16 i=2/8 ok=1 p=0 e=0 u=21/0 r=0 x=4/0`，alive0x2b（43秒）。两张真实surface、八轮GPU写入/直接共享页和保护区检查、交叉回读、解除映射/固定、释放和关闭全部通过；原八轮BO自检保留。
证据 `patches/run185/hardware-20261107-1427.json`。Run185固定为新基线，不再重复制作导入诊断版；后续主线为GPU产物呈现与渲染接口，不等于系统Metal/3D/Hello加速已完成，UFS及长期稳定仍未确认。

## Run185发布实现与Run184输入

Run184已创建surface并通过布局，但初始锁或解锁返回KERN_DENIED（u13/35），未进入导入。原框架锁走快速trap，创建所用的服务/外部方法授权并不覆盖ARM64独立Mach100门。
[Run185](history/run185-iosurface-lock.md)仅对原固定签名探针、准确当前端口/provider、lock2/unlock3及固定参数补门控；保留原GPU/导入与CPU显示，支线修正过短UFS读期限，不改panic渲染。
基线镜像 `artifacts/current/run185/UniXNU-fairlady-run185-iosurface-lock-boot.img`，只换boot；本地回归/重链/独立拆包及上述实机验收已通过，原发布物保持。

## Run183/184创建阶段记录

[Run183](history/run183-iosurface-import.md) 已集成持久pin、真实物理页、独立fence、live页表/双TLB及CIVAC/DSB，但实机n8/8、i0/0、u12/1：第一张makeSurface返回空，尚未进入导入。旧1只是自定义序号，不能据此断言具体CF或Sandbox错误。
[Run184](history/run184-iosurface-access.md)补原固定签名探针的IOSurfaceRoot/type0精确访问、实际provider/client配对及真实IOReturn，不改变其他进程/服务权限。本地通过后，实机确认创建/布局通过，但锁/解锁仍被拒。
镜像 `artifacts/current/run184/UniXNU-fairlady-run184-iosurface-access-boot.img`，只换boot，成功看 `n16/16 i2/8 ok1 u21/0`。这是资源导入/直接GPU写surface测试，不是CoreAnimation/Metal/3D或Hello GPU呈现。
以下保留Run182准备时的来源和边界，不能把旧“尚未接入”描述当作Run183现状。

## 前驱基线

Run181实测 `c=1 n=8/8 ok=1 u=11/0 x=4/0 g=7/0`：真实用户程序、IOKit、两块BO交替绘制/回读、释放与关闭通过。用户随后确认显示交接只是这次较慢。
不再重复GMU/CP/2D探针，也不把显示暂未交接当成新的GPU故障；本阶段不覆盖Run181 boot/源码快照。

## 参考核对得到的实际接口

固定参考 `Shad0w23333/UniXNU-OnePlus13T` revision `8c1829588f75490093c74d42143305d292c26114`：

1. `Adreno830/NativeAdrenoMemory.cpp::importRange/importTask` 并非只接一个IOSurface ID，而是对调用者自己的VA范围创建persistent memory descriptor、prepare并逐页取得真实物理段。
2. persistent引用用来处理CoreAnimation提前释放Shmem/解除用户映射的生命周期，不能只有短期wired UPL；上游有vm_deallocate卡死的具体记录。
3. `NativeAdrenoABI.h` 的BoImport接收address/bytes，BoMap另外完成IOVA、权限和cache约定；有BoImport不代表已经可提交GPU。
4. 原用户态sys_dcache_flush在当前路径不能被假定成完整跨映射cache维护；上游实现专门处理导入页面的缓存别名。不能靠volatile、DSB或读回模拟代替真实clean/invalidate。

参考的是资源/授权合同，不复制A830的AP ring、电源、频率、SMMU策略或寄存器常量；本机保持A840v2 HWSCHED/NSH/SID所有权。

## Run182源码准备记录

`patches/run182/GpuTaskImport.{h,cpp}` 实现固定16KiB、当前task、四页真实物理段与persistent可写pin；拒绝无效长度/地址/物理页、重复页、只读prepare失败、跨task、kernel task和物理位宽不匹配。
失败路径配对complete/release；有在途引用禁止解除固定，未知完成或complete错误保留隔离资源。状态必须留在受控session槽位内，未来接入时由同一锁串行化，禁止复制后双重释放。
实际生产源码ASan/UBSan模型与21H461 ARM64编译通过，记录：`out/current/run182/analysis/import-preparation.json`。仅源码准备，尚无Run182 boot或实机import证明。

## 接入前必须一起处理的边界

- **非连续页与同步：**当前 `GmuMemory.cpp::FairladyGpuBoView` 用 `gpuVm.physical + first*4096` 访问私有连续池。导入页必须按真实segment更新live页表，完成两个context TLB同步，不能直接套此物理加法。
- **fence不属于用户surface：**现有 `GpuFillSeq.h::gpuFillLedger` 检查整个私有16KiB：前4KiB像素、其余保护区/完成戳；`FairladyGpuBoView`把+8192当作memptrs。导入IOSurface时不得向surface后部偷偷写fence或要求其余像素为0，设备完成戳和保护区须留在独立内核页。
- **cache与所有权：**保留用户surface的CPU cache属性，按真实方向维护页面，设备完成且TLB解除后才归还CPU。descriptor prepare/complete不被单独当作GPU cache闭环证据。
- **有限ABI：**只给已固定身份探针增加导入与受控填充，不开放任意PM4、任意物理页或系统进程的全局Sandbox grant；保留已通过的原BO分配路径。
- **真实surface验收：**用户创建32x32、明确像素格式/rowBytes/allocSize的IOSurface；导入其自身地址，逐像素核对非零/变化的GPU结果与未触碰区域，再经原显示链呈现；不能把CPU回读后拷贝标成零拷贝GPU合成。
- **呈现不是3D：**IOSurface导入/填充即便通过，接通Hello还需匹配的用户渲染接口、合成器路由和A840 shader/3D支持；不发布假的AGXAccelerator/MetalPlugin让系统错误选路。

Run183集成的非连续页/私有fence/cache/有界IOKit/真实用户测试，经Run184/185补全访问合同后已实机通过。下一阶段转呈现链与渲染接口，系统合成和3D仍需单独验收，不再等待或重复导入探针。
