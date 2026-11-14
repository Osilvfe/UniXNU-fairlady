# Run189：命令资源与多IB分区批次

在Run188实测单IB基线上，一次接入CPU端不可变规范PM4资源创建/复用/释放、1–4个实际IB的批次、每份IB不同像素分区及显式设备fence控制退休。仍是同步受限2D，不是完整NativeAdreno/Turnip/Metal或持久GPU命令BO。

- `GpuPattern.h`、`GpuBatchSeq.h`：精确完整分区、36词主体/256字节槽、15/19/23/27词父流、完整页/槽/设备fence验收及未知DMA隔离。
- `GpuUserWire.h`、`GpuUserCore.h`、`GpuUser.cpp`、`GmuBoot.cpp`：ABI7命令资源/批次接口、16槽/代次/引用、全部命令预检、wait后退休及close保守清理。
- `GpuTaskImport.cpp`、`GmuMemory.cpp`、`GpuPresentCore.h`：实际共享页分区检查、cache/保护区及有界CPU呈现，不用CPU生成假图案。
- `gpu-probe.c`：10份上传资源创建后实际覆盖用户源区，按1/2/3/4/4/3/2/1复用提交20个IB，分区直接检查/回读/呈现/释放。
- `command-tests.inc`、`UserProbeMock.inc`、`submit-test.cpp`、`hud-test.cpp`：命令池/代次/句柄/范围、每个IB贡献、缺取指/不返回/旧数据/保护区/缓存/完成/ACK等异常与退休回归。

构建`python patches/run189/build.py`；归档`python patches/run189/snapshot.py`。
镜像`artifacts/current/run189/UniXNU-fairlady-run189-multi-ib-boot.img`，90,656,768字节，SHA256 `a05e2bbb96237ca13f042996e68334cafa25da0cc45964aace671030e7fe1c34`。**只换boot**。

成功：`n16/16 i2/8 b8/8 q20/10/10 v8/<正数> ok1 p0 e0 u21/0`；q为完整验收IB数/资源创建/资源释放。
四图块从左到右为4色带、3色带、2色带、纯蓝，不再是四个纯色块。只需一张完整HUD和图案照片；失败看e/z/u，u36创建、37批次、35fence、38释放。
本地回归/8对象重链/正确Run36拆包通过，硬件待测；原Run188基线/正确UEFI/根盘/CPU显示/触控/六行HUD/panic/物理写入OFF保持。
完整记录`docs/history/run189-multi-ib.md`。
