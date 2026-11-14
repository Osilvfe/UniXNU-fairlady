# Run190：持久GPU命令子分配与直接IB取指

在Run189实测多IB基线上，将每批复制/清除的暂存命令改为创建时一次发布、稳定GPU地址的持久命令子分配。21:06实机alive65秒、`n16/16 i2/8 b8/8 g10/20/10 v8/1 ok1 p0 e0 u21/0`及4/3/2/1色带，10次发布/20个IB/10次释放、共享面分区像素、设备fence和CPU呈现/关闭通过。

- `GpuCommandPool.h`、`GmuMemory.cpp`：原已映射16KiB分配的第三页、16个256字节槽、完整页/原分配边界审计、唯一内部代次、双引用和零化释放，无新SMMU图或权限。
- `GpuBatchSeq.h`、`GmuBoot.cpp`：直接持久地址取指、批次期间不改GPU主体，保持原36词主体/15–27词父流和未知DMA隔离。
- `GpuUserWire.h`、`GpuUserCore.h`：ABI8能力、显式WAIT后退休，close保守清理；尚非通用BO或异步NativeAdreno接口。
- `command-tests.inc`、`UserProbeMock.inc`、`submit-test.cpp`、`hud-test.cpp`：页中1024字逐个破坏、跨session/旧代次/引用/WAIT故障、持久字节不变与80列g计数；保留原全部回归。

构建`python patches/run190/build.py`；审计`python patches/run190/audit.py`；归档`python patches/run190/snapshot.py`。均保留已发布基线，不覆盖镜像或源码归档。
镜像`artifacts/current/run190/UniXNU-fairlady-run190-command-bo-boot.img`，90,656,768字节，SHA256 `989314fcc011a097c4c3f3b94629bc219923d119d9a8e21049c412ddf2d7b561`。**只换boot**。

`g`为实际GPU命令发布/完整验收IB/释放计数。四图块图案与Run189相同，3分区阶梯仍符合预期；不要求重复同一探针。
证据`hardware-20261107-2106.json`。首次实测boot/native原字节已恢复并独立验证；重复重链仅N_OSO调试时间戳不同，详见`out/current/run190/analysis/tested-release-restoration.json`。
正确UEFI/根盘/CPU显示/触控/六行HUD/panic/物理写入OFF保持，尚非Hello/Metal/3D或长期稳定证明。
完整记录`docs/history/run190-command-bo.md`。
