# Run213：panic 首因捕获与提交后逐秒细分

## Run212实测

照片归档于 `out/current/run213/analysis/hardware/run212-20261109-1531.jpg`（SHA256 `0f137360c2b5e949af910f0759f23926d42a6d0eed7913e9105fd0cbe4271658`）：

```
GPUE panic
GPUR M=65fe E=65fe b=0 op=13/0 q=1/1 r=0 cm=18/18/0 kg=3
```

`65fe`是本轮新加的`catch_unwind`分支，说明**探针这次没有死**：Rust panic 被捕获并正常返回。HUD持续刷新（`copy=25/0 retire=24`、触控有上报），因此上一轮“进程消失”就是同一个 panic 在尚未被捕获时直接终止了进程。

`op=13`（BoCpuMap）与`q=1/1`（一次提交已退休）与 Run211 一致，仍然证明GPU提交成功、问题在提交之后的用户态路径。但`run.fail(0x65fe, "panic")`把 payload 和位置全部丢弃，只留下字面量`panic`，因此仍然无法定位到具体代码。

## 本轮改动

### 1. panic 首因记录（`panic-record.rs`）

新增独立模块，由`FairladyMetalRuntime.rs`以`include!`引入，并在`nmb_selftest`入口安装一次hook：

- 记录**第一个**panic的 payload 与`<文件basename>:<行号>`，之后的 panic（通常是中毒互斥锁引发的次生 panic）不再覆盖，保证看到的是根因。
- 固定160字节缓冲、只保留可打印ASCII，格式化过程不分配内存，panic hook 内不会再触发分配失败或二次 panic。
- 仍然链式调用原hook，stderr 保留完整 panic 文本与回溯，供`GPUE S:`回显路径使用。
- 同时在`checkpoint()`里把阶段号写入`LAST_STAGE`，失败信息追加`m=<最后检查点>`。

`catch_unwind`的`Err`分支现在返回`"<payload> @<file>:<line> m=<stage>"`，经原有`metal-error.txt`路径显示在`GPUE`行（截断到74列）。

### 2. 提交后逐秒细分

`finish_compute()`的循环改为：

1. 先写`0x65b0 + tick`（tick 0 立即出现，不再等满一秒）；
2. 读一次`command_buffer.status()`；
3. 写`0x65bc`；
4. 睡1秒。

`Completed`仍走`base+2`并做一次有界`wait_until_completed_for`；`Error`立即带驱动错误返回；16秒后带实际状态返回。

这样下一次的`m=`可以直接区分三种情况：

- `m=65ac`：panic 发生在`commit()`返回途中的运行时内部；
- `m=65b0..65bb`：panic 发生在`status()`读取内部；
- `m=65bc`：panic 发生在 tick 之间的运行时线程/睡眠路径。

## 本地验证

- `test-panic.py`：用宿主`rustc --test`真实执行`panic-record.rs`的两个用例——首个panic胜出且含payload、`panic-record.rs:<行>`与` m=65ac`；500字节 payload 被截断到固定缓冲且全为ASCII。同时断言生产文件确实`include!`该模块、安装hook、`Err`分支使用`panic_record::text()`，并核对重编译后的真实ARM64归档含`_nmb_selftest`，且`runtime-build.json`记录了`panic-record.rs`的哈希。
- `test-progress.py`：新增`0x65b0 + tick`前置写与`0x65bc`断言；反向补丁仍可逐字节还原原始输入。
- `test-crash.py`、`test-metal-message.py`、`test-sync.py`、`test-turnip.py`、宿主机ASan/UBSan回归、完整重链与封装/签名/指令/根盘策略审计通过；物理写入仍为OFF。

## 发布与观察

只换boot，继续原21H461根盘：

`artifacts/current/run213/UniXNU-fairlady-run213-turnip-metal-boot.img`

100,245,504字节，SHA256 `f0f82555df6d6c5f686df5344802c788d389a5034637ca78571a47c8abfa96f2`。预链接128,131,072字节，128MiB UEFI读取上限余量6,086,656字节。源码归档`out/current/run213/analysis/source-snapshot.tar.gz`。

观察点：

- `GPUE <payload> @<file>:<line> m=<stage>`：直接给出 panic 的根因文本、发生位置和最后检查点。这是本轮的主要目的。
- 若`GPUE`仍是空/只有`panic`，说明 panic 位于运行时线程而非调用线程，此时看`0x65b0..65bb`是否继续推进。
- `M=6504`：compute 验收通过，进入渲染。

完整离屏通过仍是`M650f/E0/b0/q=N/N`、N>0及实际像素检查。Run36 UEFI/shim/DTB/签名/FAT、4GiB/1GiB RAM Data/init208、触控/原panic/六行HUD、UFS30秒/无重试、物理写入OFF保持；原真实库/签名/trust/addon字节与旧发布物不改。
