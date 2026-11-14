# 全屏日志与 EL0 检查点：Run 30

## Run 29 观测与日志顺序

照片 `2026-10-25-13-40-11-712.jpg` 已显示：

```text
exec-stage switch_task returned non-NULL
exec-stage signature ret=0x00000000
PID1 __mac_execve ret=0x00000000
load_init_program returned; console monitor active
```

照片底部还有较早的 `switch_task begin`。核对 `_putc_raw` 机器码后确认，
此前控制台是在第 22 行之后回到第 4 行覆盖，不是真正的日志滚动。
因此顶部和底部文字不能直接按屏幕位置排序，也不能据此断言有第二次 exec 阻塞。
当前证据确认内核 exec 路径返回 0，尚不能单独证明用户态正常运行。

## 全屏日志

按用户要求关闭苹果标志绘制，不再清空下半屏保留装饰区域。
控制台恢复使用实际 framebuffer 高度计算边界，保留顶部 4 行状态区，
其余空间全部显示日志。以 2640 像素高度、42 像素行距计算，可显示 58 行日志。

到达底部后将日志区向上移动一行，清空新末行，再继续输出；
不再回到顶部覆盖旧行。保存原有寄存器、顶端状态区、stride 填充和末尾不足一行的区域。
滚动探针使用不带链接的分支，保持叶函数 `_putc_raw` 的原始 LR。

## EL0 检查点

保留 Run 29 的挂载、缓存验证、环境注入及 exec 探针，不新增检查绕过。

- 在返回用户态路径的 `_recount_enter_user()` 调用前，输出
  `EL0-return checkpoint PC=0x...`，最多 4 次。这表示到达返回检查点，**不等于已执行用户指令**。
- 在 `_sleh_synchronous()` 的原有 `current_thread()` 调用点，
  仅对 64 位 EL0 保存状态输出 ESR、PC，以及 SVC 的 x16 或其他异常的 FAR。
- SVC 最多记录 12 次，其他同步异常最多 4 次，计数独立，避免启动缺页耗尽系统调用诊断额度。
- `EL0 sync ...` 说明观察到来自 EL0 的同步异常；SVC 可作为用户态确实执行了指令的证据。
  正常缺页也会产生同步异常，不能看到该行就判定用户态崩溃。

计数位于 `__DATA` 虚拟尾部的 16 字节未占用对齐填充
`0xfffffff007bb9000`。补丁时检查该区域在 segment 范围内、所有 section 之后，
且无已有符号占用。每次 init exec 前初始化，并使用独占读写更新计数。
同步异常探针不修改保存的用户状态，最后调用原有 `current_thread()`；
返回检查点探针恢复参数后调用原有 `recount_enter_user()`。

## 主机验证

- 24 项钩子、真实 copyinstr、分支落点和 ABI 测试通过。
- 新增全屏像素滚动测试，覆盖不同高度、奇偶 stride、顶端和末尾保留区域、全部相关寄存器和 LR。
- 新增 EL0 过滤、64 位地址、负 Mach trap 号、独立计数上限、参数及用户保存状态不变测试。
- 启动容器 9 项、ADT 3 项测试通过，合计 36 项。
- 直接执行实际内核的 `boot_progress_stage`、`putc_raw` 和滚动机器码渲染 85 行，
  检查预览确认顺序滚动、全屏利用和无标志显示。预览中的 EL0 数值是主机测试数据，不是实机结果。
- 重复补丁应用的内核 SHA-256 不变，注入大小为 5304 字节，小于 5712 字节洞容量。
- 已解包最终启动镜像核对 BootShim、固件、DTB、空 Android ramdisk、内嵌 FAT，
  并从实际内嵌 FAT 提取内核与输入逐字节比较。

## 产物与启动

上游仍使用已同步的 `16e592abee8a550dec8154ed1f38b5ebc4f16213`；
本轮是对既有预链接内核的增量修改，没有重新源码编译 XNU。
构建命令沿用 Run 28，输出改为 `../UniXNU-fairlady-run30-boot.img`。

内核 SHA-256：
`2d64af139945fd18349053ea4fe23edd391e343b6d0102a4c9eb05461b2f256b`。

启动镜像为 11,509,760 字节，SHA-256：
`9ba556aee83b842c18df2af8a7a17faa93ea0b3ee6063a0de7b2b9d5208e337b`。

```bash
fastboot boot UniXNU-fairlady-run30-boot.img
```

`UniXNU-fairlady-release-boot.img` 同步为 Run 30 别名。
Run 29 镜像保留不变，可用同样方式临时启动回退。
Run 30 尚未实机验证；下一张照片应包含全屏末尾的 `EL0-return` / `EL0 sync` / `EL0 SVC` 行。
本轮没有执行手机启动或分区读写，不访问 Android `/dev/block/sda15`。

## 实机后续

用户反馈日志输出很慢。照片 `2026-10-25-16-50-52-419.jpg` 完整显示：
development 候选返回 `ENOENT (2)`，随后 release 路径的加载、参数复制、
任务切换和签名处理返回成功；没有出现新增的 EL0 检查点。
Run 30 逐行搬移全屏显存的实现开销过高，已由
[Run 31](launchd-fast-console-run31.md) 的带编号循环日志替代。
