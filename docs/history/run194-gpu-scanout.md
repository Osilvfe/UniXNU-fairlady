# Run194：真实系统帧接入GPU扫描输出

## 后续实测：首band前拒绝

13:51照片`n0 v0 q1 b0 cpu29 s10/e00002c2 hold0`，显示copy29/0、retire28且状态栏可见。首个真实offer到达，但GPU扫描输出没有通过，已安全回退CPU。该版覆盖原失败阶段，不能仅凭此图认定prepare或cache为唯一根因。证据`patches/run194/hardware-20261108-1351.json`晚于冻结归档，原发布物不改；下一步[Run195系统Surface合同修正](run195-system-surface.md)。以下保留原发布记录。

2026-11-08。Run193实机照片alive=0x67（103秒），`C4/4 L7/7 g36/54/36 v24/13 m3 a4 ok1 p0 e0 u57/0`及棋盘/递增橙色透明叠层确认纹理读取、裁剪、Alpha混合与释放闭环通过。证据`patches/run193/hardware-20261108-1307.json`晚于原冻结归档；原boot、编译源和归档保持。

## 本轮接入

不再扩大探针图案。利用实际已链接Run107显示后端的`native_legacy_gpu_offer`/`native_legacy_gpu_complete`异步合同，把backboardd提交给显示器的真实BGRA系统帧，经原HWSCHED/TPL1固定功能COPY直接写入已注册GOP。成功路径CPU只维护源缓存、读取验收像素，不复制画面像素到GOP。

保持原`NativeLegacyDisplay.late.o`、Apple原绑定和其余显示归档成员，只源码重编译`FairladyDisplay.o`注册/转发桥；新增`GpuScanout.o`并复用已实测53词纹理IB、命令池、NC页表和双CB TLBSYNC。不是替换成不同ABI的新版Legacy类。

- 目的地址只能来自已核对PE当前console物理范围/尺寸/stride的GOP映射，不接受用户物理地址；源是显示后端验证后交付的IOMemoryDescriptor，prepare与retain覆盖整个帧。
- 每256行一band，1216×2640为11个；源按真实非连续PA逐页映射，GOP按其保留区物理范围映射，两者占不同稳定IOVA槽。每band≤原4MiB资源限额，不扩大32MiB VM或原64KiB元数据池；尾部合成guard和设备fence均使用私有页，绝不把fence写入真实Surface或GOP尾部。
- 内核工作线程单任务异步排队；提交锁覆盖整帧，与探针/GMU轮询互斥。关闭early-retire，必须全部band的真实设备fence、guard、验收和映射清理完成，再回原工作循环退休swap，避免源页提前复用。无workloop拒绝GPU offer。
- 前两帧逐像素比较真实源与GOP，之后每band检查首/中/末整行；CPU不写目标。维持六行HUD，真实帧开始后停用四个测试缩略图，避免盖住系统画面。
- 已知未提交/已明确完成的失败才允许回原CPU路径；未知DMA、页表/清理不确定性则保留源descriptor、显示对象、命令引用和映射，`hold=1`，不错误退休/CPU覆盖、不reset。
- HFI序号不循环、不重置；帧前/提交前检查剩余预算。首次真实GOP映射仅试跑最多64个完整系统帧，之后回原CPU路径，以避开长期序号/电源恢复合同尚未实现的问题。不是持续加速版本，64不是错误或卡住。
- 原panic布局/清行/格式化/重复重绘不变。仅在原panic开始绘制前禁止新扫描提交，最多250ms读取已持有的私有NC fence等待当前band结束，绝不在panic路径读写GPU MMIO或reset。如果设备已永久失控，不能保证仅凭超时等待阻止任意遗留DMA；不把此钩子称作完整GPU故障恢复。

## 观察

只换`artifacts/current/run194/UniXNU-fairlady-run194-gpu-scanout-boot.img`，根盘/分区/苹果用户态不动。

产物90,693,632字节，SHA256 `159d35caf15c5362c112ea24fde8ce4ff1a16db88945067e9b272e60a976495a`。本地回归/源码重链/Run36封装/原显示其余成员/指令审计均通过，硬件待测。本轮C探针字节与签名cdhash未变，因此trust bundle也逐字保持；验证器显式核对这种情况，不制造无意义的用户态改动。

探针仍先运行Run193完整自检，成功后最末行切换：

`GPUD n=<帧> v=<验收帧> q=<接收帧> b=<band> cpu=<回退请求> s=<阶段>/<错误> hold=<保留>`

成功`n>0`、`v=n`、`s=9/0`、`hold=0`；正常尺寸完整帧`b=11*n`。进行中q可能比n多1；n达到64后CPU接管是本轮预期。`n=0 q=0 s=1/0`仅表示尚未接收合格系统帧，不证明GPU失败。阶段2接收、3prepare、4GPU互斥/预算、5源页/cache、6页表、7GPU复制、8像素验收、9完成、10安全失败/CPU回退、11不确定保留、12panic中止。cpu是GPU拒绝/失败回退请求数，不等于已复制帧数；实际显示完成仍看原HUD copy/retire。

拍一张Hello/系统画面和完整GPUD即可；失败保留s/hold及原GPU故障行。系统服务首次启动仍可能慢，未收到实际frame时不能据n0认定交接被破坏。

## 验证与边界

`python patches/run194/build.py`：10个实际ARM64对象、源码重链与Run36独立拆包。真实生产VM/Copy/RAW/IB接口由原寄存器解释器执行，另对实际工作线程代码做ASan/UBSan测试，覆盖多band/64帧、保留与退休顺序、队列忙、短页/cache/prepare/bind/像素验收/complete/unmap失败、未知DMA不CPU回退及有界panic等待；原GPU/VM/UFS/显示/panic回归保持。主机模拟不等于硬件验收。

原Run36 shim/UEFI/DTB/签名/FAT封装、ADT身份、4GiB/1GiB RAM Data、init208、触控、物理写入OFF、UFS30秒绝对期限与隔离不变；只增加`fairlady-gpu-scanout=1 sheng-early-retire=0`两个boot参数。`audit.py`和`snapshot.py`保留源码/指令/前版字节审计及归档回读。

这一步是**已经合成的真实系统帧由GPU复制到扫描输出**，不是Hello层已由GPU渲染。原系统层合成/软件渲染器保持，Metal→metal2vulkan→Turnip→NativeAdreno ABI2尚未接入，不注册空壳加速器、不宣称3D或完整系统GPU合成可用。硬件待测。
