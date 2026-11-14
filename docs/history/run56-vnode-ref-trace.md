# Run 56：vnode 引用计数错误的源码定位版

## 当前未修复的错误

发布时最近实机为 Run 55，照片 `2026-10-26-19-37-52-043.jpg`：

```text
vnode_rele_ext: ... usecount -ve : -1. v_tag = 0, v_type = 8, v_flag = 84801
@vfs_subr.c:2692
caller=0xfffffff00b30cb1c
```

caller 符号化后仍是 `vnode_rele_internal` 内的检测/报错位置，并非实际多释放引用的调用方。
`v_type=8` 是 VBAD，但当前照片不足以区分 stale reference、文件描述符释放、根目录切换、
联合目录枚举、回收或其他路径。`keybagd` 的成功 stat 也不能证明该进程就是出错调用者。

本次重新 fetch 上游，`origin/main` 仍为 `ae687009348296e97e49ce6e925795044f363ce6`；
没有找到与本次错误已证实同因、可以直接替换的现成修复。
已核对 owner root/cache 的 `vfs_devvp()` 取 iocount 与 `vnode_put()` 配对、
lookup 返回 mounted-root 的 put 配对，以及上游联合目录枚举的 vnode 引用转移。
静态审查不等于排除所有生命周期/并发问题；没有据猜测撤掉已用于当前启动的联合根补丁。

**Run 56 没有修复该引用归属错误。它补齐下一步修复需要的直接证据，不伪造成功。**

## 观察范围

`patches/run56/native-vnode-ref-failure-trace.patch` 增加
`CONFIG_XNU_VNODE_REF_TRACE=y`，默认关闭，且仅在 `XNU_BOOT_PROGRESS=1` 时启用。
唯一调用点位于既有 `old_usecount < 1` 错误分支内，普通引用释放不记录、不采栈、不刷屏。

错误时仍以相同 vnode、原始递减结果和原字段调用 panic，额外显示：

```text
VNODE CONTEXT <actual process>[pid] sc=<decimal> io=<count> lflag=<hex>
release=<actual return address> root=<current rootvnode> mount=<pointer>
BT count=<0..8> flags=<native backtrace flags>
<frame 0> <frame 1>
<frame 2> <frame 3>
<frame 4> <frame 5>
<frame 6> <frame 7>
```

- process 与 syscall 来自当前实际 proc/uthread；`sc` 是十进制，缺少 uthread 时为 -1。
- `release` 来自 `vnode_rele_internal` 的真实返回地址，不再只有其内部 panic 调用点。
- 使用 XNU 自带 `backtrace()`，最多八帧，沿其现有当前线程栈边界检查。
  不新增裸指针遍历栈的实现，不扩展 vnode 或原厂驱动的结构布局。
- 帧数组先清零，空栈和截断栈保留 count/flags；mount 只显示指针，不追逐已失效对象。
- 保留原有计数递减、锁、iocs、reclaim、panic；不加引用补偿、不跳过 VBAD、不禁止回收。

对新增 gated include/helper/hook 做反向还原后，`vfs_subr.c` 与 Run 55 逐字节一致。
构建接线保存在 `patches/run56/controller-vnode-ref-trace.patch`：只给 `vfs_subr.o` 加开关，
并在 trace/progress 模式切换时失效该 object，防止 bootstrap 的关闭态被正式构建复用。

## 构建和测试

独立 `out/run56-build` 从干净 feed 重编，不复用旧 object。
controller 为保留必要修改的 `eb4405b`，XNU revision 仍为
`d8b80295118ef25ac3a784134bcf95cd8e88109f`，全部工具仍位于用户目录。
最终 kernel 构建退出码 0；实际 `vfs_subr.o.json` 包含 trace=1，模式 stamp 为 `1:1`。
实际 ARM64 helper 指令调用真实 `_backtrace` 和 `_panic`，不是主机 stub 链入内核。

验证包括：

- 新专项 C/ASan/UBSan 测试运行实际错误 hook/helper 源码；四种 trace/progress 组合都通过。
  合法引用不采栈，underflow 仍 panic；覆盖进程/内核线程、空/八帧栈、原始错误文本和未改对象字段。
  主机测试对 backtrace 使用显式 stub，只验证调用契约/边界和格式，不冒充真实内核展开已运行。
- 1216×2640 实际 framebuffer renderer 测试包含完整新 panic、八帧、长路径和其他状态，
  无裁切；正常日志代码与布局未改，仍全屏、无 logo、从上向下覆盖、panic 后冻结。
