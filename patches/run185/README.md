# Run185：IOSurface锁/解锁与UFS超时支线

Run184实测创建/布局通过，初始锁或解锁返回KERN_DENIED（u13/35），尚未导入；另一次panic为UFS根盘读取超时，CPU显示已copy147/0。

- `mach-trap-gate.patch`、`SurfaceMachGate.h`、`GpuSurfaceAccess.h`：Mach100仅允许原精确签名/root探针通过当前task端口查到的IOSurfaceRootUserClient、正确provider、lock2/unlock3及固定参数；不清除任务位图，不放行其他端口/调用号。
- `surface-traps.patch`、`gpu-probe.c`：记录真实快速trap结果，区分lock/unlock与进入客户端前/后失败；原导入/16轮直接共享页验收保留。
- `RootCommands.h`：只读READ期限1秒改30秒；不重试/取消/复位，不放松DMA失败隔离或根盘校验，非已证明UFS硬件根因消失。
- `test.py`、`access-test.cpp`、`ufs-tests/`：真实授权/入口/解析器、11类用户创建/锁故障、原GPU与延迟UFS命令回归。
- `hardware-run184.json`：照片及可靠观察；旧发布物不覆盖。

构建 `python patches/run185/build.py`，归档 `python patches/run185/snapshot.py`。
镜像 `artifacts/current/run185/UniXNU-fairlady-run185-iosurface-lock-boot.img`，只换boot。
成功 `n=16/16 i=2/8 ok=1 u=21/0`。失败保留完整GPUUSR末行，u26/27初始锁/解锁、28/29读锁/解锁、62/63已进入快速trap后返回错误。
本地回归/10对象ARM64重链/独立拆包通过。14:27实机已确认 `s5/0 c1 n16/16 i2/8 ok1 p0 u21/0 x4/0`，真实IOSurface导入、GPU写入、直接共享页/保护区检查、回读、释放/关闭全部通过；记录 `hardware-20261107-1427.json`。
原发布boot/编译源码/源码归档不覆盖；本次实测晚于原归档。尚非Metal/3D/Hello GPU合成或长期稳定证明，UFS超时是否解决仍待实测。原panic渲染、CPU显示/触控、正确Run36固件和物理写入OFF保持。
完整记录 `docs/history/run185-iosurface-lock.md`。
