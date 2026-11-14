# Run214：`thread::sleep` 的 EINVAL 与无阻塞等待

## Run213实测

照片归档于 `out/current/run214/analysis/hardware/run213-20261109-1547.jpg`（SHA256 `6ec01f9852ee497345c2b5db9215d5223bb92f86cd97f24e231e1dfe8b6a97d4`）：

```
GPUE assertion `left == right` failed?  left: 22? right: 4 @unix.rs:594 m=65bc
GPUR M=65fe E=65fe b=0 op=13/0 q=1/1 r=0 cm=18/18/0 kg=3
```

上一轮的 panic 记录按设计工作：payload、`unix.rs:594` 与最后检查点`65bc`一次给全。

对照同一 rustc 提交（`48a229ceaefd4985c50990b14116b6d856af0985`）的`library/std/src/sys/thread/unix.rs`，594 行正是：

```rust
let r = nanosleep(ts_ptr, ts_ptr);
if r != 0 {
    assert_eq!(r, libc::EINTR);        // 594
```

Darwin 分支不走`clock_nanosleep`，而是`libc::nanosleep`失败后把`errno`当作返回值；因此`left: 22`就是 **EINVAL**，`right: 4`是断言期望的 **EINTR**。`m=65bc`是我们 tick 循环里“读完状态、即将睡眠”的标记，所以失败的调用就是`std::thread::sleep(1s)`本身。

### EINVAL 来自哪里

Darwin 的`nanosleep`在 libSystem 中经`__semwait_signal`落到`semaphore_timedwait_trap`。本仓库内核源码`bsd/kern/kern_sig.c`的`__semwait_signal_nocancel()`仅在 Mach 返回`KERN_SUCCESS / KERN_ABORTED / KERN_OPERATION_TIMED_OUT`时映射为正常结果，其余一律`return EINVAL`。也就是说：**Mach 信号量定时等待在这个用户态环境里失败**，标准库把它当成参数错误，进而断言失败。

`tv_nsec == 0`（整秒睡眠）与`usleep`的区别不影响结论：失败发生在信号量层，而不是时间参数校验。

## 本轮改动

### 探针侧不再依赖阻塞睡眠

`finish_compute()`的 tick 间隔改为`spin_wait(Duration::from_millis(1000))`：

- 用`Instant`测量预算，`std::hint::spin_loop()`自旋，每 4096 次`yield_now()`让出一次 CPU；
- 同时以 4000 万次迭代为硬上限，即使单调时钟不可用也不会挂死；
- 完全不触碰`nanosleep`/`__semwait_signal`/Mach 信号量，因此不会再产生这条 panic。

tick 标记（`0x65b0..0x65bb`）、`0x65bc`、`0x65ad`与完成判定逻辑保持不变。

### 为什么不是最终修复

运行时自身在多处调用`std::thread::sleep`（`contexts/mod.rs`、`pipeline/*`、`device/compiles.rs`、`hang.rs`等）。若这些路径被命中，工作线程会带着同样的 panic 退出，完成通知可能永远不到达。本轮先在探针自己的等待路径上排除该故障，用`status()`轮询确认计算是否真的完成：

- 若`M`推进到`6504`，说明提交与完成都能走通，运行时内部的 sleep 没有被触发；
- 若停在`65b0..65bb`后返回`Error/Committed`，说明完成通知链路本身需要修，下一步应处理内核侧 Mach 信号量或运行时等待路径，而不是继续加探针。

## 本地验证

- `test-progress.py`：新增`spin_wait(Duration::from_millis(1000))`与迭代上限断言，并确认生产文件不再包含`std::thread::sleep(`调用；反向补丁仍可逐字节还原。
- `test-panic.py`、`test-crash.py`、`test-metal-message.py`、`test-sync.py`、`test-turnip.py`、宿主机 ASan/UBSan、完整重链与封装/签名/指令/根盘策略审计通过；物理写入仍为 OFF。

## 发布与观察

只换 boot，继续原 21H461 根盘：

`artifacts/current/run214/UniXNU-fairlady-run214-turnip-metal-boot.img`

100,245,504 字节，SHA256 `5e97a7b15afa78732d4af9cad58150c571c9cb309247c0c09fc0750c613adfe0`。预链接 128,131,072 字节，128 MiB UEFI 读取上限余量 6,086,656 字节。源码归档 `out/current/run214/analysis/source-snapshot.tar.gz`。

观察点：

- `M`在`65b0..65bb`之间大约每秒前进一格：说明自旋等待正常、轮询在跑。
- 直接跳到`6504`：compute 验收通过，进入渲染（本轮最想看到的结果）。
- 停在`65bb`并出现`GPUE ... Committed/Error`：完成通知没有到达，需要按上面的分支继续修运行时等待路径。
- 出现新的 panic 文本：仍会带`文件:行`与`m=`，直接照此定位。

完整离屏通过仍是`M650f/E0/b0/q=N/N`、N>0 及实际像素检查。Run36 UEFI/shim/DTB/签名/FAT、4 GiB/1 GiB RAM Data/init208、触控/原 panic/六行 HUD、UFS 30 秒/无重试、物理写入 OFF 保持。