- 原始 panic/with-options/with-data 入口回归通过；registered-port MIG、cache observer、
  联合根正/负控、owner manifest 正控及 12 个拒绝场景通过。
- 4 项 ADT、12 项配置、7 项 trust/打包和 12 项内核特征测试通过。
  实际 ARM64 ADT parser 接受 512 MiB 树、拒绝三个异常尺寸，不冒充 allocator 的硬件测试。
- 模式反向应用检查通过；没有修改原始 userspace、owner manifest、trust bundle 或启动参数。

专项测试命令：

```sh
python scripts/test-fairlady-vnode-ref-trace.py --xnu out/run56-build/fairlady/tree/.cache/xnu-work
```

仍为相同 15 个原始 Apple 预链接组件和 30,259 个 bindings；源码可执行段预链接后逐字节不变。
独立解析实际 Android v4/gzip 并提取全部 FAT 文件，与 Run 55 相比只改变内核。
Run 36 Shim、正确的 UEFI FD、原厂 DTB、boot signature 全部不变；
原始 20H392 trust、512 MiB ADT、无 probe=12/无 spam 的参数保持。FAT32 检查通过。

五项预链接资格保持 false，`hardware_tested=false`、`root_cause_fixed=false`。
记录在 `out/run56-analysis/trace-inputs.json`、`vnode-failure.instructions`、
`container-validation.json`、`firmware-parser.json` 和 `out/run56-image/boot.json`。

## 产物与下一次反馈

```text
source kernel SHA256
b9e91eddf286c72be9fa113a755561ae1b25c5373897e7a97533e2478553ac2b

prelinked kernel SHA256
0cee56c61f53eae9a861a6a9eeb91ca45694373d9624324f5a38c67a5c6b6112

UniXNU-fairlady-run56-vnode-ref-trace-boot.img
80,654,336 bytes
SHA256 49ffad13e8ae5aa98942d785c86d0cc14b876a49fe4fdfd696b5dfaffda8eab7
```

从父目录手动临时启动，不写分区：

```sh
fastboot boot UniXNU-fairlady-run56-vnode-ref-trace-boot.img
```

下一次仍可能是相同 panic，这是保留检查的预期。请优先拍全 `MESSAGE` 中
`VNODE CONTEXT`、`release=` 和 `BT` 的四行地址，再保留其他状态。
返回地址必须按 Run 56 对应内核及预链接报告符号化，不能套旧 Run 55 地址。
若未再复现旧 panic，应记录新的真实停止点；不能因布局/时序变化就宣布引用问题已修复。

## 后续实机结果：重启清理中的次生 panic

Run 56 照片 `2026-10-26-20-40-13-467.jpg` 已显示：

```text
VNODE CONTEXT keybagd[11] sc=55 io=0 lflag=10
release=0xfffffff00b2f67a4 root=0xfffffff6eb677e20
victim=0xfffffff6eb677790 mount=0xfffffff00b976ab8
BT count=8 flags=3
0xfffffff00b30cc84 0xfffffff00b30cb04
0xfffffff00b2f67a4 0xfffffff00b30de88
0xfffffff00b30d390 0xfffffff00b30d8d0
0xfffffff0056c8e8c 0xfffffff00b31a558
```

按本轮预链接内核符号化：`native_vnode_rele_failure → vnode_rele_internal →
vnode_update_identity → vclean → vnode_reclaim_internal → vflush → 原始 APFS → dounmount`。
系统调用 55 是 `reboot`，不是普通启动 I/O；`keybagd` 已经请求重启，
引用 underflow 出现在卸载文件系统的清理过程中。原始 vnode 检查仍然有效，引用错误没有修复。
victim 为已回收的 VBAD（VL_DEAD），不是照片中的当前 root vnode。

必须同时追查重启之前的 keybag 初始化失败，不能只跳过清理 panic，让设备无提示重启。
实际 20H392 `/usr/libexec/keybagd` SHA256 为
`747271703b7aff98420ed23788a362716025506d8d0ba8c703fb78e5b3ec1b9b`。
它的 fatality 路径会输出 `FATAL KEYBAG ERROR`、请求恢复模式并执行 `reboot(0)`；
当前照片尚未采到该错误的原文，不将静态分支分析当成实机 stderr。
当前镜像没有 AppleKeyStore 服务，也没有挂载可写 Data；这些是已知缺口，尚不能只凭照片区分具体失败分支。
