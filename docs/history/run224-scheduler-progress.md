# Run224：调度器交接与通道推进计数

## Run223结果

```
GPUE r=0 | C2 S=0/0/0 H=0/0/0/0/0/0 A=0/1 None W=17/17/0 X=4/0
GPUR M=14 E=e00002d5 b=0 op=13/0 q=1/1 r=0 cm=19/19/0 kg=3
```

- `r=0`：进程内 `nanosleep` 定义生效，睡眠链路修好（`SLP m=0 s=0 r=0 u=0 c=0 t=31`）。
- `S=0/0/0`：`command_buffers_submitted`、`batches_submitted_at_commit`、`batches_submitted_by_waiters` 全为 0 —— **从未发生 `vkQueueSubmit`**。
- `H=0/0/0/0/0/0`：宿主步骤、门闩、提交检查、检查信号、事件值、早期提交六项持有原因**全部为 0**，调度器并没有按住任何队首。
- `A=0/1`：完成跟踪没有武装，只有一次停泊。
- `W=17/17/0`：内核 `WaitFence` 17 次全部成功。

结论进一步收窄：既然提交为零、持有也为零，问题在“批次交给调度器”之前或其入口——`commit` 是否真的把批次交了出去、调度器线程是否跑过一趟，都还未知。

## 本轮改动

失败行改为调度器交接与推进计数：

```
C<raw> O=<handed_off>/<taken_in>/<passes> L=<sleeps>/<wakes_commit>/<gpu_waits> S=<submitted> A=<arms>/<parks> D=<wakes_completion_waiters>
```

- `O=0/…`：`commit` 根本没把批次交给调度器（查 `commit_settled` 的路径与 `Hand`）；
- `O=1/0/0`：已交出，但调度器线程一趟都没跑（线程没起来或被堵在入口）；
- `O=1/1/0` 或 `passes>0` 而 `S=0`：趟跑过了却没提交，说明去重/顺序判断把它留下了（不同于 `H` 的六项持有）；
- `L` 的 `sleeps`/`wakes_commit` 说明线程是否睡着、提交是否唤醒过它；
- `D`（完成等待者被通知的次数）说明 `Completion::watch` 是否被调用。

## 本地验证

六项回归与 `audit.py`、`audit-packed.py` 通过；`runtime-progress.patch` 按本轮源码重新生成；打包策略只读、原始 crypto/verified-root/受信密钥不变、UFS 归档仅替换预期成员、物理写入 OFF。

## 发布与观察

只换 boot，继续原 21H461 根盘：

`artifacts/current/run224/UniXNU-fairlady-run224-turnip-metal-boot.img`

100,253,696 字节，SHA256 `e9b3dfe92f072c5a66965ff65606f433b6c509821d7c7ed750eb7e4fe54c3979`。预链接 128,131,072 字节，128 MiB 余量 6,086,656。源码归档 `out/current/run224/analysis/source-snapshot.tar.gz`。

观察点：

- `O=0/0/0`：`commit` 没交出批次，下一步查 `commit_settled` 与 `Hand` 分支；
- `O=1/0/0` 且 `L=0/0/0`：调度器线程从未启动或卡在入口，查线程创建与 `run_at_user_interactive`；
- `O=1/0/0` 且 `L>0`：线程在睡，`wakes_commit=0` 说明提交没有唤醒它，查 `wake_thread`；
- `O=1/1/0`／`passes>0`、`S=0`：趟里没选出可提交批次，查顺序/去重判定。
