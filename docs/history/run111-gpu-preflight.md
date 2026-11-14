# Run111：触控重绑定诊断与 A8xx GPU 预检（不启用加速）

更新：2026-10-31。源内核、宿主模型、镜像封装与容器验收通过，实机待测；未操作手机、未刷写。

## Run110 实机反馈

用户补拍的 Run110 照片（`2026-10-31-19-03-33-673.jpg`）显示：

```text
TOUCH T1/05 report r=0 v=0 n=25 f=25 b=1f e=2
RUN110 RAM=4096/4096M DATA=4/0 init=208 W=OFF
HUD copy=0/ffffffff retire=0 sample=?:0 n=0
AKS RAM on=1 o=53 q7/17/35=52/112/3 last=17 rc=0
```

`n=f=25`、`b=1f`、`e=2` 说明本版已建立绑定并收到过触点，同时出现过 2 次损坏包；
用户此前“最初点击时 n/f/b/e 全为 0”在重启后未能复现。因此不能把全零直接判为绑定失败
或硬件故障，更可能是触屏尚未启动/绑定时的点击，或事件驱动在某个时机换成 inactive。
`b=1f` 也不代表 UI 已消费，`e=2` 也不代表坏包根因已解决。

## 触控改动

1. `findEvents()` 跳过 inactive 的 `IOHIDEventDriver`；`bindEvents()` 遇到已 inactive 的
   旧事件源时释放并重新查找，避免热插拔后一直绑定到失效对象。
2. `TouchStart` 的阶段细分为 `provider`、`meta`、`allocate`、`init`、`attach`、`start`；
   未就绪时分别显示 `wait-data`（sample=RAM Data stage，r=data status）与
   `wait-keys`（sample=按键 stage），worker 创建前显示 `queued`。这样下一张 HUD 能区分
   “没启动”“启动到哪一步”“初始化失败”。
3. 损坏包恢复分支严格限定 `stage == "corrupt"`，任意 `-74` 不再被误当可恢复坏包。

未改变：合法帧 8ms 恢复、坏包 8/16/32/64/128/250ms 限速、计数饱和、只释放确实持有的触点、
致命 header/长度/坐标/传输错误仍停止、v2 CRC/重试不放宽。

## GPU：只做 A8xx 预检，不碰硬件

沿用固定上游 `NativeAdreno-myron` a8xx 分支
`5bbeb3b8d049a637a595090319835a49e58a8b56` 的 A840 公共层，并在真实内核里编译
`Ring`/`CpInit`/`Irq`/`Timer` 四个组件、`FairladyGpuPreflight` 和内核胶水 `GpuStart.cpp`，
构成独立的 `libFairladyGpu.a`。

预检内容：

- 板级 profile 必须精确匹配 15T：chipid `0x44050a01`、GPU `0x03d00000`、
  GMU `0x03d37000`、GPU SMMU `0x03da0000`、streams `{0,1,2,5}`；任一不符即 `BadArgument`。
- 四个组件都选择 `NativeAdrenoChipA8xx`，并核对 generation 8、CP error bits `0x007f007f`。
- 固件只登记清单（`gen80200_sqe.fw`、`gen80200_aqe.fw`、`gen80200_gmu.bin`、
  `gen80200_zap.mbn`）是否存在，**不校验内容、不上传**。当前镜像没有放入任何 gen80200
  固件，因此结果固定为 `need-fw`、`fw=0/4`；即使四份齐全也只返回 `NotReady`/`need-power`。
- 报告始终 `mmio_authorized=false`、`acceleration_enabled=false`：没有寄存器读写、
  没有 GMU 上电、没有 SMMU 编程、没有 GPU 用户态、没有扫描输出接管。

`fairlady-gpu=1` 且 RAM Data 就绪（stage4/status0）后，在独立 worker 运行一次预检；
不再重复创建。预检结果作为 RUN 行的后缀显示：

Data 尚未就绪时 GPU 阶段为 `wait-data`；本镜像没有 gen80200 固件，预检结束后为 `need-fw`。

```text
RUN111 RAM=4096/4096M DATA=4/0 init=208 W=OFF GPU A840 need-fw fw=0/4
```

异常时附加 `r=<hex>`；HUD 仍是四行（显示、TOUCH、RUN+GPU、AKS），不增加第五行。
panic 输出也会打印同一 GPU 状态行，方便定位。

## 验收

- 宿主 ASan/UBSan：A8xx 四组件选择、错误板/stream 拒绝、固件清单乱序/重复/缺名拒绝，
  且清单无论是否齐全都不会授权 MMIO 或加速；四行 HUD 组合 RUN+GPU 后缀通过。
- 触控 500 坏包恢复、fatal header 停止、v1 协商长度、真实 GENI PIO/SE DMA、
  实际 timer/release、SMMU 冲突拒绝等 Run110 测试继续通过。
- 原生 207 槽 HID ABI、源码/预链接 MMU-off 对齐、正确 Run36 FD/Shim/DTB、
  四份源码差异正反向检查、FAT 回读通过。
- 五项预链接资格仍 false，`hardware_tested=false`；GPU 只有软件预检，不是 GPU 可运行。

## 镜像与测试

```text
artifacts/current/run111/UniXNU-fairlady-run111-gpu-preflight-boot.img
90,333,184 bytes
SHA256 4e416e17e847e2c831fae0e97a517c35aa83b11af0407d51af0c015c57b8091d
```

源码内核 SHA256 `77c2edeedb44daa4297f79551fde19d3f6a2f200b91f361ba5755ed372174667`；
预链接 SHA256 `91ffb9170baa441f10b7ae5a6653923ef43052cb55ef3b63af7f81075dfb3cb1`。
沿用 Run92 根盘，SHA256 `fd43ee7035ce185ce4215ac93fdc006fd784a54b3b7442e21457c226cbe03093`，
**无需重刷 unixnu**。

```sh
fastboot boot artifacts/current/run111/UniXNU-fairlady-run111-gpu-preflight-boot.img
```

屏幕重点（四行）：

1. `HUD copy=...` 是否继续变化；
2. `TOUCH T1/05 <phase> ... n/f/b/e`：phase 为 `wait-data`/`wait-keys` 表示还没到启动，
   `provider`/`meta`/`allocate`/`init`/`attach`/`start` 表示卡在哪一步，`report` 表示在收包；
3. `RUN111 ... W=OFF GPU A840 need-fw fw=0/4`：本版预期就是 `need-fw`，因为镜像内没有
   gen80200 固件，这不是新 panic；
4. `AKS RAM ...` 与服务状态。

轻点/滑动数次即可判断 n/f 是否增长、b/e 是否变化；无需长时间盲等或强制复现 panic。
下一阶段若要真正推进 GPU，需要先取得并验证 gen80200 四份固件，再做 GMU 电源/时钟、
独立 GPU SMMU 与 CP/ring 的最小上电序列；GPI、边缘 0x800、睡眠唤醒仍未实现。

Run106–110 原快照不覆盖；本轮另存源码/配方/证据快照，不是独立从零构建包。
仍 4 GiB 真实 RAM、1 GiB RAM Data、init208、无 SEP/密码/数据加密保护，RAM Data 重启丢失，
物理写入关闭。
