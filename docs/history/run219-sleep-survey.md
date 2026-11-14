# Run219：完成跟踪停滞与阻塞原语自检

## Run218实测

照片归档于 `out/current/run219/analysis/hardware/run218-20261109-1733.jpg`（SHA256 `927e5a4b7053215a4239743fd46d08aaa3c3c001082829d4e23ee3890571c0dc`）：

```
GPUE Committed after 16 s None
GPUR M=14 E=e00002d5 b=0 op=13/0 q=1/1 r=0 cm=19/19/0 kg=3
```

这一轮有两个确定的好消息和一个明确的新问题：

- **内存预算生效**：`R=1/7` 的 jetsam 击杀不再出现，探针完整跑完了 16 秒等待窗口（`Committed after 16 s` 是超时错误文本，不是崩溃）。
- **GPU 侧提交仍然成功**：`q=1/1`（一次提交已退休）、`E=0`、`cm=19/19/0`。
- **新问题**：命令缓冲的状态在 16 秒内一直是 `Committed`，从未进入 `Scheduled`/`Completed`；而 `op=13`（BoCpuMap）说明驱动侧此后没有再收到任何 fence 等待调用。也就是说，**运行时自己的完成跟踪线程没有向前推进**，而不是 GPU 没有完成任务。

运行时在提交后依靠每队列一个等待线程推进状态；这些线程和多处上下文代码使用 `std::thread::sleep`，而本用户态的 `nanosleep` 会因 Mach 信号量等待失败返回 EINVAL（Run213 已确认）。因此下一步必须先确定这条阻塞链路到底哪一步不可用。

## 本轮改动

### 1. HUD 跟随错误文件

`metalErrorPoll()` 不再“读到一次就永久锁定”。现在每次刷新都重新读取 `/private/var/ngpu/metal-error.txt`（仍是固定 96 字节、0600、`O_NOFOLLOW`、同挂载点校验），因此探针可以先用它输出启动自检，随后再用真正的失败原因覆盖，HUD 会跟着更新。

### 2. 阻塞原语自检

探针在进入 Metal 之前写入一行：

```
SLP n=<nanosleep errno> u=<usleep errno> c=<semaphore_create kr> t=<semaphore_timedwait kr>
```

四项分别覆盖：标准库 `thread::sleep` 使用的 `nanosleep`、C 探针使用的 `usleep`、Mach 信号量创建与定时等待。数值全部按十六进制输出，0 表示成功；`semaphore_timedwait` 正常应返回 `KERN_OPERATION_TIMED_OUT`（0x10000002）。

这一行会被后续真正的错误信息覆盖，因此不会长期占据 HUD；但等待窗口内足以读出。

## 本地验证

- `test-metal-message.py`：宿主用例改为验证“重复读取会更新内容”（`opens` 递增、`metalErrorMessage` 跟随文件），并保留长度/权限/可打印字符门控。
- `test-progress.py`、`test-panic.py`、`test-crash.py`、`test-sync.py`、`test-turnip.py`、宿主机 ASan/UBSan、完整重链与封装/签名/指令/根盘策略审计通过；物理写入仍为 OFF。

## 发布与观察

只换 boot，继续原 21H461 根盘：

`artifacts/current/run219/UniXNU-fairlady-run219-turnip-metal-boot.img`

100,245,504 字节，SHA256 `928fb8670ecd1e7f4321225e254120e8fde8c816cdd32a789b37cff40fcc9e1c`。预链接 128,131,072 字节，128 MiB UEFI 读取上限余量 6,086,656 字节。源码归档 `out/current/run219/analysis/source-snapshot.tar.gz`。

观察点：

- `GPUE SLP n=.. u=.. c=.. t=..`：启动阶段可直接看到四项返回码。
  - `n=16`（EBUSY/EINVAL 等）说明 `nanosleep` 仍不可用；
  - `c` 非 0 说明 Mach 信号量创建失败（这就是 `__semwait_signal` 返回 EINVAL 的根因）；
  - `t=10000002` 表示定时等待本身正常。
- 随后该行会被真正的失败信息（如 `Committed after 16 s None`）覆盖，这是预期行为。
- `M` 前进到 `6504` 仍是 compute 验收通过的标志。

完整离屏通过仍是 `M650f/E0/b0/q=N/N`、N>0 及实际像素检查。Run36 UEFI/shim/DTB/签名/FAT、4 GiB/1 GiB RAM Data/init208、触控/原 panic/六行 HUD、UFS 30 秒/无重试、物理写入 OFF 保持。
