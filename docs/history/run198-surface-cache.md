# Run198：上游导入复用对照与三源驻留缓存

2026-11-08。Run197实机n174、copy174/0、retire173、h0，worker本次23ms、峰值348ms，分项t13/5/4（导入/GPU提交等待及guard/像素验收）。本次r0说明最近一次descriptor缓存未命中，尚不能仅凭照片区分轮换Surface与每帧新包装descriptor。23ms不是实际UI帧率或GPU纯执行时间；原318ms与本张23ms也不是受控平均性能基准。证据run197/hardware-20261108-1625.json追加，原Run197编译源/boot/归档不改。

## 上游核对

通过7890代理fetch了三个组件的HEAD，未切换或改写原有脏工作树；固定原文和SHA在本轮reference/upstream-revisions.json。

- AdrenoMetal：6d7f73437087c57ee54a41adceb1735daaea405e。NativeBridgeMetalFrontend的surfaceBuffer/holdImport以IOSurface身份/映射/长度复用导入，并在跨帧仍有真实owner时保持GPU backing，避免弱引用缓存随每帧texture释放而失效；缓存维护按实际范围去重。
- Adreno740：6fa7bae2a5b3b523e790eb3e0348af4d98969e4d。NativeAdrenoVm把整对象span放进一次有逐叶证明的表事务，避免重复完整walk、重复alias排序和无谓路由扫描；这不是直接删除同步/审计。
- GopFramebuffer：e47c1b8de169cd2bd0b885c7d85e433010e3cdf2。可参考已完成帧到scanout和分层计时；其early-retire有特定多缓冲所有权假设，A740的coherent优化也有对应实机资格，不能直接搬到本机。

本轮落实最直接影响t13的“跨帧保留真实导入、多个存活源共存、一次范围维护”。未把整个A740驱动/AP ring搬来，也未套用A740 coherent标志、缓存维护豁免、未经证明的提前退休，或直接移植其新provider/增量事务而删掉本机审计。

## 变更

- 将准备阶段的GPU低VA窗口从32MiB扩为64MiB，4个16MiB槽、34页页表；原39位输入/36位PA、TTBR格式、双context/ASID/SID路由和TBU同步策略不改。增加的是GPU虚拟窗口和64KiB页表，不是更改4GiB系统内存、RAM Data或分区；公开FGPU单资源仍≤1025页/约4MiB，没有扩用户权限。
- 最多3个源与1个GOP同时驻留，源map/pin/PA/RO绑定跨帧保持；另有1个仅CPU候选导入用于安全核对，绝不建立第5个GPU对象。大PA/alias元数据全部静态，编译器栈分配另审计。
- 同一descriptor且几何/长度一致时直接复用，仍在每次设备使用前正确维护该源缓存。缓存命中不省略GPU完成栅栏或设备可见性。
- 新descriptor先只读map、标准kernel任务pin、逐页解析并验证所有PA/缓存属性；只有完整PA向量、每页属性、bias、长度和几何与仍有pin的旧导入完全一致，才能复用旧GPU绑定。不是靠首个PA、内容hash或已释放对象指针猜同一Surface。
- 已由候选导入完成的同物理范围维护不再对旧别名重复做一次，旧pin/map保持同一物理backing有效，避免重复DC维护；未获得硬件coherent资格时仍保留真实每帧维护。
- 第4个不同源到来时只在已完成/空闲且提交锁内按LRU撤去最久未使用源，再释放旧pin并绑定候选。3源循环或已核实PA别名命中时不进行页表变更/TLB同步；仍每次完整审计真正的图变更、TBU停/恢复和双context TLB同步，未减本地全审计频率。
- GOP常驻、整帧583词IB/一次RAW/ACK/idle/独立设备fence、引用到完成与像素验收后才退休的合同保持。源IOVA轮换时会重新发布匹配地址的受控命令，不能把所有轮换帧都称作命令正文无需上传。
- 未知DMA、淘汰撤映射失败或临时候选complete失败都保留原swap、当前源、候选及所有缓存引用，不重置/重试，不冒险CPU覆盖。

仍对前两帧全像素、其后每band首/中/末完整行验收，没有为降低4ms读回而取消正确性检查。没有实现Metal/Turnip系统图层渲染、多帧异步流水或60fps资格。

## 验证

ASan/UBSan运行真实worker的28种模式，包括257帧三源轮换（3次map/pin、4个GPU绑定、无撤映射）、257次新descriptor指向相同被pin的PA（2个GPU绑定、无VM变更、每帧范围仅维护一次）、4源有界LRU、临时候选complete失败与淘汰失败保留。另证明只改中间PA或64字节bias不能误命中旧导入；原WCOMB/短段/权限/Busy/像素缺失/panic等待与全尺寸1216×2640保持。

真实Frame API/PM4/VM回归维持整帧栅栏、padding/guard、HFI回绕、fence跨65535和未知完成引用；4个最大跨度同时映射16384个PTE，逐页RO/独立私有fence、槽冲突、乱序撤映射及故障保留通过。不是在主机证明手机缓存命中或性能。

源码/封装后续验证由build.py/verify.py/audit.py/snapshot.py提供；新镜像只换boot。Run36 shim/正确UEFI/DTB/签名/FAT、ADT/CPU4GiB/RAM Data1GiB、init208、触控、原panic、物理写入OFF和UFS30秒绝对期限保持。

## 产物与观察

artifacts/current/run198/UniXNU-fairlady-run198-gpu-scanout-boot.img，只换boot，不刷根盘/分区。

已构建90,697,728字节，SHA256 `d7512421a966e9e3db94deb3db7626b612360082f86086c06a6602dcf45e8aa3`。10个ARM64对象源码编译/重链、真实VM/Frame API与28类worker ASan/UBSan、Run36独立拆包/原ADT配置/显示成员、冻结/复用输入及47组MMIO屏障审计通过；源缓存大元数据不进入内核栈（显式栈分配最大176字节，另有寄存器保存）。手机缓存命中/性能仍待测。

健康行保留GPUD n/ms/t/w/h，r扩为“命中类型/驻留源数”：0=新backing未命中，1=同descriptor命中，2=新descriptor但完整pin/PA/属性/bias核对命中；源数≤3。例如r1/3或r2/3。r0不是设备错误，可能正遇到新源或容量以外的buffer，不能单凭一次r0判断缓存失效。

等n持续增长后补一张完整HUD即可，重点看r、t第一项和本次ms，不看首次导入/全像素验收造成的启动峰值。ms/t为毫秒，GPU项含命令核对/ACK/idle/fence及guard而非GPU timestamp，不能直接宣称达到60fps。原故障s/d/a/h行保持。
