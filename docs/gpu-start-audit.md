# Fairlady：从START到可用GPU渲染

最新实测[Run175](history/run175-2d-chunks.md)：s36/0、n4/4、设备戳47320004、像素ff20c0e0、ok1/p0，alive8秒。
实际A2D离屏像素和CACHE_CLEAN完成通过，不只是CP写回；3D、动态BO/VM、用户态GPU及屏幕呈现尚未通过。
修正RAW固件32词上限、拆30/17词后实测通过；电源/内存启动合同不变，不重复旧失败版。
Run173的256次独立设备写回与全页记录/保护区已于19:11照片实测通过，alive31秒；没有更晚存活观测。

最新实测[Run172](history/run172-lpac-nsh.md)到达`s=30/0 cp=1 zap=1 fence=47505538`，
用户随后确认alive继续增长、未进900e；首CP/签名ZAP/安全退出/真实设备写回通过，作为新的CP可执行基线。
SID1与NSH同版联合修改，不能据此独立认定唯一根因；不是长期稳定、2D/3D或系统GPU渲染证明。
后续转向[提交/VM/用户态与呈现闭环](gpu-render-next.md)，不再停留在重复SQE/900e对照。

本版的新13T参考明确SID1可属于SQE启动依赖，而非仅LPAC队列功能。
本版按SM8850合同配置独立SID1/CB1、完整数据/微码指令转换门控，并补S2CR的原厂NSH位；
不开LPAC队列，不改owner/签名/PTE/频点。新回归/真实重链/Run36拆包及后续真实CP写回通过。

[Run171](history/run171-smmu-store.md)已确认s26/TX、C4328/S319后仍900e，r31修正未消除失败。

[Run170](history/run170-memory-preflight.md)已实测C=4328、S=319后仍900e，CPU实际AT/PAR/物理同一性和SID2转换/恢复门控通过。
没有RAW ACK/CP执行证明；不再把这两项未验收列为当前缺口，也不将它们当secure DMA/XPU证明。

最新[Run169](history/run169-async-fault.md)已实测仍900e：alive4/s26/TX后未见GMUC/GPUF、RAW ACK或CP执行证明。
[全链路复盘](history/run169-full-chain-review.md)重跑53次冻结回归并以九组原固件指令输入验证高位地址传递，
未找到已证实硬件根因；Run170补CPU现场属性/物理同一性与SID2转换的验收缺口，不改CP常数试错。
异步首错、有界等待等软件修复仍保留，不把“没有故障行”解释为SMMU/XPU正常。
Run168实测alive4/s26/TX后仍900e；没有GPUF也不证明SMMU干净，最后TX不是故障PC。
Run167实测仍在alive4/s26/W后900e，全局高区修正未消除故障；没有CP执行证明。
Run166实测仍在alive4/s26/W后900e；三级表修正未消除故障。GMU32、secure/权限/TSB/CP/ZAP继续保持。

Run165实测更新：alive4、s26/W=3d7e650/v1/B2后用户确认900e，修正CSW窗口未消除失败。
新增[首取指复查](history/run165-cp-first-fetch-review.md)：固定固件的首次RAW路径先启用SQE，再拷贝首条PM4至ring。
这只是静态顺序，不证明Run165实际到达该固件PC；该次复查未构建boot，不以中断/频点/安全参数猜测替代根因证据。

