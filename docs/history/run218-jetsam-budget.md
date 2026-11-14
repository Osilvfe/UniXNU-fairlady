# Run218：每进程内存上限与受控预算

## Run217结果

本轮没有照片，用户直接读出的 HUD 关键字段是：

```
GPUE X=9 R=1/7
```

含义已经完全确定：`namespace=1` 是 jetsam，`code=7` 是 `JETSAM_REASON_MEMORY_PERPROCESSLIMIT`。也就是说探针在提交之后跨越了**自己的每进程内存上限**，被内存看门狗按 SIGKILL 结束（因此 `X=9`、无 `CRASH` 记录、stderr 为空）。

这同时解释了前几轮的现象：

- Run215 的自旋版与 Run216 的阻塞版都死在 `65bc`——因为触发者是**内存**，与等待方式无关；
- Run216 的 `op=4`(`BoFree`) 与 `kg=f` 是内存压力下的提前收尾；
- Run213 的 `thread::sleep` panic 是另一条独立故障，与本轮无关。

## 本轮改动

### 1. 探针申请一个有界的内存预算

探针在 `main` 最开始调用系统接口：

```c
memorystatus_control(6 /* MEMORYSTATUS_CMD_SET_JETSAM_TASK_LIMIT */,
                     getpid(), 1536 /* MB */, NULL, 0);
```

- 只影响本探针，**不**修改系统级 jetsam 策略、不关闭内存看门狗、不影响其它进程。
- 上限取 1536 MiB：足够容纳 Metal 运行时与命令缓冲，仍远低于 4 GiB 物理内存。
- 探针的可执行文件新增 `com.apple.private.memorystatus` 授权（与既有的 no-container、IOKit user-client 授权并列），签名与 cdhash 由构建流程重新生成并校验。

### 2. 把实际占用与上限显示出来

内核在探针存活期间每次刷新采样 `get_task_phys_footprint()` 与 `task_get_phys_footprint_limit()`，记录峰值；退出行变为：

```
GPUE X=<xstat> R=<ns>/<code> FP=<峰值MB>/<上限MB> M=<阶段>
```

如果下一次仍被 `R=1/7` 结束，`FP=` 会直接给出“被杀时用了多少 / 上限是多少”，从而区分“预算没设上”和“真的吃掉了上 GB 内存”。

## 本地验证

- `test-metal-message.py`：宿主用例覆盖 footprint/limit 采样（`FP=64/1536M`）与退出行格式，仍在 80 列内。
- `test-progress.py`、`test-panic.py`、`test-crash.py`、`test-sync.py`、`test-turnip.py`、宿主机 ASan/UBSan、完整重链与封装/签名/指令/根盘策略审计通过；物理写入仍为 OFF。

## 发布与观察

只换 boot，继续原 21H461 根盘：

`artifacts/current/run218/UniXNU-fairlady-run218-turnip-metal-boot.img`

100,245,504 字节，SHA256 `0e63fcb14ada00b9daea3ec8f8dd607073a7f3dafd8c3833f0b79a16a9fa7447`。预链接 128,131,072 字节，128 MiB UEFI 读取上限余量 6,086,656 字节。源码归档 `out/current/run218/analysis/source-snapshot.tar.gz`。

观察点：

- 不再出现 `GPUE` 且 `M` 前进：内存预算生效，正在正常等待完成。
- `GPUE X=9 R=1/7 FP=<a>/<b>M`：
  - `b` 仍是旧值（例如 1024 或 3072）说明预算没设上，需要改用内核侧设置；
  - `b=1536` 且 `a` 接近 1536 说明探针确实需要更多内存，得先查是谁在吃内存，而不是继续加预算。
- 出现 `6504`：compute 验收通过，进入渲染。

完整离屏通过仍是 `M650f/E0/b0/q=N/N`、N>0 及实际像素检查。Run36 UEFI/shim/DTB/签名/FAT、4 GiB/1 GiB RAM Data/init208、触控/原 panic/六行 HUD、UFS 30 秒/无重试、物理写入 OFF 保持。
