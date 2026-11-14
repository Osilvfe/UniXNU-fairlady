# Run220：`nanosleep` 的参数形状与跨线程 panic 可见性

## Run219结果

用户直接读出 HUD（本轮无照片）：

```
SLP n=0 u=0 c=0 t=31
```

- `c=0`：`semaphore_create` 成功。
- `t=31`：`0x31 = 49 = KERN_OPERATION_TIMED_OUT`，正是 1 ms 超时的**正确**返回。
- `n=0`、`u=0`：`nanosleep({0, 1 ms})` 与 `usleep` 都成功。

也就是说 **Mach 信号量路径是正常的**，Run213 里 `__semwait_signal` 返回 EINVAL 不是“信号量整体不可用”。剩下的差异只有参数形状：标准库的 `thread::sleep(1s)` 传的是 `{tv_sec = 1, tv_nsec = 0}`，并且把同一个 `timespec` 同时当作请求与剩余时间（`nanosleep(ts, ts)`）；而自检用的是 `{0, 1 ms}`、`rmtp = NULL`。

## 本轮改动

### 1. 四种形状分别测量

自检扩展为：

```
SLP m=<{0,1ms}> s=<{1s,0}> r=<{0,1ms} + rmtp> u=<usleep> c=<semaphore_create> t=<semaphore_timedwait>
```

| 字段 | 调用 | 对应用户 |
| --- | --- | --- |
| `m` | `nanosleep({0,1ms}, NULL)` | 之前的自检 |
| `s` | `nanosleep({1s,0}, NULL)` | 标准库的整秒睡眠形状 |
| `r` | `nanosleep({0,1ms}, &rem)` | 带剩余时间的形状 |
| `u` | `usleep(1000)` | C 探针 |
| `c/t` | Mach 信号量 | `__semwait_signal` 的底层 |

只要 `s` 非 0 而 `m` 为 0，就confirm了“整秒（`tv_nsec == 0`）形状被拒”这一具体缺陷，修复点也随之确定。

### 2. 任意线程的 panic 进入失败信息

`panic-record.rs` 增加 `summary()`：返回首个 panic 的 `payload @file:line m=<检查点>`（没有则 `None`）。`Run::fail()` 现在把该摘要追加到失败原因之后，显示为

```
GPUE Committed after 16 s None | thread 'x' panicked at unix.rs:594 m=65bc
```

这条信息很关键：Run218/219 的 `Committed` 停滞意味着运行时的完成线程没有推进，而该线程若因 `thread::sleep` 的 EINVAL 断言而 panic，进程本身仍然存活、`metal-error.txt` 也只显示主线程的超时文本。把首个 panic 摘要带进来，就能直接看到“完成线程是怎么死的”。

## 本地验证

- `test-panic.py`：新增 `summary()` 与 `fail()` 追加逻辑的源码断言；宿主 Rust 用例继续验证首个 panic 胜出、位置与检查点、固定缓冲与 ASCII。
- `test-progress.py`、`test-metal-message.py`、`test-crash.py`、`test-sync.py`、`test-turnip.py`、宿主机 ASan/UBSan、完整重链与封装/签名/指令/根盘策略审计通过；物理写入仍为 OFF。

## 发布与观察

只换 boot，继续原 21H461 根盘：

`artifacts/current/run220/UniXNU-fairlady-run220-turnip-metal-boot.img`

100,245,504 字节，SHA256 `eb76790cce854884e985624419182b669b75fbb9b07fd83479382f96a1992f05`。预链接 128,131,072 字节，128 MiB UEFI 读取上限余量 6,086,656 字节。源码归档 `out/current/run220/analysis/source-snapshot.tar.gz`。

观察点：

- `SLP m=0 s=.. r=.. u=0 c=0 t=31`：重点看 `s`。
  - `s=16`（EBUSY/EINVAL）：整秒形状被拒，与 Run213 的 `left: 22` 对得上，修复方向是让内核接受 `tv_nsec == 0`；
  - `s=0`：整秒也可用，那么 Run213 的 EINVAL 另有来源（例如线程内信号量失效），需要看下一项。
- 失败信息里出现 `| thread ... panicked at ...`：完成线程的 panic 被捕获，直接给出位置；
- 仍未出现该后缀且 `Committed`：说明没有线程 panic，完成线程是**卡在**某个等待上，下一步查该等待的对象。

完整离屏通过仍是 `M650f/E0/b0/q=N/N`、N>0 及实际像素检查。Run36 UEFI/shim/DTB/签名/FAT、4 GiB/1 GiB RAM Data/init208、触控/原 panic/六行 HUD、UFS 30 秒/无重试、物理写入 OFF 保持。
