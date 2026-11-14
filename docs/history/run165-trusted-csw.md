# Run165：CSW与既有trusted窗口统一

实测更新（2026-11-06 10:54）：alive4、`GPUX live s=26 W=3d7e650 v=1 B=2`，用户明确确认随后进入900e。
本次修正没有消除故障，没有NOTIFY、RAW ACK、CP idle、ZAP或fence证据；最后检查点不是故障PC。
证据为`patches/run165/hardware-20261106-1054.json`，后续[首取指复查](run165-cp-first-fetch-review.md)没有新boot。
以下“尚未实测”和验收说明均为原发布时记录，不是当前启动建议；原boot与源码快照不覆盖。

## 实机证据与可确认的缺陷

Run164最后照片为alive4、`GPUX live s=26 W=3d7e650 v=1 B=2`，用户明确确认随后进入900e。
没有写返回/NOTIFY、RAW ACK、CP idle、ZAP或fence证据；最后检查点不等于故障PC。
原boot和1043文件源码归档不覆盖；证据见`patches/run164/hardware-20261106-0954.json`。

此次核对实际生产配置发现明确的跨组件冲突：

- Run162–164真实secure CSW页表及HFI回复地址为`0x100000000`。
- Run164实际profile写TSB BASE=`0xf0000000`、SIZE=`0x10000000`、CNTL=0。
- 所以该profile配置的trusted区间是`[0xf0000000,0x100000000)`，旧CSW正好在排他的上界之外。

不能从这张图断言该冲突就是900e唯一根因，也未证明固件此前实际DMA访问了CSW。
但“真实归属/页表/START均成功”并不能弥补GPU保护窗口与映射不一致，应先修源码合同，而非试换SQE常数。
旧版模型分别验证了两部分，却缺少这一跨组件关系；本轮新增精确反例与生产适配器门槛。

## 厂商依据与最小修复

本轮从graphics固定版本`d447f713d6403f707a2910383495f4ada98cfa4d`取得
`kgsl_iommu.h`和`kgsl_mmu.h`，原字节/许可证保留在`patches/run165/reference/`，不编译进内核。
来源仓库为`OnePlusOSS/android_kernel_modules_and_devicetree_oneplus_sm8850`，原路径前缀
`vendor/qcom/opensource/graphics-kernel/`；SHA256记录在测试报告。

厂商定义SECURE_BASE32=SECURE_BASE64−256MiB、SECURE_BASE64=4GiB，并同时支持32/64位安全VA。
`gen8_start/_set_secvid`以BASE32配合所选安全空间大小设置TSB。
因此4GiB并非协议或硬件上天然非法；若完整采用厂商64位窗口，SIZE也必须相匹配。
本轮不扩大trusted范围，而选择厂商已有32位安全窗口内的地址。

1. 新增共用`GpuAddressLayout.h`，trusted BASE/SIZE保持原值，CSW地址改为`0xf0000000`、大小仍`0x13f000`。
2. 真实后端页表和HFI绑定均使用此地址；319页仍为真实CP_PIXEL RW归属，页表仍HLOS RW＋CP_PIXEL RO。
   不访问移交后数据、不改变物理地址/VMID/SID/CB/ASID/权限/签名；CSW尾部不映射。
3. profile使用相同布局常量，实际206项寄存器值完全不变，没有扩大TSB或写TRUST_CNTL。
4. HWSCHED队列准备和每次RAW提交前，在有效GX租约且无RAW pending时，读回TSB CNTL/BASE低/BASE高/SIZE。
   不可读、不匹配或CSW不在范围内则拒绝提交；pending期间不读GX，不新加轮询。
5. 保留64位HFI字段及高位物理地址，不能用强制截断到32位替代地址布局修复。
6. 修正CP入口前置拒绝时的空报告：明确phase20/result100，不再留下容易误读的`0/0 cp=0`。

完整RAW CP→签名ZAP→切换→真实fence路径保持Run164；旧AP/SQE试写不恢复。
PAS元数据仍按厂商例外用独立非缓存页，不主动注册SHM bridge；不混用assign_mem元数据。
本轮联网核对myron的a8xx分支仍为`5bbeb3b8d049a637a595090319835a49e58a8b56`，没有新的同功能修复可直接替换。

## 本地验证

- 精确读取冻结Run164 profile并复现CSW等于trusted上界、整个319页范围不被该窗口包含。
- 直接包含新生产GpuSecureMemory.cpp重跑21组ASan/UBSan模型，真实4K页表逐页走查319页及未映射尾部/旧4GiB位置。
  数据移交后仍mprotect(PROT_NONE)，保留失败隔离、零bridge handle、SID2/ASID冲突和真实fault回归。
- 两种wire格式×256个队列位置的512次完整START，验证新CSW地址、幂等绑定、15种负例；另测高32位为1的通用回复编码不被截断。
- 实际生产适配器206项写入/RAW发布回归，逐项破坏四个TSB读回均拒绝，RAW pending时不读取窗口。
- 复用并重跑冻结Run164的21组生产ZAP模型、完整ELF截短/PAS ABI和CP十阶段失败/自有fence测试，旧报告不覆盖。
- 实际XNU SDK编译新后端，重编BootProgress/GmuBoot/GpuSecureMemory三个对象并完整重链接；GpuStart/GpuZap冻结对象不变。
- 独立拆包核对正确Run36 header/shim/UEFI/DTB/signature，配置/ADT/trust/RAM Data/用户态组件与Run164逐字节一致。

以上均已通过，尚未实测；不证明900e根因已完全解决或GPU执行/渲染可用。
报告和完整源码归档在`out/current/run165/analysis/`；没有ADB操作、刷写、重启或采集dump。

## 镜像与观察

`artifacts/current/run165/UniXNU-fairlady-run165-trusted-csw-boot.img`

90,542,080字节；SHA256 `cfad85a87b5bba969e8b42052fa25c7c12b4613aa09c8471ef67766b73768eed`。
只换boot，21H461根盘与unixnu分区不动；4GiB RAM/1GiB RAM Data/init208/cpus1/六行HUD/物理写入OFF保持。
仍以`GPUX s=30/0 cb=0 hw=T/T cp=1 zap=1 fence=47505538`共同成立为本轮完成，再观察alive继续增长。
HFI READY、ACK或阶段0都不是CP完成，且本版仍不是UI加速版本。

若为`GPUX s=25/106 ... at=... v=...`，可能是TSB提交前验收拒绝，拍完整一行，不要继续等待数分钟。
其他失败同样保留GPUX/GMUF整行，并说明继续计时还是900e；无需密集拍照或密文dump。
