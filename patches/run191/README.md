# Run191：可变BO／Surface布局与用户渲染接口

在Run190实测持久命令基线上，将固定32×32扩展为width/height/rowBytes/offset/bytes合同，增加真实资源能力/布局查询、不同尺寸BO分配/Surface导入、不可变矩形程序、render/WAIT/分段读回/实际像素呈现和释放接口。FGPU ABI9/IOUserClient selector13–22与实际签名C探针已接入，硬件待测。

- `GpuLayout.h`、`GpuResourceWire.h`、`GpuResourceState.h`、`GpuResourceCore.h`：布局/格式/大小/溢出、完整不重叠矩形、类型化资源/程序/提交合同。
- `GpuRenderSeq.h`、`GmuBoot.cpp`：实际二维pitch/XY/offset、持久GPU程序0/1/0复用、显式设备fence和未知DMA隔离。
- `GpuVmSeq.h`、`GpuTaskImport.cpp`、`GmuMemory.cpp`：可变BO backing、最多129个真实非连续导入页、独立fence、双context同步/审计与所有padding/保护区。
- `gpu-probe.c`：两种BO及192×96/256×256真实IOSurface、8程序/12帧48新IB、直接共享页与全分段回读、实际像素缩略图和释放。
- `resource-tests.inc`、`UserProbeMock.inc`、`submit-test.cpp`：布局/矩形/句柄/引用/边界、73/129页、漏象限但父fence成功及像素/cache/保护区/完成/ACK/不返回等故障；原GPU/显示/panic/UFS回归保持。

构建`python patches/run191/build.py`；审计`python patches/run191/audit.py`；归档`python patches/run191/snapshot.py`。均保留已发布基线，不覆盖镜像或源码归档。
镜像`artifacts/current/run191/UniXNU-fairlady-run191-resource-layout-boot.img`，90,669,056字节，SHA256 `31f7b909f089f51af744bc321db72d3acf0312b8da4d977d2bb6404ac8fa6c69`。**只换boot**。

成功`L=4/4 R=12/12 g=42/68/42 v=20/<正数> ok=1 p=0 e=0 u=48/0`；L为新布局创建/释放、R为新render/WAIT、g为全部GPU发布/IB/释放。四图块均改为2×2四色格、各块颜色顺序轮换。只需一张完整HUD和图案；失败保留e/z/u，u39–48对应能力至最终关闭，e240–248为新渲染至读回/快照。
BO沿用原64KiB物理池、用户分配上限60KiB含保护区，Surface上限512KiB＋4KiB保护页；宽高≤256、pitch≤2048/64字节对齐、offset≤4096/64字节对齐，仍仅线性BGRA8888和完整覆盖的1–4矩形。
本地回归/8对象重链/正确Run36拆包与47个MMIO store/barrier审计通过，硬件待测；正确UEFI/根盘/CPU显示/触控/六行HUD/panic/物理写入OFF及原Run190实测字节保持。不是NativeAdreno ABI2、通用异步队列、shader/Metal/3D或Hello GPU加速，呈现仍为CPU复制。
完整记录`docs/history/run191-resource-layout.md`。
