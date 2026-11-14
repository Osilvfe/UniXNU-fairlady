# Run226：等待期间的实时进度行

## 问题

Run225 打开阶段环后，实机在显示交接前始终没有出现 `GPUE` 行。原因有两层：

1. 探针的失败行要到 16 秒等待结束才写，而探针启动本身可能要 100 秒以上；
2. 显示交接之后内核 HUD 是否还继续绘制并不保证，交接后的写入可能根本不会被看到。

所以“没有 `GPUE`”既可能是探针没走到，也可能是 HUD 已经不再刷新。需要一个在等待**期间**就能看到的进度行。

## 本轮改动

### 1. 运行时实时发布

`metal-probe.c` 新增 `fairlady_metal_publish(text)`：按既有 96 字节契约重写 `/private/var/ngpu/metal-error.txt`，并带上 `r=<睡眠结果>` 前缀；内核每次轮询都会重读该文件。

`FairladyMetalRuntime.rs` 在三个点调用它：

- `open()` 成功后：`r=.. | device ready`；
- `commit()` 返回后：`r=.. | C2 committed`；
- 16 秒等待的每一拍：`r=.. | C2 O=<handed>/<taken>/<passes> S=<submitted> t=<秒>`。

因此只要探针走到建好设备，HUD 就会先显示 `device ready`；提交后一秒内显示 `C2 committed`，之后每秒更新一次计数。16 秒结束仍会写最终失败行（含 `ST/SB/Q/W`）。

## 本地验证

六项回归与 `audit.py`、`audit-packed.py` 通过；`runtime-progress.patch` 按本轮源码重新生成；打包策略只读、原始 crypto/verified-root/受信密钥不变、UFS 归档仅替换预期成员、物理写入 OFF。

## 发布与观察

只换 boot，继续原 21H461 根盘：

`artifacts/current/run226/UniXNU-fairlady-run226-turnip-metal-boot.img`

100,257,792 字节，SHA256 `38315420e33ed9686d0597c57120754f56969b5f9a3cd038deda38c4e939b3be`。预链接 128,131,072 字节，128 MiB 余量 6,086,656。源码归档 `out/current/run226/analysis/source-snapshot.tar.gz`。

观察点：

- `device ready` 出现：探针已建好设备，采集到 GPU；
- `C2 committed` 出现后一直不变成 `C2 Completed`：确认卡在提交路径，且 `t=` 每秒增长说明主线程存活；
- 若连 `device ready` 都看不到而屏幕已交接：说明 HUD 已停止刷新，需要改为更早的显示窗口或另设输出通道；
- 最终行 `ST/SB/Q` 仍然给出卡点位置。
