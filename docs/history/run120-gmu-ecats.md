# Run120：Qcom TBU ECATS 硬件地址转换

更新：2026-11-02。

## Run119 实机停点

证据：`patches/run119/hardware-20261102-2237.json`。

```text
GMUM FAIL s=4/1 r=e00002bc id=4c017e18/40000015/5511 cl=1 at=0 off=0
GMUL it=127 dt=16 sk=1 m=3 v=50030030 p=50000124 h=20070001
```

CPU 侧 DDR 分配、载荷复制、页表构建及 cache clean 已越过，GPU SMMU 时钟为 1，
IDR 寄存器可读。ID0.ATOSNS=1，通用的 nonsecure ATS1PR 测试不能使用。
IDR 还确认：stage1/native4K、36 位 PA、48 位 VA、21 个 context bank、24 个匹配槽。
Run119 在任何 context 编程前返回；`off=0` 是尚未进入清理的初始值，不表示清理失败。
SCR0 当时没有打印，仍需作为独立前置条件检查。

## 上游依据与实现

Linux 的 `drivers/iommu/arm/arm-smmu/arm-smmu-qcom-debug.c` 提供 Qcom TBU 的 ECATS：
halt TBU，选择 SID 和 VA，配置 AXUSER/AXCACHE/AXPROT，触发转换，读取 PAR，恢复 TBU。
原始参考文件保存在 `patches/run120/reference/`，只作参考，不编译进内核。

本机 DTB 的 `gpu_qtb@3de8000` 包含 `qcom,qsmmuv500-tbu` 和 `qcom,qtb500` compatible，
窗口 4 KiB、SID 范围 0..0x3ff、两个 QTB port。Run120 按该窗口尝试上游 ECATS 寄存器接口；
此板的具体 ECATS 操作仍需本轮实机验证，不能由参考源码或宿主模型代替。

1. 沿用实测通过的 TCM 加载及 Run119 的 7 段/142 页 DDR 和 6 页原生 4K 页表。
2. 根据实际 ID0 选择通用 ATS（E=1）或 Qcom TBU ECATS（E=2），本机预期 E=2。
3. 在没有现存翻译 stream 指向、SCTLR=0、ASID 无冲突的 bank 中设置页表；
   暂时关闭 context fault interrupt，通过轮询检查结果，CM3 始终保持 reset=1。
4. 为 SID 5 寻找既有精确匹配或空闲槽；拒绝覆盖 SID 5 的掩码/重复路由。
   保存原 SMR/S2CR，halt TBU 后仅临时安装一个精确的 SID 5 -> 测试 bank 路由。
5. ECATS 的 SID=5，AXUSER.CDMID=0xff，AXCACHE=0xf，AXPROT=nonsecure|privileged，
   trigger 值为 0xfd。逐页比较 142 个硬件 PAR 与实际 owned PA。
6. 无论转换成功与否，恢复原 SMR/S2CR 和 TBU control/VA/AXUSER，关闭测试 context 并完成 TLB 同步。
   内存始终保留；恢复不能确认时 off=0，不继续释放或复用资源。

不重置 SMMU，不修改 SCR0，不改其他 SID/context，不访问 UFS/显示的 apps SMMU。
SID 5 尚无常驻路由；GMU 启动、HFI、RPMh 与 GPU 加速仍为后续阶段。

## HUD

保持六行，成功时：

```text
GPU A840 gmu-ecats fw=4/4
GMUM E=2 n=7 pg=142 cb=<bank> hw=142/142 off=1
```

E=2 明确表示走过 ECATS；只有实际逐页比较通过才增加 hw，未跳过测试或将软件页表遍历算作硬件结果。

失败行：

```text
GMUM FAIL s=阶段/细节 r=返回值 sc=SCR0 cb=bank e=ECATS阶段 st=TBU状态 p=PAR off=清理结果
```

主阶段 1=固件解析，2=内存/页表，3=reset/时钟，4=SMMU/转换，5=完成。
原细节 1..11 沿用 Run119；新增 12=ECATS 模式不支持，13=SID5 路由冲突/无可用槽，
14=TBU 已有 halt/请求，15=halt 超时，16=临时路由回读失败。
细节 8=转换超时、9=PAR fault/地址不符、11=恢复未确认。
ECATS 阶段 e：1=预检，2=halt，3=路由，4=转换，5=清理，6=清理完成。
清理完成后仍保留第一个错误码与原始 st/PAR。

## 镜像与验收

```text
artifacts/current/run120/UniXNU-fairlady-run120-gmu-ecats-boot.img
90,497,024 bytes
SHA256 0375836c9210e056491642d1d6fe89e6a19ff73445aef9ab882587e8034a1d52
```

配套仍为 Run92 的 21H461 根盘，本轮只替换 boot。触控、显示、按键和 panic 渲染代码沿用上一版。

执行 build/test/hardware-audit/gpu-reference、两次 early-alignment、verify、snapshot。
新增模型使用实机 ID0/1/2（4c017e18/40000015/5511），验证完整 142 页 ECATS、
禁止触及标准 ATS1PR、路由与 TBU 恢复、掩码 SID 冲突、halt/ECATS 超时、PAR fault 与恢复失败。
Run120 离线通过、实机待测，五项运行资格仍为 false。

## 后续实机结果

证据：`patches/run120/hardware-20261102-2310.json`。

```text
GMUM FAIL s=4/3 r=e00002bc sc=240406 cb=ffffffff e=0 st=0 p=0 off=0
```

SCR0.CLIENTPD 已清零，失败位于空闲 bank 筛选；未写 context、未改 SID5 路由、未进入 ECATS。
`off=0` 是提前返回的初始值，不是清理失败。TCM 版本与 m=3 保持正确。
源码中的 `SCTLR == 0` 筛选过严，上游以 SCTLR.M 判断是否启用，并在编程前显式清零。
照片未记录各 bank 的 SCTLR 或路由拒绝计数，不能直接认定此缺陷是实机唯一根因。
后继 [Run121](run121-gmu-context.md) 修正该条件并补充拒绝计数；原发布物和快照不变。
