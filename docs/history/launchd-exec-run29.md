# launchd 路径探针修复：Run 29

## Run 28 panic 的原因

照片 `2026-10-25-13-33-47-463.jpg` 显示缓存验证和环境注入完成后，
在出现 `PID1 exec` 前进入内核异常：

```text
ESR_EL1 0x0000000096000047
ELR_EL1 0xfffffff0079fa488
```

实际预链接内核中，该地址是 `_copyinstr + 0x18`：

```text
0xfffffff0079fa488: str xzr, [x3]
```

`ESR_EL1` 对应当前异常级别的数据访问异常，写访问，三级地址转换失败。
Run 28 新增的路径诊断将 `copyinstr()` 的第四个参数 `lencopied` 传为 0，
而当前内核实现无条件执行 `*lencopied = 0`，不能传空指针。
因此这次 panic 来自新增探针，不是已证明的 launchd 或 dyld 故障。

此前测试用桩错误地允许空的第四参数，未模拟真实函数的首次写入，
所以 Run 28 的主机测试没有发现该问题。

## 修复

路径诊断栈帧由 160 扩为 176 字节，仍保持 16 字节对齐：

- 输出路径缓冲区位于 `sp + 10`，容量 128 字节。
- 独立的 8 字节长度输出位于 `sp + 144`，传给 `copyinstr()`。
- 保存的 `x29/x30` 移至 `sp + 160`，退出时相应恢复。

长度输出不与路径缓冲区或保存寄存器重叠。
相对 Run 28，内核仅修改这六条栈帧/参数指令和 Run 29 版本标记，
共 10 字节发生变化。挂载、缓存探测、环境注入、exec 阶段探针和所有返回值保持不变。
不新增权限、签名或错误返回值绕过。

## 验证

现在直接执行当前预链接内核的 `_copyinstr` 机器码，
只将其底层 `_copy_validate` 和 `__bcopyinstr` 替换为检查参数的仿真桩。

- 空长度指针回归测试在 `0xfffffff0079fa488` 复现照片对应的异常位置。
- 修复后的完整挂载/exec 钩子经真实 `_copyinstr` 路径运行，检查非空、对齐、可写且无重叠的长度输出。
- 覆盖长度上限路径、超长路径的 `ENAMETOOLONG`、验证失败的 `EFAULT`，确保继续调用 exec 并原样保留其结果。
- 原有参数、栈、寄存器、完整返回码、分支落点和挂载回归测试继续通过，共 18 项。
- 启动容器 9 项、ADT 3 项测试通过，合计 30 项。
- 重复补丁应用的内核哈希不变。
- 已从最终 boot 镜像解压核对 BootShim、固件、DTB 和内嵌 FAT，并提取内核与输入逐字节比较。

尚未在手机上验证 Run 29。缓存文件可见不代表用户态已运行，
仍需读取 `PID1 exec`、`exec-stage` 和 `ret=0x...` 后再判断下一步。

## 产物与启动

本轮仍基于已同步的上游 `16e592abee8a550dec8154ed1f38b5ebc4f16213`
和原有预链接内核，没有重新编译 XNU。打包命令与 Run 28 相同，输出改为
`../UniXNU-fairlady-run29-boot.img`。

设备仓库内验证命令：

```bash
python3 scripts/patch-fairlady-kernel.py
python3 scripts/test-fairlady-mount-hook.py -v
```

内核 SHA-256：
`5f5f1ef70a4e85eaa7608e32c8a6061e69ecfb864a40d56fa2c74f46134e18df`。

启动镜像为 11,509,760 字节，SHA-256：
`08a51a7e305b652fde202869debe0e17f573541565fbb26d4ba2fd684f6b56e3`。

在 UEFI 工作目录临时启动：

```bash
fastboot boot UniXNU-fairlady-run29-boot.img
```

`UniXNU-fairlady-release-boot.img` 同步为 Run 29 别名。
Run 27 启动镜像不变，是已验证挂载可用的回退基线；Run 28 仅保留用于复现。
Run 28 内核和汇编对象保存在 `out/fairlady/kernel/kernel.prelinked.run28.macho`
及 `out/fairlady/kernel/mount-hook-run28.o`。
本轮只在主机上修改和打包文件，没有执行手机启动或分区读写，
不访问 Android `/dev/block/sda15`。

## 实机后续

照片 `2026-10-25-13-40-11-712.jpg` 已显示 `switch_task` 返回非空、
`signature` 返回 0、`PID1 __mac_execve` 返回 0，以及 `load_init_program returned`。
原控制台在第 22 行后回到第 4 行覆盖，照片物理位置不是时间顺序，
不能将底部旧的 `switch_task begin` 解读为新的阻塞。
全屏顺序滚动及下一步 EL0 检查点见 [Run 30](launchd-el0-run30.md)。
