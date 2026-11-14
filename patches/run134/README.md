# Run134：修复非缓存arena的DC ZVA与通用bulk访问

**2026-11-04 13:36实测更新：NC访存修复及167页/SID5已通过。**
当前停在 `GMUB s=2/74 ... rst=1 at=3d8ec18 v=7f`：AO屏蔽寄存器写全1后只回读7f，
旧验证却要求全32位回显，尚未释放CM3；不是固件超时或再次panic。
证据见 `hardware-20261104-1336.json`。Run135保留全屏蔽写入，改为严格核验bit0..6；本版原产物/快照不覆盖。

Run133实机停在CPU的 `allocate -> bzero+0x44 -> dc zva,x3`，尚未执行GMU冷启动。
长度0xa7000正是167页arena，FAR已64字节对齐；不是buffer缺少对齐，也不能认定GMU固件失败。
照片、寄存器和指令证据见 `../run133/hardware-20261104-1148.json`。

## 修复范围

- 保留kIOMapInhibitCache arena，避免恢复WB后HFI双向索引同缓存行的竞态；不建立物理别名。
- 新GmuHostMemory.h以对齐volatile uint32_t逐字清零、复制和读取比较；拒绝非4字节地址/长度。
  固件源仍允许非对齐，使用原loadLe32读取缓存中的源数据。
- 分配器仅对cached页表使用bzero；167页NC arena不调用通用bulk函数。
- DDR payload不再memcpy/memcmp；HFI、VRB、trace不再memset或非volatile批量写入。
  补布局偏移对齐检查；初始化完成后仍dsb，cached页表继续PoC发布。
- Run133的CM3释放、FW ready、HFI控制器和真实GET_VALUE/关联ACK全部保留，不退回探针。
  Run132三个时钟源码和Run133其他GPU/触控/显示/按键实现不变。

## 产物与观察

```text
artifacts/current/run134/UniXNU-fairlady-run134-nc-word-access-boot.img
90,505,216 bytes
SHA256 3bcb63a0721a697eb513e7ad6532f54aa8ec9f56c6c1f9baea81f1ce921c172f

GPU A840 gmu-hfi-ack fw=4/4
GMUM E=3 n=11 pg=167 cb=<bank> hw=167/167 sid=5 on=1
GMUB s=7/0 fw=100 h=1 ack=1 d=<raw> e=0 rst=0 at=<address> v=<raw>
```

只换boot，不重刷21H461根盘。成功须同时满足s7/0、fw100、h1、ack1、e0、rst0；
d是查询原始结果，不是渲染/频率测量证明。失败拍完整GMUB/GMUM/TOUCH即可，无需长等。
仍六行HUD；错误70–85及冷启动细节见 `../run133/README.md` 和 `GmuBootSeq.h`。

## 本地验收

ASan/UBSan覆盖实际分配器cached/uncached分支，使用NC分支一旦调用bzero就失败的替身；
验证完整0xa7000清零、越界哨兵、非对齐源复制、读回及无效地址/长度拒绝。
原真实固件、167页ECATS/HFI/VRB/trace、完整冷启动/ACK模型及触控/UFS/panic/PLL回归保持。
不能把x86 ASan通过当成Device属性验证，故另用生产ARM64编译器/参数/环境检查Mach-O及LLVM IR：
NC helper中只有volatile i32目标访问，无bulk调用、DC ZVA或SIMD寄存器；
实际GmuMemory.o不含DC ZVA，实际HFI/VRB初始化IR有volatile32写且无bulk调用。
同脚本反汇编Run133发布内核，精确核对panic PC与LR调用点，防止误定位。
报告 `out/current/run134/analysis/nc-memory-assembly.json`。

```sh
python3 patches/run134/build.py
python3 patches/run134/test.py
python3 patches/run134/hardware-audit.py
python3 patches/run134/gpu-reference.py
python3 drivers/BootProgress/Test/early-alignment.py out/current/run134/build/fairlady/kernel/kernel.macho --report out/current/run134/analysis/early-source-alignment.json
python3 drivers/BootProgress/Test/early-alignment.py out/current/run134/prelink/kernel.prelinked.macho --report out/current/run134/analysis/early-prelink-alignment.json
python3 patches/run134/verify.py
python3 patches/run134/snapshot.py
```

## 边界

发布时离线验证通过；后续实机已通过NC/167页并停在AO读回误拒绝，见页首。代理未操作手机。
完整源码relink/prelink，无二进制指令patch。
正确Run36 shim/UEFI/DTB、4GiB/1GiB RAM Data、cpus=1、208项var、物理盘写入关闭保持。
仍缺完整HFI perf/bw/feature/core-start、新AP DDR floor、secure SQE/AQE与CP提交及GPU加速；
无真实SEP/数据加密，运行资格false。历史镜像/发布时快照不覆盖。
完整记录：`docs/history/run134-nc-word-access.md`。
