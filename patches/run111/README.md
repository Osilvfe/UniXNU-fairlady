# Run111：触控启动阶段诊断＋A8xx GPU 只读预检

Run110照片显示 `TOUCH T1/05 report r=0 v=0 n=25 f=25 b=1f e=2`：绑定已建立、收到过触点、
也遇到过2次损坏包；但用户先前“最初点击时n/f/b/e全为0”在重启后未复现。
本版不再猜测，把启动阶段直接画到HUD，并在事件源inactive时重新绑定。

## 触控

- `findEvents()` 跳过inactive的`IOHIDEventDriver`；`bindEvents()` 释放已inactive的旧事件源后重找。
- `TouchStart` 阶段：`provider`、`meta`、`allocate`、`init`、`attach`、`start`；
  未就绪时`wait-data`（sample=Data stage，r=Data status）或`wait-keys`（sample=按键stage），
  worker创建前`queued`。失败不自动反复重启，不影响显示/按键。
- `-74` 恢复只接受`stage=="corrupt"`，任意-74不再误当可恢复坏包。
- 合法帧8ms、坏包8/16/32/64/128/250ms限速、计数饱和、只释放持有触点等Run110策略不变。

## GPU（预检，不是启用）

- 固定上游`NativeAdreno-myron` a8xx分支`5bbeb3b8d049a637a595090319835a49e58a8b56`的A840公共层。
- 真实内核编译`Ring`/`CpInit`/`Irq`/`Timer`/`FairladyGpuPreflight`/`GpuStart`，独立`libFairladyGpu.a`。
- 精确核对15T chipid/GPU/GMU/GPU SMMU/streams `{0,1,2,5}`、generation 8、CP error bits `0x007f007f`。
- 固件只登记`gen80200_sqe.fw`/`aqe.fw`/`gmu.bin`/`zap.mbn`是否存在，不上传、不校验内容。
  镜像未含这些固件，故HUD预期`GPU A840 need-fw fw=0/4`。
- 始终`mmio_authorized=false`、`acceleration_enabled=false`：无寄存器读写、无GMU上电、
  无SMMU编程、无GPU用户态、无扫描输出接管。四份固件齐全也只到`need-power`。

四行HUD不变：显示行、TOUCH行、`RUN111 ... W=OFF GPU A840 <phase> fw=n/4`、AKS行；
异常时GPU部分附`r=<hex>`，panic也打印同一行。正确Run36固件、原29组件与codeless驱动、
按键/显示/keystore归档、21H461根盘、4 GiB/1 GiB、init208不变；仅新增`fairlady-gpu=1`。

**本版没有GPU硬件或用户态资格；`need-fw`不是崩溃，也不是“GPU已跑起来”。**
下一步需要gen80200固件、GMU电源/时钟、独立GPU SMMU与CP/ring最小上电序列；
GPI、边缘0x800、睡眠唤醒仍未实现。详见[记录](../../docs/history/run111-gpu-preflight.md)。

## 构建与验收

```sh
python patches/run111/build.py
python patches/run111/test.py
python patches/run111/hardware-audit.py
python patches/run111/gpu-reference.py
python drivers/BootProgress/Test/early-alignment.py out/current/run111/build/fairlady/kernel/kernel.macho --report out/current/run111/analysis/early-source-alignment.json
python drivers/BootProgress/Test/early-alignment.py out/current/run111/prelink/kernel.prelinked.macho --report out/current/run111/analysis/early-prelink-alignment.json
python patches/run111/verify.py
python patches/run111/snapshot.py
```

宿主ASan/UBSan覆盖A8xx四组件选择、错误板/stream拒绝、固件清单乱序/重复/缺名拒绝，
以及“清单齐全仍不授权MMIO/加速”；同时执行真实timer 500坏包恢复、v1协商长度、
GENI PIO/SE DMA、SMMU冲突拒绝、四行HUD组合和panic优先。
207槽HID ABI、源码/预链接对齐、Run36固件/容器回读与源码差异正反向检查通过。
五项预链接资格仍false，`hardware_tested=false`。

## 镜像

```sh
fastboot boot artifacts/current/run111/UniXNU-fairlady-run111-gpu-preflight-boot.img
```

90,333,184 bytes，SHA256 `4e416e17e847e2c831fae0e97a517c35aa83b11af0407d51af0c015c57b8091d`。
**无需重刷unixnu**。看TOUCH phase判断启动卡点；轻点几次看n/f/b/e；GPU行预期`need-fw`。
若自然panic再拍caller/FORMAT/MESSAGE和GPU行，无需强制复现或长时间盲等。
RAM Data重启丢失，无SEP/密码/加密保护，物理写入关闭；本轮实机待测。
