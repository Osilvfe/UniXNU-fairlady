# Run137：固件首个DDR页的特权指令权限故障

## 2026-11-04 14:37实测补充

`GMUB s=6/83 fw=100 h=1 ack=1 d=ffffffff e=8 rst=1 at=60015350 v=1040c`。
固件ready、HFI ready和真实关联ACK均已通过；本轮IOMMU_PRIV修复确实越过原取指故障。
当前阻塞为GPUCLK查询的GMU_ERROR_NO_ENTRY（厂商枚举8），不是原SMMU故障或HFI超时。
word2/data和word3/status解码与minor7厂商处理一致，未颠倒。不能仅凭照片判定是初始化前无条目还是固件不支持。
rst1是负ACK后的安全复位；没有完整HFI初始化或GPU加速。上文为发布时待测说明及原验收目标。
证据：`patches/run137/hardware-20261104-1437.json`。后继Run138实施厂商顺序的PERF/BW表下发，旧镜像/快照不改。


更新：2026-11-04。实机故障类型已定位；厂商权限差异已修，硬件修复效果待实测。

Run136已捕获：`b=1141516 fs=408/0 va=4000 sy=70063 ao=0`。
固件已执行reset入口及bootstrap缓存初始化；在IOVA4000出现level3特权指令读权限故障。
不是一直没执行固件，也不是全TCM未装载。时钟顺序调整没有消除该故障。

## 源码修复

- 同版厂商 `gmu_core_reserve_kernel_block` 明确使用 `IOMMU_READ | IOMMU_WRITE | IOMMU_PRIV`。
  当前11个内核GMU区域缺少Privileged，旧页表AP01，新的共享 `GmuMemoryAccess.h` 补齐为AP00。
  这是GMU侧访问属性，不是修改iOS用户态权限；新映射反而禁止非特权访问。
- 原固件区Execute及PXN/UXN已正确设置；本轮不是把整个arena改为RWX。
  只保留低16MiB固件cache区域可执行，HFI/log/VRB/trace及extended数据区继续NX。
  PA、AF、cache/shareability、167页/11区、cached页表PoC发布、NC host arena不变。
- 不改通用ArmSmmu4K库、不强制stream PRIVCFG、不绕过SMMU、不清掉故障继续执行。
  缺失IOMMU_PRIV是明确源码差异；是否足以消除全部硬件故障仍以实机为准。

## 修正验收盲点

旧QTB500 ECATS `input1=2408` 仅为特权数据查询，不能证明取指权限。
同版QTB驱动明确PNU bit13、IND bit12，因此新增 `3408` 特权指令查询：
167页都验证数据PA，另对138个可执行页逐页验证指令PA；任一类失败，拒绝保留SID5/释放CM3。
167是页数而不是总请求数，本轮共有305次查询；HUD页数格式不变，仍只有六行。
没有自动重试，也不把非可执行的数据区拿去做“成功取指”测试。

ASan/UBSan检查实际PTE：旧AP01与新AP00只差bit6，PA/AF/cache/共享属性不变；
代码PXN/UXN保持清零，数据区保持双XN。真实固件布局的167页测试与内核共用权限helper，
覆盖138次IND查询、单独指令查询失败时的SID5不保留和完整回滚。
模型验证描述符合同和拒绝路径，不声称模拟了硬件所有执行权限规则。
实际SMMU上的指令ECATS结果和固件推进仍需新镜像实测。

## 镜像与观察

```text
artifacts/current/run137/UniXNU-fairlady-run137-gmu-privileged-boot.img
90,505,216 bytes
SHA256 bac7e73abb1862210c23232212143ec170e0a31feccf583fe125ea2670b0ed79

GMUM E=3 n=11 pg=167 cb=<bank> hw=167/167 sid=5 on=1
GMUB s=7/0 fw=100 h=1 ack=1 d=<raw> e=0 rst=0 at=<address> v=<raw>
```

若instruction ECATS不通过，会提前停在 `gmu-memfail`，不会尝试启动固件；
拍完整GMUM/末屏即可。若已到GMUB但仍失败，拍GMUM和GMUB。
FW阶段仍保留复位前 `b/fs/va/sy/ao`；成功必须同时满足s7/0、fw100、h1、ack1、e0、rst0。
无需长等或拍视频，原错误/超时和后续HFI ACK字段保持。

```sh
python3 patches/run137/build.py
python3 patches/run137/test.py
python3 patches/run137/hardware-audit.py
python3 patches/run137/gpu-reference.py
python3 drivers/BootProgress/Test/early-alignment.py out/current/run137/build/fairlady/kernel/kernel.macho --report out/current/run137/analysis/early-source-alignment.json
python3 drivers/BootProgress/Test/early-alignment.py out/current/run137/prelink/kernel.prelinked.macho --report out/current/run137/analysis/early-prelink-alignment.json
python3 patches/run137/verify.py
python3 patches/run137/snapshot.py
```

保留A840 a8xx ring/CP/IRQ/timer参考、Run136厂商顺序/全TCM回读/失败快照，以及原触控/UFS/panic/PLL回归。
完整源码relink/prelink，无二进制指令patch；正确Run36启动链已核验。
只换boot，不重刷21H461根盘；4GiB/1GiB RAM Data、cpus=1、208项var和物理盘写入关闭保持。
仍缺完整HFI perf/bw/feature/core-start、新AP DDR floor、secure SQE/AQE/CP提交及GPU加速；
无真实SEP/数据加密，运行资格false。本地通过、实机待测，未操作手机。
原实测证据 `patches/run136/hardware-20261104-1416.json`；历史镜像/发布时快照不覆盖。
源码入口：`patches/run137/README.md`。
