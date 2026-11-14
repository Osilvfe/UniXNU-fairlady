# copyin 读权限异常：Run 34

## 已确认的实机证据

用户 2026-10-25 17:47 的 Run 33 照片可清楚读取：

| 项目 | 值 |
| --- | --- |
| exec / signature 返回值 | 0 |
| 返回前 PC | `0x0000000100e681b0` |
| 返回前 CPSR | `0` |
| 返回前 SP | `0x000000016f04bd98` |
| VBAR_EL1 | `0xfffffff0073fe000` |
| CPACR_EL1 | `0x300000` |
| EL1 同步异常 ESR | `0x9600000f` |
| EL1 同步异常 PC | `0xfffffff0074074cc` |
| EL1 同步异常 FAR | `0x0000000100edf000` |

可见两次记账调用确实返回，且均到达寄存器恢复前检查点。
随后可见四组相同的 EL1 异常，仍无可见 EL0 同步异常或 SVC 记录。
这是预算限制内可见的四组，不能据此断言异常恰好只发生四次。

## 指令与 ESR 核对

对应实际内核指令为：

```text
__bcopyin:
0xfffffff0074074c8: sub x2, x2, #0x10
0xfffffff0074074cc: ldp x3, x4, [x0], #0x10
0xfffffff0074074d0: stp x3, x4, [x1], #0x10
```

ESR 的 EC 为 `0x25`，表示当前 EL 的数据访问异常；WnR 为 0，表示读；
DFSC 为 `0xf`，表示第 3 级权限异常，不是地址翻译缺页。
它与 `ldp` 读取用户源地址一致，不是旁边的 `strb` 写指令，也不是用户态执行位置。

按本地 `/tmp/dyld` 的 LC_UNIXTHREAD 入口 `0x151b0` 与照片返回 PC 推算，
该次 dyld 基址为 `0x100e53000`，FAR 相对该基址为 `0x8c000`。
这恰好是此 dyld 文件 `__DATA_DIRTY` 的起始偏移。
这是地址关联，不是该内核异常一定来自 PID 1 的证明：现有预算并未绑定线程或任务。

不能仅因发生 copyin 异常就称为 panic。XNU 的 copyio 恢复路径会先尝试
`arm_fast_fault` / `vm_fault`，失败时也可能跳到 copyio 恢复入口返回 EFAULT。
Run 33 没有记录这些处理结果，故尚不能区分正常恢复、重复重试或后续路径阻塞。

## PAN 配置不匹配线索

已核对本次实际二进制，而不是仅凭源码推断：

- `_copyin` / `_copyout` 的正常路径没有启用和关闭用户访问的 PAN 配对指令；
  当前基线按无 PAN 支持的 BCM2837 配置构建。
- 启动 `0xfffffff007403378` 和后续比较常量均构造 SCTLR_EL1 `0x3454593d`。
  其中 SPAN（位 23）为 0，在支持 PAN 的处理器上会于相关异常入口自动设置 PAN。
- 该设置与无 PAN 管理的 copyio 路径不匹配。进入 EL1 后若 PAN 为 1，
  用户可访问页可能被内核读取时触发权限异常，即使页表本身已能通过快速缺页检查。
- 上游另有 `native-arm-pan.patch`，通过源码选项 `XNU_NATIVE_PAN` 启用 PAN 管理；
  不能把已同步工具或存在该补丁误当成当前预链接二进制已重新编入该功能。

这是重点嫌疑，尚不是已证明的本次故障根因。
Run 33 的 `CPSR=0` 来自准备返回的 **用户态保存状态**，
不能用它推断后来 `__bcopyin` 故障时的内核 PAN 位。
需要记录内核故障自身的保存 CPSR，并核对实际运行时 SCTLR 和缺页处理结果。

## Run 34：只补充证据

不修改 SCTLR 启动常量、PAN 状态、页表权限、copyin 读指令或异常恢复决策。
不新增安全检查绕过，不源码重编译 XNU，不改原生全高度显示、无标志及循环覆盖逻辑。

### 返回前状态

保留 `EL0 recount begin` / `done`、恢复前 PC/CPSR/SP。
将已确认的 VBAR/CPACR 两行替换为实际 `EL0 restore SCTLR`，减少冗余输出。
该探针依然位于 SIMD/GPR 恢复和 `eret` 之前，不能当成用户态执行证明。

### 内核故障上下文

保留原有最多 4 组 `EL1 sync ESR` / PC / FAR。
只对第一组追加下面四行，避免重复故障刷掉关键日志：

- `EL1 saved CPSR`：故障保存状态 `+0x110`；PAN 为位 22（掩码 `0x400000`）。
- `EL1 saved LR`：`+0xf8`，定位实际 copyin 调用来源，不解引用不可信栈链。
- `EL1 saved x0`：`+8`，定位故障时用户源地址。
- `EL1 saved x2`：`+0x18`，读取故障时的寄存器值。