[Run162真实安全后端验收](history/run162-secure-memory.md)实机已完成独立IOKit/SHM bridge、
HLOS RW/CP_PIXEL RO共享页表及SID2；GPUS READY、4/4页表、319页数据、CB2，用户确认后续alive仍增长。
这是前置完成及存活证据，不是secure DMA/CP/GPU渲染证明。
[Run163](history/run163-hfi-secure-csw.md)接入真实保护CSW回复及完整HWSCHED/KPROF/AQE/START和持续健康轮询，
实机已到ack7/aq1/sec1/mem10/rq10/rst0，照片alive0x26；仍未启动SQE/CP/ZAP，不把普通RAM当secure句柄。
[Run164](history/run164-hwsched-cp.md)恢复厂商HWSCHED RAW CP、签名ZAP及真实写回，删除旧AP/SQE试写入口；发布时本地验证通过，后续实机结果如下。
实机更新：Run164在阶段26进入900e，未见RAW ACK或CP写回；最后doorbell检查点不等于故障PC。
[Run165](history/run165-trusted-csw.md)修复明确的地址/保护窗口合同错误：旧4GiB CSW不在profile已配置的[0xf0000000,0x100000000)内。
将真实CSW移入既有窗口，集中布局常量，提交前验收TSB读回；不扩大trusted范围，不宣称已证明900e唯一原因。
纠正之前PAS元数据“缺注册”的判断：厂商明确禁止主动注册SHM bridge，使用私有连续4KiB对齐非缓存页，不能照搬assign_mem参数池。

Run160实机已到OBS2/117、n582/fs400，完成1秒AO/SMMU观察与真实reset0快照；没有HALT、CP或渲染证明。
已完成[原厂运行态只读核对](stock-gpu-reference.md)：222MHz合法，SID1明确为LPAC，SID2为secure。
原厂LPAC/抢占/GMU_AB/LLCC开启，但这些差异不能直接认定为900e根因，不盲接stream或翻转功能位。
下一主线核对完整Gen8.2.1 HWSCHED/AQE启动与真实protected-memory合同，不再仅改SQE常数发镜像。

Run159写2的CPU store/barrier及读回均返回，ctl0/0触发本地116，n0且之后复位GMU；用户确认继续计时。
因此这不是900e或HALT成功，fs400只是FORMAT；不能把恢复后的CPU计时当GMU持续运行证明。
Run160零读回独立标为117/OBS2，保留1秒AO/SMMU观察，末尾实际采样GPU CB0 FSR及GMU reset，不复位正常停止。
见[Run160](history/run160-sqe-readback.md)；仍只写2，不启用CP、首包或ZAP，不提升执行/渲染资格。
Run158正常停止的fs0之前未经快照采样，不是原始FSR值；其持续计时反馈不变。
与Run156写1、Run157写3都900e的对照仍不足以直接认定bit0或取指是根因。
此前把bit0命名为invalidate未由本次固定头/XML字段证明，本轮不依赖该命名或自清假设。
以下旧版发布说明不代表新实测结论，不能定位故障PC。

Run156只做空ring SQE启用观察，首CP包/非0 WPTR/ZAP均不执行，预期HOLD/cp0不是GPU成功。
Run155已实测B=2后仍900e，补AP底票未消除故障；见[Run156](history/run156-sqe-isolate.md)。
以下保留此前候选发布说明，不能把未启用的完整CP路径模型当本版生产执行。

Run155按复盘仅补AP CNOC/DDR启动IB底票与B字段，使用本板cmd-db/DT并在CM3释放前要求完成。
无公共总线管理者时保留保守高IB票，AB=0/GMU AB关闭，HFI BW1及其余GPU运行源码不变。
本地验证通过待实机；B=2不是有效带宽测量或CP成功。见[Run155](history/run155-ap-bus.md)。

2026-11-05前轮复盘：Run154照片仍为s26/W=3d02054，无NOTIFY或CP完成证据，未明确确认900e。
当轮暂停试探构建；[Run150–154复盘](history/run154-bringup-retrospective.md)区分已证实合同遗漏与未证实根因。
优先补齐AP CNOC/DDR启动底票与带宽归属的等价验证；A840v2 AP模式仍未证明。
本版低IOVA/IAS/HUPCF/连续SQE-WPTR等修改未形成新的GPU执行里程碑。
以下保留此前HWSCHED/RAW及候选发布时的历史记录，不代表当前AP运行配置。

更新：2026-11-04 / Run149。现有镜像按匹配Gen8.2.1 HWSCHED厂商路径；
新增13T已成功AP ring路线对照，见history/run149-pagani-reference.md，不直接套用A830硬件参数。

## 已实测

