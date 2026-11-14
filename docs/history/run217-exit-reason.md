# Run217：读取内核记录的退出原因

## Run216实测

照片归档于 `out/current/run217/analysis/hardware/run216-20261109-1657.jpg`（SHA256 `ebc21ba1c82595f4fc2e0311bc60df680ab692c5783649c7ca245c2712be7a69`）：

```
GPUE X=9 M=65bc stderr empty
GPUR M=65bc E=0 b=0 op=4/0 q=1/1 r=0 cm=18/18/0 kg=f
```

两个关键变化：

1. 这一版的等待已经是 `Condvar::wait_timeout` 阻塞，**没有自旋**，却仍在 `65bc` 被同样的方式结束（`X=9`，即 `W_EXITCODE(0, SIGKILL)`）。因此单纯把 Run215 的死因归给“CPU 自旋触发 CPULIMIT”并不充分——需要看到内核真正记录的退出原因。
2. 内核侧尾部状态变了：`op=4`（`NativeAdrenoMethodBoFree`）而此前是 13（`BoCpuMap`），`kg=f` 而非 3。说明这一轮崩溃前运行时已经在释放 BO / 收尾，与之前的路径不同。

## 本轮改动

`GpuProbeLaunch.c` 现在除了持有 proc 引用读 `p_xstat`，还读取该进程的**退出原因对象**：

```c
os_reason_t reason = process->p_exit_reason;
probeExitNamespace = reason ? reason->osr_namespace : 0;
probeExitCode      = reason ? reason->osr_code : 0;
```

并在 `GPUE` 行显示为 `X=<xstat> R=<namespace>/<code>`。常用取值：

| namespace | 含义 | code 示例 |
| --- | --- | --- |
| 1 | jetsam | 2 高水位、7 单进程内存上限、100 CPU 上限 |
| 23 | guard | 1 vnode、3 mach port、5 JIT |
| 30 | port space | — |

这样一次就能区分“内存击杀 / CPU 上限 / 端口空间 / guard 违约 / JIT 违约”，而不是继续猜测。

## 本地验证

- `test-metal-message.py`：宿主用例题覆盖了原因对象为空（`R=0/0`）与非空（jetsam CPU 上限 `R=1/64`）两条路径，并验证 `GPUE X=900 R=1/64 M=... stderr empty` 与 `GPUE X=900 R=1/64 S:...` 两种显示仍在 80 列内。
- `test-progress.py`、`test-panic.py`、`test-crash.py`、`test-sync.py`、`test-turnip.py`、宿主机 ASan/UBSan、完整重链与封装/签名/指令/根盘策略审计通过；物理写入仍为 OFF。

## 发布与观察

只换 boot，继续原 21H461 根盘：

`artifacts/current/run217/UniXNU-fairlady-run217-turnip-metal-boot.img`

100,245,504 字节，SHA256 `ae2b11db9a5aa90e5f2e152415168d74aa123f6c85dc631fd80deb47ad8f5807`。预链接 128,131,072 字节，128 MiB UEFI 读取上限余量 6,086,656 字节。源码归档 `out/current/run217/analysis/source-snapshot.tar.gz`。

观察点：

- `GPUE X=9 R=1/64 ...`：jetsam CPU 上限（code 100 = 0x64）。
- `GPUE X=9 R=1/7 ...`：单进程内存上限；`R=1/2` 是高水位。
- `GPUE X=9 R=30/...`：端口空间耗尽。
- `GPUE X=9 R=23/5 ...`：JIT guard 违约（运行时的 wasm JIT 需要相应授权）。
- 若 `R=0/0`：内核没有记录原因对象，说明走的是非异常路径，需要换用其它证据。

完整离屏通过仍是 `M650f/E0/b0/q=N/N`、N>0 及实际像素检查。Run36 UEFI/shim/DTB/签名/FAT、4 GiB/1 GiB RAM Data/init208、触控/原 panic/六行 HUD、UFS 30 秒/无重试、物理写入 OFF 保持。
