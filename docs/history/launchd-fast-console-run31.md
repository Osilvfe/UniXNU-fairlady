# 快日志与线程检查：Run 31

**已知实机回归：用户反馈只能看到最顶上一行闪烁，其余日志不可见。停止使用 Run 31。
全局日志包装已在 [Run 32](launchd-native-console-run32.md) 撤回，默认 release 镜像回退到 Run 29。
以下保留当轮设计及主机结果，不代表实机可用。**

## Run 30 实机反馈

用户反馈日志刷出很慢，几十秒仍未到最后。照片
`2026-10-25-16-50-52-419.jpg` 的完整顺序确认：

- `/usr/appleinternal/sbin/launchd.development` 的激活和 exec 返回 2，即文件不存在。
- 随后 `/sbin/launchd` 的 Mach-O 加载、参数复制和激活返回 0。
- 任务切换返回非空，签名处理和 PID 1 exec 返回 0。
- `load_init_program` 返回，旧 `init` 出现退出日志。
- 没有观察到 Run 30 的 EL0 返回或同步异常检查点，不能据此证明用户态已运行。

## 低开销全屏循环输出

Run 30 每新增一行就读取并搬移旧日志区。在 1216 × 2640 framebuffer 下，
每次约需读取 11.1 MiB 再写回 11.1 MiB；主机仿真验证了逻辑正确性，
但不能反映实机显存访问的代价。

Run 31 取消旧日志的显存读回和搬移，仍全屏显示且不绘制标志。
填满屏幕后回到状态区下面的第 4 行，只清空即将写入的新行。
以同样分辨率计算，正常清行约写 200 KiB，而不是读写整个日志区。
这降低了输出路径的内存访问量，但本轮没有实机计时，不承诺具体启动时间或加速倍数。

每条 XNU 阶段日志前增加持续递增的 8 位十六进制编号，例如：

```text
[XNU] [0000008a] PID1 __mac_execve ret=0x00000000
```

循环显示后，屏幕底部不一定最新，**应找最大的 `[编号]`**。
阶段编号在 init 的候选 exec 之间不重置，busy 状态下沿用原函数的抑制行为。
路径拷贝有长度上限，NULL 输入和超长日志均有回归测试。

## exec 后的线程检查

针对本次没有 EL0 检查点的现象，在原任务切换前增加只读观测：

- `switch new_task active`：新 task 的 active 状态。
- `switch current_thread active`：当前线程的 active 状态。
- `switch old_p_lflag`：旧 proc 的原始标志；本内核的 `P_LEXIT` 为 bit 3。

所有参数、返回值和原来的任务切换调用保持不变，即使观测到 inactive 也不绕过检查。
另外在 `_thread_bootstrap_return` 的原有 DTrace 调用前增加
`thread-bootstrap checkpoint`，每次 init exec 尝试最多 4 次。
此标记只证明到达线程启动路径，不证明已经执行用户态指令。
保留 Run 30 的 EL0 返回与同步异常探针及其限额。

私有状态使用先前已检查的 `__DATA` 尾部填充，范围扩为 32 字节。
编号位于 +16，线程启动计数位于 +20，init exec 只重置诊断额度，不重置编号。
补丁仍校验 section、segment、符号边界和已核对的历史分支。
代码洞剩余区域统一清零，避免从不同历史版本迁移时留下不同的尾部字节。

## 验证与产物

- 29 项钩子和实际内核机器码测试通过，包括原生 putc 清行无显存读取、循环边界、stride 填充、编号、NULL/超长输入、busy、线程检查及 ABI。
- 启动容器 9 项、ADT 3 项通过，共 41 项测试。
- 用实际内核 stage/putc/循环代码渲染 85 条阶段日志，显存读取监测为 0；预览数字只是主机测试数据，不是实机运行证据。
- 分别从 Run 29、Run 30 内核迁移到 Run 31，结果逐字节一致；重复应用补丁哈希不变。
- 注入代码为 5208 字节，未超过 5712 字节代码洞。
- 已解包最终启动容器，核对固件、BootShim、DTB、空 Android ramdisk、内嵌 FAT，并从实际 FAT 提取内核与输入逐字节比较。

继续使用已同步的上游 `16e592abee8a550dec8154ed1f38b5ebc4f16213` 打包工具，
没有重新源码编译 XNU，也不新增权限或签名绕过。

内核 SHA-256：
`e64655f8f79375b8102c75c77fe4da1911cdd557bca141263e66264b848b84ae`。

镜像为 11,509,760 字节，SHA-256：
`e5bd804f7ffadd9a866f0b6bb4bec60a19bebfd76c9cfa5efa5ee92c34d5b4d1`。

```bash
fastboot boot UniXNU-fairlady-run31-boot.img
```

`UniXNU-fairlady-release-boot.img` 同步为 Run 31 别名，Run 30 镜像保留不变。
下一张照片重点保留编号最大的日志、`switch ... active`、
`thread-bootstrap checkpoint` 和 `EL0 ...`。
Run 31 尚未实机验证。本轮没有执行手机启动或分区读写，不访问 Android `/dev/block/sda15`。
