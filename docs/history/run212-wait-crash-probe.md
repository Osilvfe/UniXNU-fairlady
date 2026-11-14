# Run212：完成等待的分段观测与探针崩溃自证

## Run211实测

照片归档于 `out/current/run212/analysis/hardware/run211-20261109-1508.jpg`（SHA256 `15c8cd17c51aba7c0562100caa4b5908a783c9b7bbb2757b0e614b454dc7d778`）：

```
GPUE PROBE exited M=65ac; fgpu-stderr.log
GPUR M=65ac E=0 b=0 op=13/0 q=1/1 r=0 cm=19/19/0 kg=3
```

这次不再是含糊的`6503`：

- `65ac`是`finish()`在`commit()`成功返回后写下的检查点，因此失败点在**等待完成**这一段，而不是提交之前的预检、封套或着色器编译。
- `op=13`是最后一次内核方法号，13对应`BoCpuMap`。若Turnip已发出fence等待，这里会是6（`WaitFence`）。因此提交之后用户态**根本没有再向内核询问过fence**。
- `q=1/1`表示一次Turnip提交已在内核侧退休。`E=0`、`b=0`说明内核没有记录错误。
- 探针进程消失，但没有留下`metal-error.txt`。`run.fail()`路径会写该文件，超时会返回`no completion in 10 s`，两者都没有发生，说明进程是在等待中被**直接终止**（信号或线程被拆掉），而不是正常返回错误。

结论：GPU提交本身已通过，问题收窄到“提交之后、fence询问之前”的用户态完成跟踪。

## 本轮修复与观测手段

### 1. 探针崩溃自证

新增`gpu-crash.c`，在探针`main`最开始安装`SIGSEGV/SIGBUS/SIGILL/SIGFPE/SIGABRT/SIGTRAP`处理：

- 使用独立的64KiB备用栈（`sigaltstack` + `SA_ONSTACK`），使栈溢出也能进入处理程序。
- 处理程序把`CRASH s=<信号>/<code> m=<最后阶段> pc=<pc> lr=<lr> sp=<sp> fp=<fp>`写入`/private/var/ngpu/metal-error.txt`（固定96字节、0600、`O_NOFOLLOW`），随后`_exit(128+signal)`。
- `report()`在每次写HUD阶段前把阶段号发布到`fgpuStage`，因此即使崩溃发生在Turnip/Metal内部，也能知道是哪个检查点。

寄存器值可直接与本轮固定探针二进制对照（`llvm-objdump --macho --disassemble`）定位到具体函数，无需再猜。

### 2. compute完成等待改为分段轮询

`finish_compute()`不再只做一次阻塞`wait_until_completed_for`，而是每秒读一次`command_buffer.status()`：

- `0x65ab`提交前、`0x65ac`提交后保持不变。
- 之后每秒写一个`0x65b0..0x65bb`的tick标记，最多16秒。
- 状态变为`Completed`才继续`0x65ad`并调用一次有界`wait_until_completed_for`（此时应立即返回）。
- 状态为`Error`立即返回错误文本；16秒仍未完成则带着实际状态返回`metal-error.txt`。

这样下一次可分四种结果：tick持续前进→完成通知链路不走；停在某个tick→该秒内进程死亡；出现`Error`→得到驱动错误文本；`6504`→compute已验收通过。

### 3. 内核回显stderr尾部

若探针在写`metal-error.txt`之前就消失，`GpuProbeLaunch.c`改为读取launchd的`/private/var/ngpu/fgpu-stderr.log`尾部最后一行（同一挂载点、`VREG`、root所有、0600/0644、≤1MiB、最多读2KiB），去掉控制字节后以`GPUE S:...`显示。Rust工作线程的panic文本会先写到该文件，因此这条路径能拿到`thread '...' panicked at ...`这类信息。首轮读取结果被缓存，不再每帧读盘。

## 本地验证

- `test-crash.py`：核对六个致命信号、备用栈、固定96字节单次写、`fgpuStage`发布，并在**实际签名探针**的反汇编中确认至少六次`sigaction`调用、`sigaltstack`、`write`，以及`CRASH s=`与错误文件路径常量。
- `test-progress.py`：新增`finish_compute`与tick标记的源码断言；探针反汇编仍须包含`0x65a0..0x65aa`、`0x65ae/0x65af`、`0x65c0`、`0x65d0`、`0x65e0/0x65e2`与`0x65b0`。
- `test-metal-message.py`：新增`tailLine()`用例（多行取末行、空行回退、控制字节截断、容量边界），并验证`GPUE S:`与`stderr empty`两条分支。
- `test-sync.py`、`test-turnip.py`、宿主机ASan/UBSan回归、完整重链与封装/签名/指令/根盘策略审计全部通过；物理写入仍为OFF。

受限主机不执行shader或GMU固件，以上不等于手机渲染通过。

## 发布与观察

只换boot，继续原21H461根盘：

`artifacts/current/run212/UniXNU-fairlady-run212-turnip-metal-boot.img`

100,241,408字节，SHA256 `964dc48a17dc8a47ecda4fdfa243283106e913ae355719990f9c344606a38f2e`。预链接128,114,688字节，128MiB UEFI读取上限余量6,103,040字节。源码归档`out/current/run212/analysis/source-snapshot.tar.gz`。

观察点：

- `GPUE CRASH s=... m=... pc=... lr=...`：探针被信号终止，`m`是死亡阶段，`pc/lr`用于对照探针二进制定位函数。
- `GPUE S:<文本>`：没有错误文件时的stderr末行，通常包含Rust panic位置。
- `GPUE PROBE exited M=...; stderr empty`：进程消失且没有任何文本，说明是内核级终止或硬故障。
- `GPUR M`在`65b0..65bb`之间推进：提交已发出但完成通知不前进。
- `M=6504`：compute验收通过，进入渲染。

完整离屏通过仍是`M650f/E0/b0/q=N/N`、N>0及实际像素检查。Run36 UEFI/shim/DTB/签名/FAT、4GiB/1GiB RAM Data/init208、触控/原panic/六行HUD、UFS30秒/无重试、物理写入OFF保持；原真实库/签名/trust/addon字节与旧发布物不改。