- Run172：s30/0、CB0、378/378页、cp1、zap1、device-written fence47505538；用户确认后续alive增长、未900e，尚无2D/3D呈现证明。
- Run140：PERF/BW/HWSCHED/KPROF/CORE五ACK、三slice/ctx吻合、rst0。
- Run141：START第六ACK成功，5项分配共80KiB，4263页/19regions、SID5/bank20通过，rst0。
- Run142：GPU MMU/vote已越过，s23/104未进入CP；fs400仅FORMAT，旧OOB/GX未记录。
- Run143：用户确认进入900e；67项dump已完整落盘，但尚无明文崩溃PC或可靠末阶段。
- Run144：最后s26/step0，用户报告随后崩溃；只证明CP入口，不证明CP初始化完成。
- Run145：最后s26/TX83/vd00b83，再次900e；无ACK或CP完成证明，未取得新dump。
- Run146：最后s26/W=3d7e650/v1后报告崩溃，W仅为doorbell写前记录，不是故障PC。
- Run147：AQE协商后的ack6，START分配非安全CSW RAM(kind4/33f/13f000)被本地误拒绝90；未进入CP，不是旧900e已解决的证据。
- Run148：kind4非安全分配通过，下一kind5/1007 secure请求受控拒绝90，未进入CP。完整AQE需要protected memory后端。
- Run149：AQE-off已越过START，最后s26/W后用户报告再次崩溃，无CP/ZAP完成证明；完整安全参考核查见history/run149-security-review.md。
- 短时照片不证明长期健康，也没有GPU渲染验收。

## 当前候选修复

Run143修复GPUCC+905c被当成GDSCR（实际GX_BCR）以及word4000–dbff写入静默丢弃。
改用GMUCX_GFX_PWR_CLK_STATUS的power/clock OFF位，OOB和实际GX开启各有100ms有界等待；
实际生产MMIO适配器191项配置、后续GMEM保护与边界已在本地编译执行验证。

Run144不把密文dump当根因证明；修复无OOB租约时失败采集仍读GX的风险，
实际GX读写要求本次OOB ACK、电源/时钟ON、AHB fence=0、CM3未复位。
按匹配厂商源码补secure CX后的五项AHB超时0x1b11及回读，先于timer/固件/GX；
安全切换后的GMEM/aperture也要求回读。危险写/SMC前更新现有末行checkpoint，
正常早退后恢复具体错误；不新增滚屏或假成功。AHB保护不能保证兜住所有TZ/XPU fatal。

Run145对照myron确认CP包一致，不套A740 ring启动；匹配厂商显示GPU UCODE并非privileged-only。
修正SQE/AQE为RO+EXEC，SID0补非特权指令ECATS，GMU/pwrup/fence权限与SID5不改。
HFI RAW发布至AO BUSY清零之间，禁止实际GX读写及失败GX抓取。
末行TX/ACK/BUSY/IDLE区分阶段；这些修复不是从照片推导出确定的崩溃指令。

Run146补厂商要求的CP SMMU aperture安全调用：实际自有GPU bank、四VAL参数，
GX collapsed时配置，先于vote/OOB/RAW。不可用或错误停s21/102，不硬编码bank0或绕过。
SMR/ECATS通过不等于CP安全窗口绑定完成；这项源码遗漏尚未由崩溃PC证明因果。
末行增加PUBLISH和doorbell写前W/写后NOTIFY，仍六行，不把NOTIFY当ACK。

Run147补完整AQE契约：CORE后、START前feature29成功ACK，生产要求七ACK；
SQE与AQE0四个微码基址全回读；按厂商配置AQE0/1管线APRIV及SW/HW故障掩码，共197项。
AQE1管线掩码不等于启用AQE1执行，LPAC及AQE1微码保持关闭。
此前已上传AQE但未协商/编程基址，是确认的缺口；没有证明其为900e因果根因。
CONTEXT_BAD150按匹配Gen8九字结构解析，不混淆core5.3.48与HFI2.7.1；
完整255字、队列环绕和packed section边界均测试；AO同时报错仍先保留固件错误。
见full-start-audit.json的逐项检查及未排除的硬件风险。

