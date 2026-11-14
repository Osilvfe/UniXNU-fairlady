# Run119：GMU DDR 预分配与硬件页表转换测试

实机更新（2026-11-02 22:37）：`s=4/1 id=4c017e18/40000015/5511 cl=1 at=0 off=0`。
SMMU 可读，但 ATOSNS=1，标准 nonsecure ATS1PR 不可用；停点在任何 context 编程前。
`off=0` 在这里是未进入清理的初始值。证据见 `patches/run119/hardware-20261102-2237.json`。
后续改用 Run120 的 Qcom TBU ECATS，不把这次停点解释为 DDR/4K 不支持。

更新：2026-11-02。

## Run118 实机结果

照片 `2026-11-02-22-06-01-022.jpg`，完整证据与哈希见
`patches/run118/hardware-20261102-2206.json`：

```text
GPU A840 gmu-tcm fw=4/4
GPUP g=1 m=1 x=1 h=1 n=1 gm=88000003 a=8000000 cx=fa22f800 hw=82000202
GMUL it=127 dt=16 sk=1 m=3 v=50030030 p=50000124 h=20070001
```

127 个 ITCM 字和 16 个 DTCM 字已写入，ITCM 首字及 DTCM core 版本回读通过。
这是 TCM 写路径的实机证据；`sk=1` 的 DDR 代码块仍需内存映射。
照片约为启动 17 秒时，copy=0、触点计数为零，不能据此判断后期显示或触控状态。

## 本轮实现

`GmuMemoryPlan.h` 解析固件的 PREALLOC/PERSIST 记录，跳过 TCM 预分配，
按 4 KiB 页为 7 段 DDR 预留真实 owned memory：

| GMU 地址 | 向上取整后的页数 |
| --- | --- |
| `0x4000` | 28 |
| `0x100000` | 34 |
| `0x200000` | 31 |
| `0x300000` | 45 |
| `0x60000000` | 1 |
| `0x60001000` | 2 |
| `0x60003000` | 1 |

共 142 页、568 KiB。清零后将固件中 `0x4000` 起的 113288 字节载荷复制到对应内存，
并比较复制内容。TCM 加载仍沿用实测通过的 Run118。

页表构建与 context 编码直接使用上游 MIT 组件 `ArmSmmu4K`，固定版本和源码哈希
见 `patches/run119/arm-smmu-source.json`。输入地址宽度 32 位、物理地址宽度 36 位，
只产生 4 KiB 叶项；本固件需要 6 个页表页，分配的 16 页池保持独立。
DDR 与页表都通过 IOBufferMemoryDescriptor 分配、prepare、校验物理连续长度，
并执行 cache clean 与 DSB 后交给硬件读取。

设备树明确 GMU 的 IOMMU 为 `/soc/kgsl-smmu@3da0000`，SID **5**，
该 SMMU 窗口为 `0x40000`，SID 5 的 ACTLR 为 `0x32b`。
本轮使能 GPUCC `0x7000` 的 `gpu_cc_gpu_smmu_vote_clk`；此偏移来自
Linux `gpucc-kaanapali.c`，参考原始字节保存在 `patches/run119/reference/`。

CM3 保持 reset=1。读取 SMMU 的 IDR0/1/2 和已有路由，选择一个 SCTLR=0、
没有现存翻译 stream 指向、ASID 未被其他启用 context 使用的 bank。
在该 bank 中设置原生 4K 页表，关闭 fault interrupt，按轮询方式执行 ATS1PR，
逐页核对 142 个 IOVA 的硬件 PAR 结果与实际分配的 PA。
结束后关闭该 bank 并执行有界 TLB 同步；所有内存持续保留。

该测试不修改 SMR/S2CR、全局 SCR0、其他 context，也不访问 UFS/显示使用的
`apps-smmu@15000000`。SID 5 的 DMA 路由尚未接入；CM3、HFI、RPMh、AQE/SQE
和 GPU 加速继续作为后续阶段。ATOS 通过表示该测试 bank 的硬件页表转换通过，
不能代替 GMU 发出的真实 DDR 访问验收。

## 屏幕判读

HUD 保持六行；测试完成后原 GPUP 行替换为：

```text
GMUM n=7 pg=142 cp=113288 cb=<空闲bank> at=142/142 off=1
```

`off=1` 表示测试 context 已关闭并完成 TLB 同步。第三行应为 `GPU A840 gmu-ddr fw=4/4`。
下方 `GMUL ... m=3` 保留，用于确认前序 TCM 写入。

失败行 `GMUM FAIL s=阶段/细节 r=返回值 id=ID0/ID1/ID2 cl=时钟 at=已通过页数 off=清理结果`。
主阶段 1=固件解析，2=分配/页表，3=CM3 reset/时钟，4=SMMU/ATOS，5=完成。
阶段 4 的细节：1=全局状态/ATOS 不支持，2=窗口几何不符，3=无空闲 bank，4=ASID 冲突，
5=编码不支持，6=TLB 超时，7=寄存器回读不符，8=ATOS 超时，9=PAR 不符，10=context fault，
11=关闭/同步未确认。出现失败时记录完整 GMUM 行即可，无需反复等待。

## 镜像和验收

```text
artifacts/current/run119/UniXNU-fairlady-run119-gmu-ddr-test-boot.img
90,492,928 bytes
SHA256 86376d71a2665225ec59306433fd191a5bd0c4a91839a4262fef17d4014dc753
```

配套根盘仍为 Run92 的 `unixnu-root-21H461.img`。4 GiB owned RAM、RAM Data、
正确 Run36 固件拼接及原签名/根盘校验保持；本轮不写设备分区。

执行 `build.py`、`test.py`、`hardware-audit.py`、`gpu-reference.py`、源内核与预链接内核
两次 `early-alignment.py`、`verify.py`、`snapshot.py`。新增模型使用真实固件和真实页表
构建器，覆盖高于 4 GiB 的 PA、142 页转换、保留其他路由/context、硬件能力不足、
回读错误、转换地址错误、ATOS/TLB 超时及 context 关闭失败。
Run119 实机待测，五项运行资格仍为 false。
