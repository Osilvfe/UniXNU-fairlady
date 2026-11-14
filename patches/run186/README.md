# Run186：GPU产物可见呈现测试

以Run185实测IOSurface导入为基线，接通GPU实际像素到原CPU显示链的有界测试带；不是零拷贝、Metal/3D或Hello GPU加速。

- `GpuPresentCore.h`、`GpuPresent.{h,cpp}`：八次有序完成快照、事务发布、固定内核存储、四块缩放显示、Busy/边界/panic保护。
- `GpuUserWire.h`、`GpuUserCore.h`、`GpuUser.cpp`、`GmuBoot.cpp`、`gpu-probe.c`：ABI4 selector7，精确导入对象/读回/fence验收后呈现，不开放任意PM4或物理地址。
- `visible-overlay.patch`：原BootProgress扫描输出保护区内接入，交接后补绘；原panic捕获和重绘不变。
- `GpuStart.cpp`：原GPUUSR增加`v=快照数/CPU呈现数`，仍为六行HUD。
- `present-test.cpp`、`present-console.c`、`test-console.py`、原测试：实际生产core/console/后端联测，surface释放后呈现、边界、回放和panic优先回归。
- 继承的Mach/IOKit、UFS补丁只作来源记录；本轮复用Run185准确策略对象/UFS库，不重新放开权限。

构建`python patches/run186/build.py`；归档`python patches/run186/snapshot.py`。
镜像`artifacts/current/run186/UniXNU-fairlady-run186-gpu-visible-boot.img`，90,644,480字节，SHA256 `ae29034364c9c64b52cbd208ea90d6c83984f71a8f0261579e738f3239b10500`。**只换boot**。

屏幕六成高度应出现四块蓝/浅蓝/棕/深蓝，GPUUSR看`n=16/16 i=2/8 v=8/<正数> ok=1 u=21/0`。失败只要完整HUD，u30为呈现提交错误。只需一张全屏照片，无需密集采集。
本地ASan/UBSan、真实8对象编译/重链/拆包通过。18:03照片alive0x47（71秒）确认四块可见，`s5/0 n16/16 i2/8 v8/1 ok1 u21/0`：GPU→真实IOSurface→内核完成快照→CPU可见测试闭环实机通过。证据`hardware-20261107-1803.json`。
当时系统copy0/ffffffff、retire0，尚未交接，不据此判显示回归或认为交接后补绘已验收；尚非Metal/3D/Hello GPU加速或长期稳定证明。Run186固定为可见测试基线，原发布boot/编译源码/源码归档不覆盖，本次观察晚于原归档。
Run185实测基线与原归档保留，原根盘/正确Run36 UEFI/CPU显示/触控/六行HUD/panic/物理写入OFF保持；UFS故障尚未认定解决。
完整记录`docs/history/run186-gpu-visible.md`。
