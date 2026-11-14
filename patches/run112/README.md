# Run112：触点计数与 GPU 固件接入位

Run111 实机照片显示 `TOUCH T1/05 report r=0 v=0 n=161 f=161 b=1f e=7`：绑定成功、
坏包累计 7 次后仍继续解码，Run110 的限速恢复在实机生效。但 `n` 不区分手指按下与全抬起，
本版补触点计数；同时给 GPU 预检加上“有固件才嵌入”的接入位。

## 改动

- 触点：解码帧含至少一个有效触点时累加 `c`，并记录第一个触点的 `slot/x/y`。
  HUD：`TOUCH T1/05 report r=0 v=0 n=.. f=.. c=.. b=.. e=.. x=.. y=..`。
  `n` 增长而 `c` 不变表示只有空帧/抬手，不能当作真实触摸。
- 触控策略不变：8ms 正常、坏包 8–250ms 限速、计数饱和、只释放持有触点、
  致命错误停止、`-74` 恢复只认 `stage=="corrupt"`、inactive 事件源重绑定。
- GPU：`gpu-firmware.py` 从 `out/inputs/gpu-firmware/21H461/` 读取 gen80200 四件；
  齐全且尺寸合规才生成 `FirmwareBlobs.cpp` 编入内核，否则空表（与本轮一致）。
  有固件时预检从 `need-fw fw=0/4` 变为 `need-power fw=4/4`，仍然
  `mmio_authorized=false`、`acceleration_enabled=false`，无上传/上电/时钟/SMMU/加速。

固件是用户设备的 Android 分区文件，不进 Git 或快照；拉取命令见
[记录](../../docs/history/run112-touch-contact.md)。**`fw=4/4` 不等于 GPU 可运行。**

四行 HUD、正确 Run36 固件、原 29 组件与 codeless 驱动、按键/显示/keystore 归档、
21H461 根盘、4 GiB/1 GiB、init208 与启动参数均不变。

## 构建与验收

```sh
python patches/run112/build.py
python patches/run112/test.py
python patches/run112/hardware-audit.py
python patches/run112/gpu-reference.py
python drivers/BootProgress/Test/early-alignment.py out/current/run112/build/fairlady/kernel/kernel.macho --report out/current/run112/analysis/early-source-alignment.json
python drivers/BootProgress/Test/early-alignment.py out/current/run112/prelink/kernel.prelinked.macho --report out/current/run112/analysis/early-prelink-alignment.json
python patches/run112/verify.py
python patches/run112/snapshot.py
```

宿主 ASan/UBSan 覆盖 500 坏包恢复与触点坐标更新、A8xx 四组件与预检、
固件缺失/齐全/超限三态；207 槽 HID ABI、早期对齐、Run36 容器与源码差异检查通过。
五项预链接资格仍 false，`hardware_tested=false`。

## 镜像

```sh
fastboot boot artifacts/current/run112/UniXNU-fairlady-run112-touch-contact-gpu-fw-boot.img
```

90,333,184 bytes，SHA256 `fd98e537395682f0de8badd9d717675aea0e674a7203f2e04231dbed85b1cc26`。
**无需重刷 unixnu**。按下并滑动，先看 `c`/`x`/`y` 是否变化，再看 `e` 增长后 `n/f/c`
能否继续增长；GPU 行预期 `need-fw`；显示结论至少要等到数分钟、`copy` 不再为 0 之后再判断。
