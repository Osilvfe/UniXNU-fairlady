# Run114：GPUCC 只读探针 + UFS 首错保留

Run113 已在实机确认 panic 文本能完整渲染（标题、caller、`fb=`、FORMAT、MESSAGE、
诊断、`HALTED`、嵌套 panic 与条带进度均可见）。Run114 在保留该修复的前提下同时推进两条线：

- **panic 线**：不改 panic 触发条件，修 UFS 诊断把“后续后果”误当成首错的问题。
- **GPU 线**：嵌入四项 `gen80200` 固件，并在真实内核里对 GPUCC 窗口做一次只读探测，
  为下一步的 CX/GX 上电确认 canoe 寄存器偏移。

## UFS 诊断修复

Run113 的 panic 记录里，超时命令显示 `ocs=0f`、`dbSeen=1`、`isSeen=0`，随后
`result=e00002c2`。`e00002c2` 只是超时后 `gHost.ready=false` 的后续参数拒绝，
真正的首错是 `UfsTransferEnd::Timeout`。本版只改可观测性与错误分类，不重试、不复位：

- `hostRead4k`/`hostWrite4k` 在 `!gHost.ready` 时返回 `kIOReturnNotReady`，不再与
  参数错误共用 `kIOReturnBadArgument`。
- 新增 `firstResult`/`firstOcs`/`end` 诊断字段；`recordTransport` 只记录首次失败，
  后续 `NotReady`、块层失败与媒体发布失败都不能覆盖它。
- panic 诊断行改为
  `stage=... result=<最后> first=<首错>/<ocs> end=Completed|Fatal|Timeout`。
- 原生 UFS 源码（`NativeUfs-fairlady`）随镜像重新编译，宿主六组 ASan/UBSan 测试通过；
  `first=e00002d6/0f end=Timeout` 与“超时后下一次读返回 NotReady、首错不变”有显式断言。

**未做**：门铃 未消费时的受控 HCE 复位、完成但 `OCS!=0` 的只读命令重试。
两者会改变控制器状态机，需在拿到更多现场后再实机验证。

## GPU 进展

- 四项固件已从本机 `vendor_firmware` 复制到 `out/inputs/gpu-firmware/21H461/` 并校验，
  现在嵌入内核；HUD 的 `fw=` 计数应为 `4/4`（Run113 为 `0/4`）。
- `GpuProbe.cpp` 只映射 GPUCC `0x03d90000..+0x9800`，以 `kIOMapInhibitCache` 只读扫描
  `0x9000..0x9200`，输出 `GPUC cx= hw= gx= ahb= n=/at`。不写 GPUCC，不碰
  `kgsl_3d0` 引擎窗口，不上传固件到 GMU，不给 GPU 上电。
- 探测只在固件清单与板级 profile 预检通过后执行；失败显示 `GPUC unavailable r=...`。

## HUD 变化

从四行变五行，新增最后一行：

```text
GPUC cx=9080 hw=9094 gx=905c ahb=90bc n=3/9080
```

`cx/hw/gx/ahb` 是假设偏移的读值；`n` 是扫描中“读值非 0/非 ffffffff”的候选数，
`at` 是第一个候选偏移。它用于证伪 kaanapali 假设，不代表已经找到 canoe 的 GDSC。

## 构建与验收

```sh
python patches/run114/build.py
python patches/run114/test.py
python patches/run114/hardware-audit.py
python patches/run114/gpu-reference.py
python drivers/BootProgress/Test/early-alignment.py out/current/run114/build/fairlady/kernel/kernel.macho --report out/current/run114/analysis/early-source-alignment.json
python drivers/BootProgress/Test/early-alignment.py out/current/run114/prelink/kernel.prelinked.macho --report out/current/run114/analysis/early-prelink-alignment.json
python patches/run114/verify.py
python patches/run114/snapshot.py
```

宿主覆盖：五行 HUD 与 `GPUC` 行、UFS 首错/`end` 保留、原生 UFS 六组测试、A8xx 四组件
ASan/UBSan、触控协议/恢复、panic 格式化前可见与重绘幂等、早期对齐、Run36 容器与 FAT 回读。
五项预链接资格仍 false，`hardware_tested=false`。

## 镜像

```text
artifacts/current/run114/UniXNU-fairlady-run114-gpucc-probe-boot.img
90,484,736 bytes
SHA256 d0e2d38f4255faff5fb6adebf4cd1b011e3d70287823611e60f3418e3b3a34c6
```

无需重刷 unixnu；根盘 SHA 不变。实机重点：五行 HUD 的 `GPUC` 行是否出现、`fw=4/4` 是否成立、
`n/at` 是否给出可复核的候选偏移；若 panic，记录首错行是否显示 `first=... end=Timeout`。
