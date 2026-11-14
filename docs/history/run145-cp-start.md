# Run145：CP初始化前的GPU微码权限与忙时GX隔离

发布后：20:46末行为s26/TX83/vd00b83，用户报告再次进入900e，没有ACK或CP完成证明。
本次没有取得新dump，用户要求停止采集；原发布物不改，新候选见 [Run146](run146-cp-aperture.md)。

2026-11-04。Run144最后照片为 `GPUX live s=26 step=0 v=0`，alive4。
这是CP初始化入口之前的标记，证明流程已越过前面的顺序检查，不证明CP执行完成。
用户报告随后崩溃；照片不能区分HFI发布、固件执行、ACK与忙时健康轮询。
没有新的明文崩溃PC，不能把以下源码缺陷直接当作已证实的故障指令。

## 对照myron与厂商

重新fetch用户给出的 `NativeAdreno-myron/a8xx`，HEAD/FETCH_HEAD均为
`5bbeb3b8d049a637a595090319835a49e58a8b56`。
CP_THREAD_CONTROL、CP_ME_INIT及七字payload与当前包一致；
myron的A740 ring启动不是本机Gen8.2.1 HWSCHED RAW路径，不额外套A740寄存器或手工SQE启动。

匹配OnePlus提交 `d447f713d6403f707a2910383495f4ada98cfa4d`：
- `adreno_get_firmware`以GPUREADONLY+UCODE分配微码，没有PRIVILEGED。
- `kgsl_allocate_global`保留传入权限；IOMMU只在明确PRIVILEGED时设置IOMMU_PRIV，
  UCODE仅清除NOEXEC。这与GMU固件的privileged要求不同。
- 本地GPU微码却统一使用0x303，强加privileged-only；只做privileged ECATS掩盖了该差异。
- `submit_raw_cmds`等空闲仅轮询AO BUSY bit23，本地却先读CP/GX错误寄存器再判断BUSY。

## 源码修改与回归

GPU SQE/AQE改0x301：仍RO+可执行，允许非特权访问，不扩大写权限、不关闭SMMU。
GMU固件privileged映射、pwrup/fence的privileged RW/NX、SID5均保持。
SID0逐范围ECATS现在按权限选择PNU，真正检查非特权指令访问。
主机执行实际gpuOwnBuffer、真实页表生成器和ECATS流程，
复现旧PTE拒绝非特权指令，确认新映射通过且SID5未改；保留原138页GMU指令回归。

HFI RAW发布前设置in-flight；ACK不等于引擎空闲，必须AO BUSY清零才恢复GX读取。
等待中仅检查AO/GMU/SMMU，实际GX读写适配器也拒绝pending访问。
若RAW传输/空闲失败，采集只读安全域，不再为了抓CP状态碰GX；CM3复位并隔离保留资源，不自动重试。
实际生产gpuCommand/gpuIdle/gpuHealth/capture编译进ASan/UBSan模型，
覆盖成功/负ACK、持续BUSY、不可读BUSY、超时采集和读写拒绝。

仍六行HUD，只替换末行变化字形。CP路径会短暂显示TX、ACK、BUSY、IDLE，
用于区分发布前、应答后、等待前和空闲后；ACK v=0也不代表已经完成绘制。

## 产物与验收

`artifacts/current/run145/UniXNU-fairlady-run145-cp-start-boot.img`

90,521,600字节；SHA256：
`6e4b679a27fb16cf4d384ce7390002bb19ddeb973dd86a0674a1e74982aeedfa`。

只换boot；21H461根盘、正确Run36 UEFI/shim/DTB、4GiB/1GiB RAM Data、cpus=1、
208项initial-var、物理盘写入OFF不变。CPU显示/触控/panic保留。
旧镜像/发布快照不覆盖；本轮未操作手机，实机待测。

成功仍需 `GPUX s=30/0 ... cp=1 zap=1 fence=47505538`，不是单看phase或ACK；
即使通过，也只代表GPU执行，不是Hello加速或系统渲染。
若失败，拍完整六行和末行TX/ACK/BUSY/IDLE或具体错误即可，不必长等。

来源：`patches/run145/cp-start-source.json`；测试入口与构建说明：
`patches/run145/README.md`。原始Run143 dump仅保留本地crash目录。