Run148仅开放kind4的真实非安全CSW RAM，1276KiB可放入原2MiB池，GPU页保留privileged RW/NX。
Gen8.2.1无DEFER_GMEM_ALLOC，厂商对这类请求走普通global分配及GMU导入，不等于启用抢占执行。
secure5/flag12、nonpriv6、LPAC21、MMIO/HW fence仍拒绝，不扩池、不改GMU活跃页表。
真实319页PTE、六项合成先前分配、AQE sandbox及全256个START队列位置测试覆盖；旧90误拒绝有精确反例。

Run149是受控SQE/CP-only隔离候选，不是厂商完整AQE模式：显式协商feature29=0并要求真实ACK，
保留SQE/AQE0硬件微码基址及197项配置。已配置/关闭状态与七ACK必须匹配，才允许CP。
secure kind5/flag12仍拒绝，不去掉标志、不造地址或句柄、不改固件；如仍请求会停90。
固件Thumb原字节证明安全记录分配返回空后会退出，不能当counter可选失败处理。
实测已越过START，但首RAW阶段后仍报告崩溃，无CP完成证明，不能当作有效修复。

## 完整执行候选

Run142实现独占SID0低32 GPU表、实际SQE/AQE backing与指令ECATS、222MHz/BW1真实vote、
OOB、Gen8.2.1寄存器/保护/错误掩码、CP init、签名ZAP/PAS13、安全切换、
以及只有GPU才能写出的自有内存哨兵。当前候选按已审查厂商顺序，任一失败都不宣告执行成功。
GPU数据VA从80000000开始，避开native32安全TSB；激活后冻结图，不改运行中页表。
原SID5/GMU堆保持；失败保留资源，CM3复位不是GPU quiescence证明。
成功为 `GPUX s=30/0 ... cp=1 zap=1 fence=47505538`，尚待实机。

## 必须分开的三层

| 层 | 当前状态 | 验收 |
| --- | --- | --- |
| GMU/固件服务 | Run163完整START、Run172进入执行阶段 | START成功和真实分配应答；不是渲染 |
| GPU命令处理器实际执行 | Run172的CP/ZAP/安全退出/真实设备写回及短时存活通过 | 不等于2D/3D、保护CSW独立DMA或长期稳定 |
| 系统可用渲染 | 尚未接入 | 通用提交/动态VM/fence、native17 IOUserClient、A840 Turnip/Metal、IOSurface呈现和持续帧 |

Run142的CP_MEM_WRITE不是3D/2D绘制帧，不发布假Metal服务，不把CPU显示称为GPU合成。
当前TTBR1全局高区和独立空TTBR0仍是冻结的启动内存图，不是通用per-process VM；通用提交前必须完成真实资源生命周期与映射更新。
用户给的NativeAdreno-myron/a8xx本次fetch仍为5bbeb3b，没有新提交可直接替代这些板级工作。
用户新增的IssacL04/UniXNU-Pagani_SM8750已记录13T旧链真实GPU提交/完成与呈现，
不再概括为仅host-verified；同日新standalone集成仍待测，不能混淆。
已成功旧链不启用HWSCHED，AP直接管理ring/CP，仍认证PAS13/ZAP；本地AQE-off并非该模式。
独立AP候选值得优先评估，但gen80200接受非HWSCHED及A840v2实际执行尚未验证。
不能把A830的AP SQE启动写入现有HWSCHED链，也不能由13T成功推定15T已通。

## 保持关闭的功能

当前AQE已协商开启；Run172配置SID1启动取指路由，但LPAC队列/AQE1执行仍关闭。
BCL/IFPC/MINBW/preemption、HWCG、暖启动、自动恢复和正常GPU关机仍关闭。
只有222MHz单档/GMU BW1请求；不是完整DVFS、热限制或独立AP ICC实测。
原CPU显示、触控、panic、21H461根盘和无SEP的RAM环境不改。
来源与可执行审查见 `patches/run149/firmware-secure-audit.py`、`csw-source.json`、`aqe-source.json`、`full-start-audit.py`、`aperture-source.json`、`gpu-exec-audit.py`、`gpu-aperture-test.cpp`、
`gpu-register-profile.py`、`future-start-audit.py`。
