# Run225：阶段环与提交路径计数

## Run224结果

```
GPUE r=0 | C2 O=1/0/0 L=1/1/0 S=0 A=0/1 D=0 None W=17/17/0 X=4/0
```

- `O=1/0/0`：`commits_handed_off=1`（命令缓冲已交给调度器）、`commits_taken_in=0`、`scheduler_passes=0`。
- `L=1/1/0`：调度器线程睡过一次，提交唤醒过它一次，但 16 秒内**一趟都没跑完**。

也就是说：线程被正确唤醒，却卡在“醒来之后、一趟结束之前”。这个区间里主要就是提交路径（含驱动的 `vkQueueSubmit`）与它取的锁，因此本轮直接把这段路的阶段记录打开。

## 本轮改动

### 1. 打开运行时阶段环并导出摘要

metal2vulkan 自带 `stage_trace` 环（默认关闭，需 `SHENG_DIAG`）。探针在建设备前 `setenv("SHENG_DIAG","1")`，并在超时后调用新导出的 `nmb_stage_digest`：

- `ST=<stage>/<arg>`：环里最新一条记录的阶段与参数。阶段号：`5` 已交给调度器、`6` 调度器已收下、`8` 提交开始、`9` 提交返回、`16` 提交内部步骤（`arg==3` 即驱动的 `vkQueueSubmit` 已返回）。
- `SB=<begin>/<end>/<driver returned>`：提交开始、提交返回、驱动调用返回各自的条数。

### 2. Turnip 提交路径计数

`tu_knl_darwin.cc` 增加并导出：进入 `darwin_queue_submit` 的次数、发起内核 Submit 调用的次数、这些调用返回的次数（`Q=`）。`tu_fairlady_sync_counters` 的导出尺寸随之扩到 10 项。

失败行因此变为：

```
C<raw> O=<handed>/<taken>/<passes> S=<submitted> <err> ST=.. SB=.. Q=.. W=..
```

## 本地验证

六项回归与 `audit.py`、`audit-packed.py` 通过；`runtime-progress.patch` 与 `turnip-sync.patch` 按本轮源码重新生成，反向应用仍逐字节还原基线。打包策略只读、原始 crypto/verified-root/受信密钥不变、UFS 归档仅替换预期成员、物理写入 OFF。

## 发布与观察

只换 boot，继续原 21H461 根盘：

`artifacts/current/run225/UniXNU-fairlady-run225-turnip-metal-boot.img`

100,257,792 字节，SHA256 `5597e538285de43bb119f0c6122f3544320cf44bd89aa99003010f950910ad76`。预链接 128,131,072 字节，128 MiB 余量 6,086,656。源码归档 `out/current/run225/analysis/source-snapshot.tar.gz`。

观察点：

- `ST=8/x` 且 `SB=1/0/0`：卡在“提交开始”之后，尚未走到驱动调用返回；
- `Q=1/1/0`：已进入 `darwin_queue_submit`、已发起内核 Submit 调用，但调用未返回 —— 卡在内核提交里；
- `Q=1/0/0`：还没发起内核调用，卡在 Turnip 的等待/取锁；
- `ST=9/..`：提交已返回，卡点在提交之后（监视/完成侧），另查 `D`/`wakes_completion_waiters`。
