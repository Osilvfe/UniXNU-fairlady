# Run195：真实系统Surface导入合同修正

## 后续实测（原发布物不改）

14:39照片`n64 v64 q64 b704 c16 s9/0/0 d0/94 a6 h0`，原显示copy80/0、retire79，状态栏可见。64个真实GPU扫描帧/704band全部验收退休，随后因试跑上限回CPU；系统源实测WCOMB属性6，先前WB限定确实不适用。证据`patches/run195/hardware-20261108-1439.json`晚于原归档，不覆盖boot/编译源/原归档。联合修正通过不等于单独确认Run194唯一失败分支，也不取得Metal/连续扫描/回绕/长期稳定资格。下一步[Run196持续扫描输出](run196-continuous-scanout.md)，以下保留原发布记录。

2026-11-08。Run194照片`2026-11-08-13-51-59-252.jpg`显示`GPUD n0 v0 q1 b0 cpu29 s10/e00002c2 hold0`，原显示`copy29/0 retire28`且状态栏可见。说明真实显示offer已经到达，首band完成前因参数无效拒绝，原CPU回退正常；不能称作GPU扫描输出通过。Run194把失败阶段统一覆盖为10，仅凭此照片不能确定是prepare、源页/cache还是绑定校验返回错误。证据`patches/run194/hardware-20261108-1351.json`晚于原冻结归档，原boot/编译源/归档不改。

## 实际修正

Run194把系统交付的IOSurface私有descriptor直接当成自建任务descriptor使用，直接prepare/读取PA，并限定源页必须WB、PA不得重复。此前独立C探针使用普通WB导入合同，不能据其成功推断系统显示descriptor也满足这些前提。

Run195先复用原CPU后端已使用的只读内核map方式，再对该实际映射建立标准`IOMemoryDescriptor::withAddressRange(..., kernel_task)`并prepare(kIODirectionOut)，通过新descriptor逐页取得真正PA。保留原descriptor、原map与标准pin到整帧设备fence及清理后，CPU不渲染/拷贝目标，不使用虚构物理地址、不新增外部IOMemory权限。

- 映射页内64字节对齐的偏移保留到sourceBias和逐band布局，页数/边界包含前缀；不假定descriptor虚拟起点必为4KiB页首。非64对齐仍明确拒绝，不静默改错像素地址。
- cache维护改用真实源映射VA，不再为所有系统Surface制造phystokv WB别名。只接受已列出的ARM WB/inner-WB/WT/WCOMB/IO/RT内存属性，先验证所有PA在RAM范围且不与GOP重叠；cached源清理/失效，NC/WCOMB源只做屏障。没有改变物理缓存属性或接受任意设备地址。
- 源映射是真正GPU只读PTE，允许同一PA重复作为只读输入（如共享零页）；目的GOP仍严格拒绝重复PA。完整页表审计、私有guard/fence、双CB TLBSYNC与未知DMA保留语义不变。
- 错误行保留原失败阶段、细分原因/页号和缓存属性，避免下次只剩泛化的s10。没有新增HUD行或恢复刷屏。

## 测试与观察

只换`artifacts/current/run195/UniXNU-fairlady-run195-gpu-scanout-boot.img`。根盘/用户态/UEFI/ADT/触控/原panic/六行HUD/物理写入OFF/UFS30秒期限不动；boot参数与Run194逐字相同。仍最多试跑64个完整GPU扫描帧后回CPU，尚未实现Metal/Turnip系统层合成。

已构建90,693,632字节，SHA256 `7386c0d3819447a252831a7a691f1212ebdf83067cce585b7316c117e6d4fd3c`；10对象重编译/重链、15类实际worker与生产VM/Copy ASan/UBSan、Run36封装/ADT/config、前版成员/冻结复用输入、47组MMIO store/barrier及源cache指令审计通过。手机硬件待测。

最后一行压缩为：

`GPUD n=<帧> v=<验收帧> q=<接收> b=<band> c=<回退> s=<当前>/<失败阶段>/<错误> d=<细因>/<页> a=<属性> h=<保留>`

成功`n>0 v=n s=9/0/0 h=0`，正常1216×2640每帧11band；拍完整GPUD和系统画面即可。失败s10后的第二项才是原始阶段：3导入映射/pin、4GPU互斥/预算、5布局/PA/cache、6GPU映射、7提交、8像素验收、13complete；d1原map、d2标准descriptor创建、d3prepare、d5布局、d6 PA/短段/GOP重叠、d7 cache/RAM范围。a为实际ARM物理cache属性（例如2 WB、6 WCOMB、7 IO），不是GPU硬件型号。h1代表不确定DMA/清理保留，不会冒险回CPU。

实际生产VM/53词Copy/RAW/PTE/guard/fence主机回归覆盖源只读、重复源PA成功而重复目的PA拒绝，以及原未知DMA保留；实际worker代码ASan/UBSan测试覆盖64帧、多band、标准pin而非私有descriptor、WCOMB不执行DC、非零源bias、map/create/prepare/cache/短段/complete/unmap失败与原始错误阶段保留。10个ARM64对象源码重编译/重链，独立Run36封装/原归档成员/冻结与复用输入审计；源码归档由`snapshot.py`生成并逐字回读。主机测试不等于硬件通过，具体Run194唯一失败分支尚未由硬件确认。
