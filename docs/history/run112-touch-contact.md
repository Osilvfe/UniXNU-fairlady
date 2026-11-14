# Run112：触点计数与 GPU 固件接入位

更新：2026-10-31。源内核、宿主模型、镜像封装与容器验收通过，实机待测；未操作手机、未刷写。

## Run111 实机反馈

用户照片（`2026-10-31-20-13-05-805.jpg`，alive=21）：

```text
HUD copy=0/ffffffff retire=0 sample=?:0 n=0
TOUCH T1/05 report r=0 v=0 n=161 f=161 b=1f e=7
RUN111 RAM=4096/4096M DATA=4/0 init=208 W=OFF GPU A840 need-fw fw=0/4
AKS RAM on=1 o=7 q7/17/35=5/2/0 last=7 rc=0
```

这版第一次给出可独立的结论：

- 触控处于 `report`，`b=1f`（5 个 HID 事件驱动绑定），`n=f=161`，说明绑定与 HID 提交在本次启动
  确实成功，且损坏包累计到 `e=7` 后仍持续解码新帧——Run110 的限速恢复路径在实机生效，
  不再像 Run109 那样三次损坏就永久停轮询。
- `n` 只在 `s3910_poll()` 解出 0x11 报告且 `handleReport` 成功时增加，但**不区分手指按下与全抬起**，
  所以 `n=161` 不能直接当作 161 次触摸。Run112 补这一层区分。
- `GPU A840 need-fw fw=0/4` 是预期值：镜像未含 `gen80200` 固件，预检只登记清单并返回
  `NotReady`；没有 MMIO、固件上传、GMU 上电或加速。
- `copy=0/ffffffff` 出现在 `alive=21`，属早期采样；Run104 的首帧在更晚才出现，
  不能用这一张判显示链路失败，也不代表 SpringBoard 已放弃绘制。

## 修改

1. 触点计数：解码到至少一个有效触点时累加 `fairlady_touch_contacts`，并记录该帧第一个触点的
   `slot/x/y`。HUD 的 TOUCH 行扩为：

   ```text
   TOUCH T1/05 report r=0 v=0 n=161 f=161 c=52 b=1f e=7 x=1234 y=567
   ```

   其中 `n`=成功 HID 报告、`f`=解码帧、`c`=含有效触点的帧、`x/y`=最近触点坐标（0–32767 归一化）。
   若 `n` 增长而 `c` 不增长，就是只有抬手/空帧，不能宣称触摸输入有效；`c` 增长且坐标变化才是
   真实手指轨迹的直接证据。行宽仍在 80 列内。

2. GPU 固件接入位：新增 `gpu-firmware.py`，从 `out/inputs/gpu-firmware/21H461/` 读取
   `gen80200_sqe.fw`、`gen80200_aqe.fw`、`gen80200_gmu.bin`、`gen80200_zap.mbn`。
   只有四件齐全且大小在 64 B–4 MiB 时才生成 `FirmwareBlobs.cpp` 并编译进内核；
   缺目录、缺文件或尺寸异常时生成空表，行为与本轮完全一致。

   预检仍然只做 inventory：固件存在时 HUD 从 `need-fw fw=0/4` 变为
   `need-power fw=4/4`，但 `mmio_authorized=false`、`acceleration_enabled=false`，
   没有上传、没有 GMU 电源/时钟、没有 SMMU 编程。**`fw=4/4` 也不表示 GPU 可运行。**

   设备固件来自用户自己的 Android 分区，不进 Git、不进归档；获取方式：

   ```sh
   adb shell 'ls -l /vendor/firmware /vendor/etc/firmware /odm/firmware 2>/dev/null | grep gen80200'
   adb pull /vendor/firmware/gen80200_sqe.fw out/inputs/gpu-firmware/21H461/
   adb pull /vendor/firmware/gen80200_aqe.fw out/inputs/gpu-firmware/21H461/
   adb pull /vendor/firmware/gen80200_gmu.bin out/inputs/gpu-firmware/21H461/
   adb pull /vendor/firmware/gen80200_zap.mbn out/inputs/gpu-firmware/21H461/
   python patches/run112/gpu-firmware.py
   ```

   若实际目录不是 `/vendor/firmware`，以 `ls` 结果为准；`zap.mbn` 可能在 `/odm/firmware`。

3. 触控其它策略不变：合法帧 8ms、坏包 8/16/32/64/128/250ms、计数饱和、只释放持有触点、
   致命错误仍停止、`-74` 恢复只认 `stage=="corrupt"`。

## 验收

- 宿主 ASan/UBSan：真实 tick 函数在 500 个坏包后继续排队，随后有效触点帧使
  `contacts=1`、`last_slot` 与归一化 `x/y` 更新；fatal header 仍停止并释放。
- 固件模块：缺失目录、四件齐全、单件超限三种情况分别验证，生成表为 0/4/0 项；
  四件齐全时生成的文件包含四个名称，且不改变 `mmio_authorized`/`acceleration_enabled`。
- 四行 HUD 组合新增 `c/x/y` 字段仍为四行且宽度合规；207 槽 HID ABI、早期对齐、
  Run36 固件/容器回读、源码差异正反向检查通过。
- 五项预链接资格仍 false，`hardware_tested=false`；GPU 仍无 MMIO/上传/加速资格。

## 镜像与测试

```text
artifacts/current/run112/UniXNU-fairlady-run112-touch-contact-gpu-fw-boot.img
90,333,184 bytes
SHA256 fd98e537395682f0de8badd9d717675aea0e674a7203f2e04231dbed85b1cc26
```

源码内核 SHA256 `c6a267a5e7501a6db9b74ded9b9dbf2bf7998814c66dd0c90694ecfadc6e1de8`；
预链接 SHA256 `f13e991e327aea8b638d1c24d1811489e8405c9495636b731c38f0298d683a02`。
沿用 Run92 根盘，SHA256 `fd43ee7035ce185ce4215ac93fdc006fd784a54b3b7442e21457c226cbe03093`，
**无需重刷 unixnu**。

```sh
fastboot boot artifacts/current/run112/UniXNU-fairlady-run112-touch-contact-gpu-fw-boot.img
```

屏幕重点：

1. `TOUCH ... c=` 是否随手指按下增长，`x/y` 是否随滑动变化；只有 `n` 增长而 `c` 不变即为空帧。
2. `e` 增长后 `n/f/c` 是否继续增长（恢复是否持续有效）。
3. `RUN112 ... GPU A840 need-fw fw=0/4`（本轮仍为预期值）。
4. 至少等到数分钟：`HUD copy=` 是否变为非零、是否出现 Hello/锁屏；`alive=21` 时的 copy=0 不作结论。

本版不需要重刷根盘；RAM Data 重启丢失，无 SEP/密码/加密保护，物理写入关闭。
