# 返回用户态之前的状态诊断：Run 33

## Run 32 证据边界

Run 32 照片确认原生日志可见，SystemOS 缓存检查与 `/sbin/launchd` exec 返回 0，
随后出现线程启动和两条 EL0 返回前 PC 检查点。没有可见的 EL0 同步异常或 SVC。
屏幕使用原生循环覆盖，底部不是时间上的最后一条；照片中的 PC 模糊，不记录猜测地址。

原检查点位于 `0xfffffff0073ff8ac`，打印后才调用 `_recount_enter_user`。
因此不能凭它断定记账调用返回、`eret` 执行或用户态运行成功。

另已核对 `_early_boot_progress_vectors_done` 的实际机器码：它在
`0xfffffff0079b30c0` 通过 **x9** 写入 VBAR_EL1，随后执行 ISB。
写入的是正式 `_ExceptionVectorsBase`，未滑动地址为 `0xfffffff0073fe000`。
只扫描 `msr VBAR_EL1, x0` 会漏掉该写入，不能据此认定仍在使用早期异常向量。
静态代码也不能代替下面的运行时 VBAR 读数。

## 本轮探针

保持 Run 32 原生全高度显示、无标志、无全屏搬移、无全局日志钩子。
挂载参数、缓存检查、环境注入和既有绕过均不变，没有新增检查绕过。

### 记账调用两侧

仍在 `0xfffffff0073ff8ac` 包装原来的 `_recount_enter_user`：

- `EL0 recount begin PC=...`：调用之前的保存 PC。
- `EL0 recount done`：原调用确实返回之后才打印。

恢复原始 x0–x7 参数再调用原函数，保存其实际 x0 返回值，日志后原样返回。
两侧共用原来的 4 次预算，超限后仍正常调用原函数。

### 最终寄存器恢复之前

将 `0xfffffff0073ff8f4` 原本跳到 `0xfffffff0073ff900` 的 B 指令改为诊断跳板。
此位置已越过记账调用、可选的 `_arm_debug_set` 和 TPIDR_EL0 设置，
尚未切换到保存状态栈、恢复 SIMD/GPR、写入 ELR/SPSR 或执行 `eret`。

每组输出：

- `EL0 restore PC`：保存状态 `+0x108`。
- `EL0 restore CPSR`：保存状态 `+0x110`，按 32 位读取。
- `EL0 restore SP`：保存状态 `+0x100`。
- `EL0 restore VBAR`：实际 VBAR_EL1。
- `EL0 restore CPACR`：实际 CPACR_EL1，辅助判断后续 SIMD 恢复权限。

跳板保存 x0–x18、FP/LR 和 NZCV，其他通用寄存器按被调用函数约定保持。
输出后恢复全部通用寄存器及 NZCV，用无链接 B 跳回原始 `0xfffffff0073ff900`。
该分支无未解析重定位，也不借用寄存器存放返回地址。
探针只读取保存状态，不修改用户 PC、SP 或 CPSR；独立限量 4 组。

### 返回检查点之后的内核同步异常

沿用 `_sleh_synchronous` 内的既有探针。当已至少经过一次记账前检查点时，
额外限量记录 4 组非 EL0 的 64 位保存状态：
`EL1 sync ESR`、`EL1 sync PC`、`EL1 sync FAR`。
它仍调用原 `_current_thread`，不吞异常，不改变异常处理返回值。
预算是启动诊断区的全局预算，不据此保证该异常一定属于 PID 1。

私有诊断区仍为 `0xfffffff007bb9000` 的已验证 `__DATA` 虚拟尾部空隙。
在原 32 字节范围内使用 `+24` 记录恢复前探针次数、`+28` 记录内核异常次数，
每次 init exec 前清零，不与 EL0 异常及 SVC 预算混用；显示函数不访问该区。

## 如何判读

- 只有 `recount begin`，没有对应 `done`：最后可见位置尚在记账调用前或调用内。
- 有 `recount done`，没有 `restore`：继续核查记账后至该恢复入口之间的代码。
- 有完整 `restore`：核对 CPSR 返回模式、SP、VBAR 和 CPACR；这仍不是用户态执行证明。
- 有 `EL1 sync`：按实际 ESR/PC/FAR 查内核异常，不把它误当成用户态异常。
- 有 `EL0 sync` 或 SVC：才有对应用户态异常入口的运行证据。

输出仍可能循环到屏幕顶部，请拍全屏而不是只拍底部。

## 主机验证

- 34 项实际 ARM64 注入代码与原生显示代码测试通过。
- 测试覆盖记账前后调用顺序、参数和真实返回值保持，以及最终跳板的所有通用寄存器、
  NZCV、SP 和保存状态不变；验证跳回地址、限量及未启用路径。
- 注入对象无重定位，5424 字节，小于 5712 字节代码洞。
- 两个原生控制台函数完整机器码哈希仍与 Run 32 相同。
- 从 Run 29 与 Run 32 打补丁的内核逐字节一致，重复打补丁哈希不变。
- 9 项启动容器与 3 项 ADT 测试通过，共 46 项主机测试。
- 最终 Android Boot v4、gzip、固件、DTB、空 Android ramdisk、内嵌 FAT 验证通过；
  从实际 boot 镜像中的 FAT 提取内核，与测试输入逐字节一致。

继续使用已同步的上游 `16e592abee8a550dec8154ed1f38b5ebc4f16213` 工具，
本轮没有源码重编译 XNU。主机测试不代表实机启动成功。

## 后续实机反馈

2026-10-25 17:47 的清晰照片确认两组相同的返回前状态：

- PC：`0x0000000100e681b0`；CPSR：`0`；SP：`0x000000016f04bd98`。
- VBAR_EL1：`0xfffffff0073fe000`；CPACR_EL1：`0x300000`。
- 两组均出现 `EL0 recount done`，排除了对应记账调用未返回的解释。

其后可见四组相同的内核同步异常：ESR `0x9600000f`、
PC `0xfffffff0074074cc`、FAR `0x0000000100edf000`。
实际指令是 `__bcopyin` 的 `ldp x3, x4, [x0], #0x10`，而非附近的写指令。
这不是 EL0 异常记录；可恢复的 copyio 缺页也会进入该处理路径，不能仅据此称为 panic。
进一步分析和诊断见 [Run 34](launchd-copyin-fault-run34.md)。

## 产物与测试

`UniXNU-fairlady-run33-boot.img`：11,509,760 字节。

启动镜像 SHA-256：
`9d3cce4ef99ba591bb42dc27d10854b682fa9419f549335c01010f3479ca5e85`。

内核 SHA-256：
`983b25887b86e4ca9e152c9fb9e39b18d39b495e6a12fc1efabe31984d74e51a`。

显式临时启动 Run 33：

```bash
fastboot boot UniXNU-fairlady-run33-boot.img
```

需恢复本次已确认可见的日志基线时，使用保留的 Run 32：

```bash
fastboot boot UniXNU-fairlady-run32-boot.img
```

默认 `UniXNU-fairlady-release-boot.img` 仍为 Run 29，不自动推广实验版本。
本轮仅主机修改、打包和验证，未执行手机启动或分区读写，未访问 Android `/dev/block/sda15`。
