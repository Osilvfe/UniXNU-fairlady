# Run211：运行期同步语义与全阶段进度

## Run210实测与歧义

Run210照片 `out/current/run210/analysis/hardware/run210-20261109-130936.jpg`（SHA256 `d6f1c212e5bdf70a4f0c4574c4635a948244cfffce3166058d5bce2e73e30919`）：

```
GPU A840 gpu-user-ready fw=4/4
GMUM E=3 n=19 pg=4263 cb=20 hw=4263/4263 sid=5 on=1
GPUR M=6503 E=0 b=0 op=3/0 q=1/1 r=0 cm=18/18/0 kg=3
```

`q=1/1` 证明一份提交已完整经设备完成与后置检查退休，越过Run209的idle失败。但`6503`在同一处既是`run.step(0x6503)`（进入compute之前），也是`run.fail(0x6503, ...)`（compute返回错误时保留的标记并写`metal-error.txt`）。原内核轮询只在报告status非零时读错误文件，因此一次失败的compute可能长期显示为“仍在6503运行”。仅凭M不前进无法区分挂起、未报告失败和探针退出；计算/渲染/导入内部也完全没有中间进度。

## Turnip同步语义修复

`tu_knl_darwin.cc`此前有三处会把错误伪装成成功或超时：

1. `VK_SYNC_WAIT_PENDING`被无条件当作成功，未决sync也立即返回。
2. `WAIT_ANY`轮询吞掉device-lost等真实结果，只保留超时。
3. 零数量`wait_many`被当成等待并最终超时。

本轮改为：pending只把已signaled或已进入fence的sync视为满足，unsignaled仍按原语义等待/超时；`WAIT_ANY`传播非超时结果；零数量立即成功；有限超时按单调时钟差值换算到realtime condvar期限；设备fence等待移出`submit_mutex`，等待GPU期间不持锁；非法sync状态报告device lost，不再返回`VK_TIMEOUT`。未增加等待预算、重试或放宽任何fence。

## 全阶段检查点

Metal runtime与bridge在一个统一的`Mark`上记录有序检查点，经原有HUD的M字段输出：

- compute：`0x65a0..0x65aa`为各步，`0x65ab`为finish/等待，`0x65ae/0x65af`为回读与结论。
- render draw：`0x65c0..0x65cc`，含pipeline、buffer、encoder、draw、end与finish。
- host import draw：`0x65d0..0x65de`。
- 实际IOSurface路径：`0x65e0..0x65ed`，另以`base+1/base+2`标记完成状态与等待。
- 原外层阶段`6501..6506`、`6511/6513/651f`与最终`650f`保留。

检查点只写标记，不改变像素校验、完成状态判断、命令内容或失败路径。`0x6503`仍表示compute入口；失败时仍保留原失败原因。

## 探针退出与错误可见性

`GpuProbeLaunch.c`现在：

- 只要M已进入`>=0x6500`，即使报告status为0也读取`/private/var/ngpu/metal-error.txt`，把规范化后的Metal错误显示为`GPUE ...`。
- 跟踪launch PID/uniqueid；若探针进程已退出且没有错误文件、M不是`650f`，显示`GPUE PROBE exited M=<stage>; fgpu-stderr.log`。
- 仍在原80列、六行HUD与现有文件权限/无符号链接门控内，不新增任意路径读取。

因此下一次运行可明确区分：M连续前进、M停在某个具体检查点、探针已退出，以及compute返回的真实错误文本。

## 本地验证

- 同步回归先复现原`WAIT_PENDING`假成功、`WAIT_ANY`吞错误与零数量超时，再验证修复版pending/complete/ANY/ALL、零数量、64个迟到生产者、有限/无限等待、超时与错误传播、GPU等待不持锁。
- 运行时源码反向补丁可逐字节还原原始输入；真实ARM64归档重编译并核对导出；对实际签名探针`__TEXT,__text`做`llvm-objdump`反汇编，确认包含`0x65a0..0x65aa`、`0x65ae/0x65af`、`0x65c0`、`0x65d0`、`0x65e0/0x65e2`等检查点立即数，而非仅匹配源码字符串。
- 原像素判定与command buffer完成条件保持不变；`test-turnip.py`、`test-metal-message.py`、`build.py --compile-only`、完整重链与Run36封装/签名/指令/根盘策略审计通过。物理写入仍为OFF。

受限主机模型不执行shader或GMU固件，以上通过不等于手机Metal/IOSurface渲染已可用。

## 发布与观察

只换boot，继续原21H461根盘：

`artifacts/current/run211/UniXNU-fairlady-run211-turnip-metal-boot.img`

100,241,408字节，SHA256 `e91512b1e7c6f6eb6edceee471e854f16e877162104bbd05b5dc96e6700fa6d0`。预链接128,110,592字节，128MiB UEFI读取上限余量6,107,136字节。源码归档`out/current/run211/analysis/source-snapshot.tar.gz`。

观察要点：

- 正常推进：M依次出现`65a0..65af`，随后`65c0`、`65d0`、`65e0`，最终`650f`。
- 停在某检查点：该值指出用户态具体操作，不再与`6503`失败混淆。
- `GPUE PROBE exited M=...`：探针在该检查点退出。
- `GPUE ...`正文：compute返回的规范化Metal错误。

完整离屏通过仍是`M650f/E0/b0/q=N/N`、N>0及实际像素检查，不是系统Metal合成或60fps验收。Run36 UEFI/shim/DTB/签名/FAT、4GiB/1GiB RAM Data/init208、触控/原panic/六行HUD、UFS30秒/无重试、物理写入OFF保持；原真实库/探针/签名/addon字节与旧发布物不改。
