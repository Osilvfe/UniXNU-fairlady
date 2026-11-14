# Run188：IB外层线程/完成协议

Run187实测BO8/8和两个导入通过，但首IB在RAW返回成功后的gpuIdle失败e212；旧版未区分busy/故障/健康分支，不能据此断定唯一硬件根因。证据在`patches/run187/hardware-20261107-1855.json`。

- `GpuIndirectSeq.h`、`GpuIndirectWire.h`：36词绘制主体留在内存IB，线程同步、IB调用、WAIT_FOR_IDLE、最终设备fence及线程恢复移到15词RAW父流；不改SMMU/电源/安全或放宽等待条件。
- `GpuUserWire.h`：FGPU ABI6，旧wire大小不变，签名/授权边界保持。
- `GmuBoot.cpp`、`GpuUser.h`：缓存原gpuIdle分支/AO值及实际私有设备fence，无额外在途GX读取；未知完成保留命令、pin/映射/引用。
- `GpuStart.cpp`、`hud-test.cpp`：失败行优先e/z及n/i/b/p/u，实际生产格式80列回归，无新增HUD行/滚屏或panic修改。
- `submit-test.cpp`、`SurfaceFailures.inc`、`test.py`：外层/IB层级、旧信封拒绝、IB不返回不执行父流完成戳、六空闲分支、原GPU/导入/显示/panic/UFS回归。

构建`python patches/run188/build.py`，归档`python patches/run188/snapshot.py`。
镜像`artifacts/current/run188/UniXNU-fairlady-run188-ib-framing-boot.img`，90,648,576字节，SHA256 `ecf100da6c724dc09a16aeda02549a6a18e93a66f33acdb8b643303c7ad7aed1`。**只换boot**。
成功：四块可见，`n16/16 i2/8 b8/8 v8/<正数> ok1 u21/0`。失败：拍完整GPUUSR，重点`e`、`z=分支/AO/设备fence`；z4空闲条件未满足、z5后置健康失败、z6空闲已过但后续验收失败。
本地回归/8对象重链/正确Run36拆包通过。19:16实机四块可见、`s5/0 n16/16 i2/8 b8/8 v8/1 ok1 p0 e0 u21/0`、alive60秒：8轮IB/设备fence、共享页/保护区/回读、可见呈现及释放/关闭通过。证据`hardware-20261107-1916.json`。Run188固定为新IB基线，原boot/编译源码/归档保留，观察晚于原归档。
当时系统copy0、未交接，不代表交接后补绘、长期稳定或UFS故障已通过；不是通用NativeAdreno/异步队列或Hello/Metal/3D加速。保留Run186实测基线和Run187原发布物，原根盘/CPU显示/触控/六行HUD/panic/物理写入OFF保持。
完整记录`docs/history/run188-ib-framing.md`。
