# Run187：受控IB提交与显式设备fence验收

18:55实机失败：`n8/8 i2/0 b0/0 v0/0 p1 e212 u34/0`，原BO与两个导入通过，首IB在RAW返回后的gpuIdle失败，尚未完成或呈现。212的busy/健康分支当时未区分，不能断定唯一根因；证据`hardware-20261107-1855.json`。原发布boot/源码/归档保持，下文为发布时实现及本地验收。

基于Run186实测可见链，在同一版接入规范用户PM4验证/重定位、45词内存IB实际取指、当前对象fence验收，再做共享surface直接检查、可见呈现及释放。旧8轮BO直接RAW保留，8轮surface改为IB，不是重复旧色块路径。

- `GpuIndirectWire.h`：C/C++共享45词A840v2 A2D规范流，固定重定位token，无任意地址/额外包。
- `GpuIndirectSeq.h`：原NC ring第二页暂存、5词RAW信封执行CP_INDIRECT_BUFFER；精确包/页/设备fence/像素保护区验收后退休，未知DMA时保留命令与pin/映射/引用。
- `GpuUserWire.h`、`GpuUserCore.h`、`GpuUser.cpp`、`GmuBoot.cpp`：FGPU ABI5的有界SUBMIT/WAIT；旧fence/任意PM4/尾部/跨session拒绝，wait前禁止读/呈现/释放/重用，重复wait幂等。
- `gpu-probe.c`、`GpuStart.cpp`：8轮surface走新IB，原末行增加`b=提交/栅栏验收`，仍六行HUD。
- `UserProbeMock.inc`、`submit-test.cpp`、`SurfaceFailures.inc`、`test.py`：真实源码/用户C程序模型、逐词负例、45词PM4对原流一致性、缺取指/暂存破坏/ACK/fence/cache失败隔离。

构建`python patches/run187/build.py`；归档`python patches/run187/snapshot.py`。
镜像`artifacts/current/run187/UniXNU-fairlady-run187-ib-submit-boot.img`，90,644,480字节，SHA256 `c13cb8c4c8cfc4da7880d58eea948b2f9cd90fa3b5d711f4b13478428773416c`。**只换boot**。
成功看`n=16/16 i=2/8 b=8/8 v=8/<正数> ok=1 u=21/0`和实际四块蓝/浅蓝/棕/深蓝；失败保留完整HUD，u34提交、u35栅栏，GPU e210–215为前置/RAW/idle/fence/完整性/健康错误。

本地ASan/UBSan、8对象编译重链、独立正确Run36拆包通过，硬件待测。同步受限2D，不是NativeAdreno ABI2、通用异步队列、零拷贝或Hello/Metal/3D加速。原根盘/分区/CPU显示/触控/六行HUD/panic/物理写入OFF保持，Run186原发布物不覆盖。
完整记录`docs/history/run187-ib-submit.md`。
