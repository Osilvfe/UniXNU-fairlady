# 无 PAN 旧构建的兼容修正：Run 35

## Run 34 现场结论

照片中保存 CPSR `0x22400204` 的 PAN 位为 1，实际 SCTLR_EL1 `0x3454599d` 的 SPAN 位为 0。
`__bcopyin` 持续在同一 `ldp` 读用户页时发生权限异常，而 `arm_fast_fault` 连续返回成功。
当前二进制没有编入 copyio 的 PAN 开关操作，两者组合使原指令反复重试而不能完成。

调用者不是 dyld 内部代码：保存 LR `0xfffffff0073d71e8` 指向
`_telemetry_process_sample` 的 copyin 返回位置，调用点在 `0xfffffff0073d71e4`。
它以 `0x158` 字节读取被采样任务的 dyld 元数据；循环先减去 `0x10`，
故障时 x2 为 `0x148`、x0 仍等于 FAR，与现场一致。
本次返回前 PC `0x100ca31b0` 推算 dyld 基址为 `0x100c8e000`，
FAR `0x100d1a000` 正好对应 `__DATA_DIRTY` 的 `+0x8c000`。

不通过关闭 telemetry、跳过 copyin 或伪造缺页处理成功来隐藏该问题。
仍未观察到用户态同步异常或 SVC；需用修正后的实机结果验证是否越过此阻塞，
不能提前宣称 dyld 或 launchd 已经运行成功。

## 当前二进制的最小兼容修正

当前预链接内核是未启用原生 PAN 支持的旧构建，其内核保存状态按无 PAN 契约初始化。
在这种构建里，异常入口不能擅自把 PAN 设为 1，却又没有对应 copyio 操作恢复访问。
本轮将 SCTLR.SPAN（位 23）设为 1，令异常入口保持 PAN，而不是自动置位。
没有新增直接写 PSTATE.PAN 的指令。

只修改两个已经核对的 MOVK 常量：

| 地址 | 原指令 | 新指令 |
| --- | --- | --- |
| `0xfffffff007403378` | `movk x0, #0x3454, lsl #16` | `movk x0, #0x34d4, lsl #16` |
| `0xfffffff007403390` | `movk x1, #0x3454, lsl #16` | `movk x1, #0x34d4, lsl #16` |

写入常量从 `0x3454593d` 变为 `0x34d4593d`，两者异或恰为 `0x800000`，其他位不变。
第二处是启动阶段的常量比较，必须与第一处同步，否则会停在 B.NE 自循环。
保持 MSR、ISB、比较和分支指令不变；实际硬件读回可能规范化其他架构位，
后续应核对 `EL0 restore SCTLR` 的 SPAN 位，而不是要求全部位与写入常量完全相同。

保留 Run 34 的限量状态、PAN 保存值、调用者及缺页结果诊断，不改显示逻辑。
除这两个指令和诊断代码洞中的版本文字外，Run 35 内核与 Run 34 逐字节相同。
copyin/copyout 函数、故障读取指令、采样器和缺页返回值均不变。

补丁脚本首先验证已知无 PAN `_copyin` / `_copyout` 的完整函数哈希。
若二者发生变化则在写入内核之前拒绝，避免将旧构建兼容修正误用于原生 PAN 新构建。

**这是无 PAN 旧构建的 bring-up 兼容方式，不是启用了完整 PAN 安全保护。**
它不作为生产环境的 PAN 方案，也不应与下面的源码构建方案混用。

## 后续源码构建修正

在 `configs/fairlady_defconfig` 增加 `CONFIG_XNU_NATIVE_PAN=y`。
已分别验证当前主工具树与设备固定版本工具树的配置映射，均输出 `XNU_NATIVE_PAN=1`；
对应脚本启用 `native-arm-pan.patch` 提供的 PAN 支持和 ARMv8.1 编译选项。
这才是后续源码内核应使用的完整 PAN 管理方案，包括 copyio 的用户访问开关。

配置变更只影响重新生成配置后的源码构建，不会把现有预链接二进制变为原生 PAN 构建。
本轮没有源码重编译 XNU，也没有触发远程构建、提交或推送。
未来构建需先重新运行 `./unixnu defconfig fairlady_defconfig`；
不要将本脚本的固定旧二进制地址及 SPAN 兼容补丁直接用于新链接布局。

## 验证

- 43 项实际 ARM64 钩子与机器码测试通过，含 Run 34 基线逐字节差异范围校验。
- 执行实际常量生成与比较指令，确认两个寄存器均为新值且不会进入比较自循环；
  这里只验证指令计算，没有用 Unicorn 代替手机验证 PAN/MMU 行为。
- 验证 copyio 函数完整哈希保持，未知 copyio 输入被拒绝且文件未被写入。
- 3 项设备准备/源码配置、9 项 boot 容器、3 项 ADT 测试通过，共 58 项主机测试。
- 从 Run 29 与 Run 34 生成的内核逐字节一致；重复打补丁哈希不变。
- 注入仍为 5656 / 5712 字节，对象无未解析重定位，原生显示函数完整哈希不变。
- 最终 Android Boot v4 的 gzip、固件、DTB、空 Android ramdisk 和内嵌 FAT 验证通过；
  从实际 FAT 提取内核后，再次通过 43 项机器码测试并与输入逐字节比较。

## 产物与实机检查

`UniXNU-fairlady-run35-boot.img`：11,509,760 字节。

启动镜像 SHA-256：
`acabcbdd6d1090ba728d06526a7f105b10ac71cf9a90f0fe2d0305a3cd9e3ac4`。

内核 SHA-256：
`39488a64774aee1386fb4f417222cd74666cafab3f9e1398a2d87219562a4b66`。

```bash
fastboot boot UniXNU-fairlady-run35-boot.img
```

请保留全屏，检查 SCTLR.SPAN 是否为 1、原重复异常是否消失，以及有无新的 EL0 异常或 SVC。
没有看到某条日志不能直接证明其从未发生，原有限量与循环覆盖机制仍在。

Run 34 镜像保留作对照，默认 release 镜像仍为 Run 29。
本轮仅主机修改、打包和验证，没有执行手机启动或分区读写，未访问 Android `/dev/block/sda15`。

## 后续实机反馈

2026-10-25 18:25 照片显示 SCTLR_EL1 为 `0x34d4599d`，SPAN 已置位。
启动继续推进到 dyld 的实际依赖解析，并通过退出负载报告：
`Library not loaded: /usr/lib/libSystem.B.dylib`，理由包含 `no dyld cache`。
PID 1 因该加载失败退出，内核随后报告 `initproc failed to start`。

这与 Run 34 的 PAN 重试死循环不同，已具有用户态 dyld 执行证据；
但尚不能说 launchd 主体或系统服务启动成功，也不能仅由 `no dyld cache` 推断
是缓存文件不存在还是其发现、签名、映射等环节失败。
下一步见 [Run 36 缓存加载诊断](launchd-cache-load-run36.md)。
