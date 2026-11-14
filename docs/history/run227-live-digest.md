# Run227：每一拍都带上阶段摘要

## Run226结果

```
GPUE r=0 | C2 O=1/0/0 S=0 t=8
GPUR M=65bc E=0 b=0 op=13/0 q=1/1 r=0 cm=20/20/0 kg=3
```

实时行按预期出现：探针建好设备、`commit()` 返回后立刻可见，并且每秒推进 `t`。`M=65bc` 确认就是 16 秒等待循环。`t` 到 16 后写最终行，但实机在显示交接前没有拍到那张。

为避免“只有最后一秒能看到关键信息”，本轮把阶段摘要放进**每一拍**。

## 本轮改动

- `FairladyMetalRuntime.rs` 把阶段环摘要抽成 `stage_digest()`（线程本地复用缓冲，避免每秒分配），并在每拍的行里加入 `ST=<stage>/<arg> SB=<begin>/<end>/<driver returned>`。
- `metal-probe.c` 在 `dlopen` 成功后立即解析 `tu_fairlady_sync_counters`，`fairlady_metal_publish()` 从此每条实时行都追加 `Q=<进入>/<内核调用>/<返回>`。

一行样例：

```
GPUE r=0 | C2 O=1/0/0 S=0 t=8 ST=8/0 SB=1/0/0 Q=1/1/0
```

## 本地验证

六项回归与 `audit.py`、`audit-packed.py` 通过；`runtime-progress.patch` 按本轮源码重新生成；打包策略只读、原始 crypto/verified-root/受信密钥不变、UFS 归档仅替换预期成员、物理写入 OFF。

## 发布与观察

只换 boot，继续原 21H461 根盘：

`artifacts/current/run227/UniXNU-fairlady-run227-turnip-metal-boot.img`

100,257,792 字节，SHA256 `9a10e06b43a3aee07ec0bc3300acccebc0a443a248f848f99efe57c731e21947`。预链接 128,131,072 字节，128 MiB 余量 6,086,656。源码归档 `out/current/run227/analysis/source-snapshot.tar.gz`。

观察点（任意一拍都有效）：

- `ST=8` 且 `SB=1/0/0`：提交已开始、驱动调用尚未返回；
- `Q=1/1/0`：已发起内核 Submit 且未返回 —— 卡在内核提交；
- `Q=1/0/0`：还没发起内核调用 —— 卡在 Turnip 的等待或锁；
- `ST=9`：提交已返回，卡点在提交之后。
