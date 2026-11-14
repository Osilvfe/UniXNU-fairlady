# Run222：完成跟踪的轮询计数与围栏等待计数

## Run221结果

实机仍然停在：

```
GPUE Committed after 16 s None
GPUR M=14 E=e00002d5 b=0 op=13/0 q=1/1 r=0 cm=19/19/0 kg=3
```

中途（`alive=40`，约 64 秒）拍到的一行是 `GPUE SLP m=0 s=0 r=16 u=0 c=0 t=31`。这一行**不能**用来判断 Run221 的转接是否生效：`/private/var/ngpu/metal-error.txt` 位于持久 Data 上，新探针尚未启动时 HUD 读到的是上一轮留下的旧文本。真正的新探针失败行（`Committed after 16 s None`）直到探针跑完 16 秒等待才被写入，而那时 SLP 行已被覆盖。

不过本轮确认了两件更重要的事：

1. `q=1/1` 说明内核提交已经退休，问题不在提交环节；
2. 16 秒等待循环用的是 `Condvar::wait_timeout`（`block_wait`），并不经过 `nanosleep`，所以 `nanosleep` 转接**本来就不在这条路径上**；停滞发生在 metal2vulkan 的完成跟踪线程里。

也就是说，只盯 `SLP r=` 无法推进，必须直接观察完成跟踪线程做到哪一步。

## 本轮改动

### 1. 失败行携带完成跟踪计数

`finish_compute()` 在 16 秒超时后用 `command_buffer.device().work_counts()` 读取：

- `C<raw>`：Metal 状态原始值（`2` = Committed）；
- `tl=`：跟踪线程等待时间线值的次数（`timeline_waits`）；
- `fw=`：等待显式围栏的次数（`fence_waits`）；
- `mw=`：醒来时发现信号其实已到达的次数（`missed_completion_wakes`）；
- `ca=`：完成等待“武装”次数（`completion_arms`）；
- `pw=`：等待者进入条件变量停泊的次数（`completion_waiter_parks`）。

这些计数把“没有线程在轮询”和“在轮询但值一直不到”分开：`ca=0` 表示完成跟踪根本没有武装，问题在调度/门闩；`tl` 随秒增长而 `mw=0` 表示轮询正常、信号源缺失。

### 2. Turnip 侧围栏等待计数

`tu_knl_darwin.cc` 新增文件级计数并以 `tu_fairlady_sync_counters` 导出：

- 内核 `WaitFence` 调用次数、成功次数、超时次数；
- 最近一次提交围栏号与在飞数量；
- `vk_darwin_sync` 被置为 FENCE 的次数（`dw_sync_signals`）；
- `darwin_sync_wait`/`darwin_queue_submit` 在时间线条件变量上睡眠的次数。

探针 `dlsym` 该符号后把 `W=<calls>/<success>/<timeout>` 与 `X=<signals>/<cond waits>` 追加到失败行，于是同一条 HUD 就同时给出运行时轮询与驱动围栏两侧的证据。

### 3. 失败行同时带上睡眠结果，panic 前移

探针把 `sleep_survey()` 的 `with_remainder` 结果保存为 `r=<hex>` 前缀写进最终失败行，不再依赖会被覆盖的旧文件。`fail()` 改为把任意线程的首个 panic 摘要放在最前，因为 HUD 只显示前 74 个字符，panic 的位置（`@file:line m=<checkpoint>`）比计数更关键。

## 本地验证

- 六项回归与 `audit.py`、`audit-packed.py` 全部通过；`turnip-map-tests.json` 记录 `fence_wait_counters_linked=True`，导出表含 `_tu_fairlady_sync_counters`；`crash-tests.json` 记录失败行确实合并睡眠结果与围栏计数。
- `turnip-sync.patch`、`runtime-progress.patch` 已按本轮源码重新生成，反向应用仍逐字节还原上游/沿革基线。
- 打包策略只读、原始 crypto/verified-root/受信密钥不变、UFS 归档仅替换预期成员、物理写入 OFF。
- 未做全局签名/沙箱/root 放宽，也未伪造 Metal 或任意映射。

## 发布与观察

只换 boot，继续原 21H461 根盘：

`artifacts/current/run222/UniXNU-fairlady-run222-turnip-metal-boot.img`

100,253,696 字节，SHA256 `8d61f0ff3b5b1cd976adf4bb7189a8e986c9ea7c284d95f38738591155a663b8`。预链接 128,131,072 字节，128 MiB 余量 6,086,656。源码归档 `out/current/run222/analysis/source-snapshot.tar.gz`。

失败行读法（`GPUE r=.. | C2 tl=.. fw=.. mw=.. ca=.. pw=.. W=../<ok>/<to> X=<sig>/<cond>`）：

- `r=0`：`nanosleep` 转接生效；`r=16`：未生效，转接没覆盖到该调用点；
- `ca=0` 或 `pw=0`：完成跟踪从未武装/停泊，查调度门闩而不是 GPU；
- `tl` 增长而 `mw=0`，且 `W` 的成功数为 0：驱动侧从未看到围栏完成，下一步查内核 `WaitFence`/提交退休的可见性；
- `X` 的信号数不增长：提交路径没有给该同步对象置 FENCE，查 `darwin_queue_submit` 的 signals 列表与时间线广播（`timeline_cond` 目前没有任何 broadcast，已列为下一个重点）。
