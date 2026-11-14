# Run223：提交前的持有原因与进程内 `nanosleep`

## Run222结果

```
GPUE r=16 | C2 tl=0 fw=0 mw=0 ca=0 pw=1 None W=17/17/0 X=4/0
GPUR M=14 E=e00002d5 b=0 op=13/0 q=1/1 r=0 cm=19/19/0 kg=3
```

逐项读：

- `r=16`：探针自己测到的 `nanosleep`（带剩余时间指针）仍是 EBUSY。失败行已把该值写进来，所以这次不是旧文件；**Run221 的 `__DATA,__interpose` 转接在这台机器上没有生效**。
- `C2`：Metal 状态原始值 2 = `Committed`（已提交，但整批尚未送出）。
- `tl=0 fw=0 mw=0 ca=0 pw=1`：完成跟踪线程**从未武装**（没有时间线等待、没有围栏等待、没有错过唤醒），只停泊过一次。
- `W=17/17/0`：Turnip 内核 `WaitFence` 调用 17 次、全部成功、零超时。
- `X=4/0`：4 次同步被置为 FENCE 状态，时间线条件变量上零次睡眠。

结论：GPU 围栏本身是好的（17 次全成功），但 metal2vulkan 的批次根本没进入“已监视”的队列，完成跟踪自然不会武装。停滞发生在**提交/调度器之前**——批次被某个持有原因按住了，或者调度器根本没轮到它。

## 本轮改动

### 1. 失败行改报提交与持有原因

`finish_compute()` 改为输出：

```
C<raw> S=<submitted>/<at_commit>/<by_waiters> H=<host steps>/<gate>/<checks>/<check signals>/<event values>/<earlier commits> A=<arms>/<parks>
```

对应 `work_counts()` 的 `command_buffers_submitted`、`batches_submitted_at_commit`、`batches_submitted_by_waiters`，以及 `heads_held_for_host_steps`、`heads_waiting_at_their_gate`、`heads_held_for_checks`、`heads_awaiting_check_signals`、`heads_held_for_event_values`、`heads_held_for_earlier_commits`。`S=0/0/0` 说明 `vkQueueSubmit` 从未发生；`H` 中非零项直接指出是哪个门闩把队首按住。

### 2. `nanosleep` 改为进程内定义

`__DATA,__interpose` 无效后，改为在探针里**直接定义** `int nanosleep(...)`：探针自身（含静态链接进来的 Rust 标准库）的所有引用在链接期就绑定到该定义，真实实现仍用 `dlsym(RTLD_NEXT, "nanosleep")` 取得。反汇编确认探针内已没有 `_nanosleep` 的导入桩；构建报告字段相应改为 `probe_defines_nanosleep_without_remainder`。

## 本地验证

- 六项回归与 `audit.py`、`audit-packed.py` 全部通过；`crash-tests.json` 断言探针内无 `_nanosleep` 导入桩，`turnip-map-tests.json` 仍记录 `fence_wait_counters_linked=True` 与导出 `_tu_fairlady_sync_counters`。
- `runtime-progress.patch` 已按本轮源码重新生成，反向应用仍逐字节还原 run199 基线。
- 打包策略只读、原始 crypto/verified-root/受信密钥不变、UFS 归档仅替换预期成员、物理写入 OFF。

## 发布与观察

只换 boot，继续原 21H461 根盘：

`artifacts/current/run223/UniXNU-fairlady-run223-turnip-metal-boot.img`

100,253,696 字节，SHA256 `b5ceb690fb942dc259c65d64f7bbaa7156fde2a1a554b6b2893a6fcf2f57c7b1`。预链接 128,131,072 字节，128 MiB 余量 6,086,656。源码归档 `out/current/run223/analysis/source-snapshot.tar.gz`。

观察点：

- `r=0`：进程内定义生效（本轮应出现）；`r=16`：仍有别的调用点绕过定义。
- `S=0/0/0` 且 `H` 中某项非零：队首被该原因按住，下一步按 `H` 的顺序查对应模块（宿主步骤 → 门闩 → 提交检查 → 事件值 → 早期提交）。
- `S>0` 而 `A` 仍为 0：提交已发生但监视未挂上，查 `Completion::watch` 的唤醒路径。
- `H` 全零且 `S=0`：调度器线程本身没有跑/被阻塞，查调度线程与其条件变量。
