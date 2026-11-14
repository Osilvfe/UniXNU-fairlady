# Run192：多资源驻留、MB级BO与用户态只读映射

后续实测通过：2026-11-08 12:35照片`L4/4 R12/12 g26/44/26 m2 a4 v20/6 ok1 p0 e0 u48/0`及四个左右双色块，四资源驻留/921页Surface/只读BO映射与释放闭环通过。证据`hardware-20261108-1235.json`晚于原归档；原boot/冻结编译源码/归档保持。尚非系统GPU合成，以下为原发布时说明。

继承Run191实测基线，一次推进资源/VM阶段：4个BO/Surface同时驻留、稳定独立GPU地址、独立MB级BO backing、只读NC用户映射、交错目标绘制与全部同伴资源检查。FGPU ABI10，selector13–24；不修改苹果用户态，不发布空壳系统加速器。

## 实现

- `GpuVmSeq.h`：32MiB下半区、4×8MiB槽、18页固定拓扑；沿真实页表路径定位叶子、发布全部变更L3页，再双context TLBSYNC。审计全部驻留页及空洞，保留原A/B同IOVA回归。
- `GpuOwnedBuffer.h`、`GmuMemory.cpp`：BO数据独立动态分配，最多4MiB＋4KiB guard；原64KiB池仅保留旧BO和各资源私有元数据/fence。prepare、VA/PA/NC验证、完成/释放与异常保留共享生产生命周期。
- `GpuResourceWire.h`、`GpuResourceCore.h`：资源查询返回稳定GPU地址；8个不可变程序；CPU_MAP/UNMAP只允许当前签名拥有者的私有BO，直接创建只读NC任务映射，不接受用户指定任务或映射权限。映射不含私有fence，重复/外来/释放后句柄拒绝，映射期间拒绝释放，正常close自动清理。
- `GpuRenderSeq.h`：每份程序绑定实际资源地址，不再逐帧改映射/共用固定目标；原4KiB命令页16槽不扩张。
- `GpuTaskImport.cpp`、读回路径：最多1025个真实非连续导入页；分段回读由整面反复cache维护改为一次全量验收＋每段维护与检查，避免MB资源的平方级工作。
- `gpu-probe.c`：两块约1MiB BO和512×384、720×1280 IOSurface同时存活。2个只读BO映射、8程序/16条新IB同时驻留；3轮交错执行，每轮每资源检查全部4个资源像素、prefix、pitch padding、guard及稳定GPU地址。新12帧24IB，连原路径共26次发布/44IB/26次释放，20次实际像素CPU快照呈现。

## 测试

`python patches/run192/build.py`构建/回归/重链/拆包，`audit.py`核对实际ARM64指令与基线，`snapshot.py`保存并逐字节回读源码归档。ASan/UBSan覆盖真实C探针、VM/RAW/PM4、1025页边界、多资源故障保留、分配/prepare/PA/NC/map/complete故障、映射生命周期、线性回读及原显示/panic/UFS回归。主机模拟通过不等于手机实测。

只换boot：`artifacts/current/run192/UniXNU-fairlady-run192-resource-vm-boot.img`，90,677,248字节，SHA256 `264b245098c6fd7775e659a093b623a182cd3683a750b70c0fcbca4fef4749fc`。8对象重编译/源码重链、ASan/UBSan和独立封装/47个STR/DSB审计通过，硬件待测。保持原根盘、正确Run36 UEFI、4GiB/1GiB RAM Data、init208、CPU显示/触控、六行HUD、原panic、物理写入OFF和UFS30秒READ期限；Run191镜像/冻结源码/归档不变。

成功：`L=4/4 R=12/12 g=26/44/26 m=2 a=4 v=20/<正数> ok=1 p=0 e=0 u=48/0`。m为成功BO映射累计数，a为同时存活资源峰值。四图块均为左右两色、各块颜色顺序轮换；不再是2×2格。失败保留完整HUD，尤其e/z/u；u49/50/51为映射/全部同伴检查/撤销映射。

仍仅线性BGRA8888、完整覆盖的1–4矩形、同步受控2D；最大宽高2048、pitch8192/64字节对齐、offset≤4096/64字节对齐，字节上限仍独立约束，不能同时用满所有维度。没有shader、Metal/Turnip/NativeAdreno ABI2、通用异步队列、零拷贝或Hello GPU合成。呈现仍为CPU复制。硬件待测，完整发布信息见`docs/history/run192-resource-vm.md`。
