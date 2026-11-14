# Run221：`nanosleep` 剩余时间指针的进程级转接

## Run220结果

用户读出的自检行（无照片）：

```
SLP m=0 s=0 r=16 u=0 c=0 t=31
```

- `m=0`：`nanosleep({0, 1 ms}, NULL)` 成功。
- `s=0`：`nanosleep({1 s, 0}, NULL)`，也就是标准库的整秒形状，**也成功**。上一轮“整秒被拒”的猜想被否定。
- `r=16`：`nanosleep({0, 1 ms}, &rem)` 返回 `16 = EBUSY`。**唯一失败的是带剩余时间输出的形状。**
- `u=0`、`c=0`、`t=31`：`usleep`、`semaphore_create` 与 1 ms 定时等待（`0x31 = KERN_OPERATION_TIMED_OUT`）全部正常。

结论：Darwin 在 `rmtp != NULL` 时把请求转给 `__semwait_signal` 的“可被中断并回报剩余时间”路径，在这里返回 EBUSY；请求本身与 Mach 信号量都没有问题。而 Rust 的 `thread::sleep` 恰好**总是**把同一个 `timespec` 同时作为请求与剩余时间传入，因此本进程内每个 Rust 睡眠都会失败。`unix.rs` 中 `assert_eq!(r, EINTR)` 在拿到 22/16 时 panic，完成跟踪线程随即死亡，命令缓冲便永远停在 `Committed`。

## 本轮改动

### 1. 进程级 `nanosleep` 转接

新增 `patches/run221/nanosleep-interpose.c`：

- 构造函数里用 `dlsym(RTLD_NEXT, "nanosleep")` 取得 libSystem 原实现；
- 替换实现丢弃剩余时间指针，只调用 `real_nanosleep(&wanted, 0)`；
- `remaining` 非空时：成功写 `{0,0}`，被信号打断时回填完整请求（只会让调用者多睡，不会早醒）；`errno` 原样保留；
- 通过 `__DATA,__interpose` 段登记 `nanosleep`，dyld 会在整个进程范围内（包括 Metal/Turnip 运行时自己创建的线程）改用替换实现。

这不是禁用检查，也不是伪造 Metal：只把内核不接受的“同指针请求+剩余”形状换成等价的“无剩余”形状，睡眠时长、错误码与可中断语义保持不变。

### 2. 构建与验证

`build-user.py` 把 `nanosleep-interpose.c` 编入真实探针，并在 `build-report.json` 里记录 `probe_interposes_nanosleep_without_remainder=True`；`test-crash.py` 断言源码含 `__DATA,__interpose`、`RTLD_NEXT`、`real_nanosleep(&wanted, 0)`，并要求签名后的探针实际带有 `__interpose` 段。

## 本地验证

- 六项回归（crash / progress / panic / metal-message / sync / turnip）全部通过；`crash-tests.json` 中 `nanosleep_interposer_in_signed_probe=true`。
- `audit.py`：指令、源码、持久命令路径与 Run197 保留审计通过。
- `audit-packed.py`：boot 100,245,504 字节、预链接 128,131,072 字节、128 MiB 余量 6,086,656；打包策略只读、原始 crypto/verified-root 字节与受信密钥不变、UFS 归档仅替换预期成员。
- 物理写入仍为 OFF，未做全局签名/沙箱/root 放宽。

## 发布与观察

只换 boot，继续原 21H461 根盘：

`artifacts/current/run221/UniXNU-fairlady-run221-turnip-metal-boot.img`

100,245,504 字节，SHA256 `2e51049d30e149522cf6f2ae35ea9dc4df8a8651d3c5b5e3c75c5841d5441b69`。源码归档 `out/current/run221/analysis/source-snapshot.tar.gz`。

观察点：

- `M` 从 `6503` 推进到 `6504`（render）、`6505`（import）、`650f`（成功）：说明完成线程恢复睡眠后已能推进。
- 首次出现 `| thread ... panicked at ...`：转接未覆盖到该调用点，按给出的位置继续修。
- 仍是 `Committed after 16 s` 且无 panic 后缀：说明睡眠已修好、完成线程是**卡在**某个未被 signal 的对象上，下一步追踪 `tu_knl_darwin.cc` 的 `darwin_queue_submit` / `darwin_sync_wait` 时序与 signal 来源。
