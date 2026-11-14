# Run216：CPU 上限击杀与阻塞等待

## Run215实测

照片归档于 `out/current/run216/analysis/hardware/run215-20261109-1640.jpg`（SHA256 `a943cf4da11071199671b1201fe91f126723eca4e22f4a1013d9e04662d0b539`）：

```
GPUE X=9 M=65bc stderr empty
GPUR M=65bc E=0 b=0 op=13/0 q=1/1 r=0 cm=19/19/0 kg=3
```

内核保存的退出状态只有 `9`。Darwin 的 `W_EXITCODE(ret, sig)` 是 `(ret << 8) | sig`（`bsd/sys/wait.h:158`），因此 `9` = **退出码 0、信号 9**，即被 SIGKILL 终止；而 `exit_with_reason(p, W_EXITCODE(0, SIGKILL), ...)` 正是 `kern_exit.c` 里 Mach 异常与 jetsam 的收尾路径。

继续追到唯一合理的触发者：`bsd/kern/kern_memorystatus.c:4603` 的

```c
jetsam_on_ledger_cpulimit_exceeded()      /* JETSAM_REASON_CPULIMIT */
```

它在该线程的 CPU 限额被突破时以 SIGKILL 结束进程。探针的 `spin_wait` 让主线程 100% 占用 CPU 整整 1 秒，正好踩中 launchd 作业（`ProcessType=Interactive`）的线程 CPU 上限。**Run214 与 Run215 的“消失”是同一个原因：CPU 上限击杀，而不是探针自身故障。**

顺带确认：Run213 的 `thread::sleep` panic 是另一个独立问题（`__semwait_signal` 的 Mach 信号量等待失败返回 EINVAL），与本轮的击杀无关。

## 本轮改动

### 用条件变量阻塞，绝不空转

`block_wait(budget)`：

```rust
static LOCK: Mutex<()> = Mutex::new(());
static CHANGED: Condvar = Condvar::new();
let guard = LOCK.lock()...;
CHANGED.wait_timeout(guard, budget)...;   // pthread 条件变量，不走 __semwait_signal
start.elapsed() >= budget / 2             // 是否真的阻塞过
```

- 条件变量走 pthread 的 psynch 路径，不触碰`nanosleep`/Mach 信号量，因此不会产生 Run213 的 panic。
- 若平台立刻返回（没有真正阻塞），函数返回 `false`，调用方**停止等待**、只做轮询，绝不回退到自旋——避免再次触发 CPU 上限击杀。
- 首次等待后用检查点报告结果：`0x65bd` = 真正阻塞，`0x65be` = 未阻塞（后续不再等待）。
- tick 标记 `0x65b0..0x65bb`、`0x65bc`、`0x65ad` 与完成判定逻辑保持不变；`spin_wait` 已整体删除。

## 本地验证

- `test-progress.py`：断言生产文件中存在 `block_wait(Duration::from_millis(1000))`、`0x65bd/0x65be` 报告点，且**不再存在** `spin_wait`、`std::thread::sleep(`、`yield_now()`。
- `test-panic.py`、`test-crash.py`、`test-metal-message.py`、`test-sync.py`、`test-turnip.py`、宿主机 ASan/UBSan、完整重链与封装/签名/指令/根盘策略审计通过；物理写入仍为 OFF。

## 发布与观察

只换 boot，继续原 21H461 根盘：

`artifacts/current/run216/UniXNU-fairlady-run216-turnip-metal-boot.img`

100,245,504 字节，SHA256 `95a450516f09c74bb4bfa47b86803c1a39fd4e98f53ea23ac856999bf21f17d0`。预链接 128,131,072 字节，128 MiB UEFI 读取上限余量 6,086,656 字节。源码归档 `out/current/run216/analysis/source-snapshot.tar.gz`。

观察点：

- `GPUE X=...` 再出现 `X=9`：说明还有别的 100% CPU 路径（不在本探针的等待里），需要按同样的方法换掉。
- `M` 每秒前进且**没有** `GPUE` 行：阻塞等待生效，正在等 GPU 完成。
- 出现 `65be`：条件变量没有阻塞，后续改纯轮询；此时 tick 会飞快走完并返回超时状态。
- 直接 `6504`：compute 验收通过，进入渲染。

完整离屏通过仍是 `M650f/E0/b0/q=N/N`、N>0 及实际像素检查。Run36 UEFI/shim/DTB/签名/FAT、4 GiB/1 GiB RAM Data/init208、触控/原 panic/六行 HUD、UFS 30 秒/无重试、物理写入 OFF 保持。