`x2` 已受复制循环的减法影响，不把它错误标作原始 copyin 长度。
所有信息均读取已经保存的上下文，保持原 `_current_thread` 返回行为。

### 缺页处理结果

只包装 `_sleh_synchronous` 内核数据异常路径的两个已核实 BL：

| 调用点 | 原目标 | 输出 |
| --- | --- | --- |
| `0xfffffff0079fc800` | `_arm_fast_fault` | `EL1 fast_fault ret=...` |
| `0xfffffff0079fc830` | `_vm_fault$XNU_INTERNAL` | `EL1 vm_fault ret=...` |

不包装这两个函数的全局入口，也不改变用户态缺页路径。
原始 x0–x7 参数不变，日志发生在原函数返回之后；原始完整 x0 返回值保持不变。
仅在已启用诊断且出现过被记录的内核异常后输出，两处合用最多 8 条返回值预算。
私有区 `+16` 原本未使用，本轮将其用于该预算；init exec 前重置原有完整 32 字节区。

判读时，0 为成功，2 为 KERN_PROTECTION_FAILURE。
若重复同一读异常、保存 PAN=1 且快速处理成功仍重试，将进一步支持 PAN 不匹配解释；
若 PAN=0，则需转向调用者、页表权限或 TLB 等证据，不凭静态配置直接下结论。
若 vm_fault 返回失败，则结合原 copyio 恢复逻辑核对，不能把返回码直接当作内核崩溃。

## 主机验证

- 39 项实际 ARM64 钩子与原生控制台机器码测试通过。
- 覆盖内核保存 PAN 位原样输出、详情只出现一次、两个结果包装器的全部参数和完整
  返回值保持，以及关闭/未发生内核故障/8 条预算耗尽时仍正常调用原函数。
- 静态核对 copyin 故障指令、两个 SCTLR 启动常量没有变化。
- 原生显示函数的完整机器码哈希与 Run 32 相同，未增加全局日志钩子。
- 对象无重定位，注入 5656 字节，未超过 5712 字节代码洞。
- 从 Run 29、Run 33 生成的内核逐字节一致；重复打补丁哈希不变。
- 9 项 boot 容器及 3 项 ADT 测试通过，共 51 项主机测试。
- 最终 boot 镜像结构及 gzip/固件/DTB/空 Android ramdisk/内嵌 FAT 验证通过，
  从实际 FAT 提取的内核与测试输入逐字节一致，并再次通过 39 项机器码测试。

Unicorn 测试验证的是代码与寄存器约定，不是设备的 PAN/MMU 行为。
主机 SCTLR 测试输入关闭了 MMU 位，不能将其值当成手机读数。
本轮继续使用已同步的上游 `16e592abee8a550dec8154ed1f38b5ebc4f16213` 工具打包。

## 产物

`UniXNU-fairlady-run34-boot.img`：11,509,760 字节。

启动镜像 SHA-256：
`e43ee58a6c34b3de3c45d71cef7787add136da369856c9b9423097effd4458da`。

内核 SHA-256：
`772aab718a74d87595e7c55e75a414fadabcca8458be86826c5950a4564139ff`。

临时启动：

```bash
fastboot boot UniXNU-fairlady-run34-boot.img
```

继续拍全屏，重点保留 `EL1 saved CPSR` / LR 和 `fast_fault` / `vm_fault` 返回值。
Run 33 镜像保持不变，默认 release 镜像仍为 Run 29；本轮未操作手机或分区，
未访问 Android `/dev/block/sda15`。

## 后续实机反馈

2026-10-25 18:04 的照片显示运行时 SCTLR_EL1 为 `0x3454599d`，SPAN 仍为 0；
故障自身保存的 CPSR 为 `0x22400204`，其中 PAN 位 22 为 1。
PC 仍是 `0xfffffff0074074cc`，FAR 与保存 x0 均为 `0x100d1a000`，保存 x2 为 `0x148`。

保存 LR `0xfffffff0073d71e8` 对应 `_telemetry_process_sample` 在
`0xfffffff0073d71e4` 调用 `_copyin` 后的返回地址，原调用长度为 `0x158`。
源码相应代码读取被采样任务的 `dyld_all_image_infos`，与 FAR 位于 dyld 的
`__DATA_DIRTY` 起始处一致；它不是 dyld 自己执行到的内核 PC。

可见最多 4 组相同异常，以及共 8 条 `EL1 fast_fault ret=0`，没有 vm_fault 返回行。
快速处理成功会直接返回原故障指令，PAN 对用户页的禁止访问却没有解除，因而继续触发。
这补齐了 Run 33 缺失的关键证据。下一步修正见 [Run 35](launchd-pan-compat-run35.md)。
