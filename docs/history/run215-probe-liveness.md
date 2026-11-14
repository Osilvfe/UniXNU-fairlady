# Run215：探针存活性的内核确证

## Run214实测

照片归档于 `out/current/run215/analysis/hardware/run214-20261109-1617.jpg`（SHA256 `fc9c6c16bc60074065fce6ffd5eb89fe7d65d34a8bdf3c165c21aacdea192dfb`）：

```
GPUE PROBE exited M=65bc; stderr empty
GPUR M=65bc E=0 b=0 op=13/0 q=1/1 r=0 cm=18/18/0 kg=3
```

`65bc` 是“读完状态、即将进入 1 秒等待”的标记。此后：

- 没有 Rust panic 文本（stderr 为空）；
- 没有 `CRASH` 记录（`metal-error.txt` 不存在）；
- 没有新的 tick（`65b0..65bb` 一个都没出现）；
- 内核仍显示 `E=0`（无驱动错误）、`q=1/1`（提交已退休）。

三种解释无法区分：进程被不可捕获的方式终止（SIGKILL / Mach 级 task 终止）、进程活着但永远卡在等待里、或者**我们的存活检测本身误判**——旧实现用 `proc_find(pid)` 加 `proc_uniqueid` 比较，只要有一次瞬时失败就把 `probeLife` 永久置为 2 并一直显示 “exited”。

## 本轮改动

### 1. 用内核记录的退出状态代替推断

`GpuProbeLaunch.c` 现在在首次看到探针进程时**保留一个 proc 引用**（`proc_find` 返回的引用直接保存，不再释放），之后每次刷新直接读该 proc：

```c
const int exited = proc_is_zombie(process);
probeExitStatus = exited ? process->p_xstat : 0xffffffff;
probeLife = exited ? 2 : 1;
```

- 引用保证 proc 在进程退出后仍然存在，因此 `p_xstat` 是内核自己记录的 wait 状态，不再是可能竞态的查表结果。
- 在拿到引用之前，`probeLife` 保持未知，**不再**凭一次 `proc_find` 失败就宣称 “exited”。
- 显示改为 `GPUE X=<xstat> ...`：`xstat >> 8` 是终止信号号，低 8 位是退出码。`X=900` 即 SIGKILL，`X=0` 是正常 `exit(0)`，`X=100` 之类是信号 1 加退出码 0。

### 2. 自旋等待去掉 `yield_now`

`spin_wait()` 现在只做 `std::hint::spin_loop()`，不再调用 `yield_now`（`swtch_pri` 也是 mach trap，属于本环境未验证的路径）。迭代上限提高到 4 亿次，仍以 `Instant` 预算为主、迭代上限兜底，保证不会挂死。

## 本地验证

- `test-metal-message.py`：宿主 C++ 用例覆盖新的存活逻辑——未拿到引用时不宣称退出、拿到后 `p_stat` 为僵尸才置 `2` 并带出 `0x900`、恢复运行态回到 `1`，以及 `GPUE X=900 M=... stderr empty` / `GPUE X=900 S:...` 两条显示分支。
- `test-progress.py`：断言 `spin_wait` 不含 `yield_now()`、迭代上限为 4 亿，检查点序列与完成判定不变。
- `test-panic.py`、`test-crash.py`、`test-sync.py`、`test-turnip.py`、宿主机 ASan/UBSan、完整重链与封装/签名/指令/根盘策略审计通过；物理写入仍为 OFF。

## 发布与观察

只换 boot，继续原 21H461 根盘：

`artifacts/current/run215/UniXNU-fairlady-run215-turnip-metal-boot.img`

100,245,504 字节，SHA256 `4715e591bd103d89bd90844f93ff4d4ec6290e4f3ee5e6f188ac4d6f338e9c35`。预链接 128,131,072 字节，128 MiB UEFI 读取上限余量 6,086,656 字节。源码归档 `out/current/run215/analysis/source-snapshot.tar.gz`。

观察点：

- `GPUE X=900 ...`：探针被 SIGKILL，属于外部终止；`X=<信号><<8` 可读出具体信号。
- 完全没有 `GPUE` 行、且 `GPUR M` 停在 `65bc`：探针**活着但卡住**，下一步查运行时等待路径（而不是继续当作“已退出”）。
- `M` 在 `65b0..65bb` 前进：自旋等待正常，等待窗口真正跑满。
- 直接出现 `6504`：compute 验收通过，进入渲染。

完整离屏通过仍是 `M650f/E0/b0/q=N/N`、N>0 及实际像素检查。Run36 UEFI/shim/DTB/签名/FAT、4 GiB/1 GiB RAM Data/init208、触控/原 panic/六行 HUD、UFS 30 秒/无重试、物理写入 OFF 保持。
