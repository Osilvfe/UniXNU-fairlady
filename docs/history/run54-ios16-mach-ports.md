# Run 54：iOS 16 registered-port RPC 源码兼容

## 现场与定位

Run 53 照片 `2026-10-26-17-33-54-448.jpg`：

```text
handoff=0x20000000 kernel=0x20000000
available=0x10c25 critical=0x1999
ready=0x2b  UFS failures=0
initproc exited -- exit reason namespace 7 subcode 0x1
could not set up inheritance port
```

这次不是 jetsam，也不是最后几行时区文件的 ENOENT。
namespace 7 是 LIBXPC；原始 launchd 已走到自己的初始化逻辑。
本机原始 launchd SHA256：
`12370e5ee35bf28ae479b6c4b4455f4f4693ab803e37c5eb3032537c18cac61c`。
其反汇编在 `out/run54-analysis/launchd.disassembly`：

```text
0x100016dfc  创建 inheritance port
0x100016e14  mach_ports_register(mach_task_self(), &port, 1)
0x100016e18  返回值非零 -> 0x100016f40
0x100016f40  could not set up inheritance port
```

当前磁盘为 iOS 16.7.16 / 20H392，源码内核为 XNU 10063.141.1（iOS 17）。
对照 Apple `xnu-8796.141.3` 的 `task.defs`、`ipc_tt.c` 与当前版本，发现
RPC 3403、3404 的消息布局改变：

| RPC | iOS 16 | 当前 XNU 默认 |
| --- | --- | --- |
| 3403 注册 | 一个 OOL 端口数组描述符，带数量 | 三个内联端口描述符 |
| 3404 查询 | 回复一个 OOL 端口数组 | 回复三个内联端口描述符 |

旧请求会在生成的现代 MIG 检查器中以 `MIG_BAD_ARGUMENTS` 拒绝，尚未调用实际注册函数。
这已用两种配置生成的真实检查器离线复现；没有在实机直接采集这次 Mach 返回值，
因此该返回码属于离线复现证据，不冒充实机抓包。

## 源码修复边界

`patches/run54/ios16-registered-ports.patch`：

- `CONFIG_XNU_IOS16_REGISTERED_PORTS=y` 只在当前设备配置显式启用；默认关闭。
- 同时恢复 3403 请求和 3404 回复的旧 MIG 数组接口，不能只改注册函数。
- 适配器仍调用当前 `_kernelrpc_mach_ports_register3` / `lookup3`；
  保留 task 存活检查、锁、immovable-send 拒绝、旧权利释放和 send-right 复制逻辑。
- 最多三个端口，未提供位置补 null。成功时接管端口并释放输入数组；失败时不接管，
  由 Mach 的原有错误清理路径处理。查询失败释放临时数组，不修改输出参数。
- 使用当前 `mach_port_ool_t.port` 和 `mach_port_array_alloc/free`，
  不强转旧 `ipc_port_t *`、不沿用旧 kalloc 类型，保留当前 OOL 元素表示与分配语义。
- 没有修改 launchd、dyld cache、签名、安全策略或 Mach 返回值来伪造成功。

这是构建时选择的 iOS 16 ABI，不是双协议自动识别。
当前 profile 不支持直接混用要求新版 3403/3404 布局的 iOS 17 libsystem；
升级整个 userspace 时应关闭选项并重新生成 MIG 文件。
原有现代内核 helper 仍保留，`kern_exec` 等内部调用不改旧接口。

构建接线另存为 `patches/run54/controller-registered-ports.patch`：
MIG 预处理与 `ipc_tt.o` 使用相同开关；切换时清除生成的 task 接口、相关 object 和链接结果。
设备配置由 controller 的现有 `CONFIG_XNU_* -> XNU_*` 转换传入。
将源码补丁复制到 controller 的 `patches/xnu/`，对现有 controller 应用接线补丁即可；
当前工作区已经完成，勿重复应用。没有更换固定 controller revision 或覆盖其已有改动。

## 构建与验证

独立 `out/run54-build` 从干净 XNU feed 开始，不复制旧 object。
使用用户目录 `out/linux-toolchain`，controller 为带原有修改的 `eb4405b`，
XNU 源码 revision `d8b80295118ef25ac3a784134bcf95cd8e88109f`。
初轮发现 OOL 类型变化，修正后最终 kernel 命令退出码为 0。
没有调用旧绝对偏移 patcher，没有写系统目录，没有刷写手机。

专项测试：

```sh
python scripts/test-fairlady-registered-ports.py --tree out/run54-build/fairlady/tree
```

- 运行真实 helper/适配器源码的 ASan/UBSan 测试：0/1/3 个端口、数量越界、空数组、
  空/死亡 task、immovable 拒绝、旧引用释放、复制权利、成功/失败数组归属。
- 实际工具链生成默认、关闭、开启三种 MIG 结果；默认与关闭相同。
  真实检查器复现新格式拒绝旧请求，旧格式接受合法请求，并拒绝描述符/数量/大小错误。
- 验证查询回复为 OOL 数组；保留 `convert_port_to_task_mig` 与 task 引用释放。
  实际构建生成的检查器与测试生成结果一致，实际 `ipc_tt.o.json` 确认开关为 1。
- 配置切换测试确认生成接口、helper object 与内核重链接的失效处理。
- 实际最终内核及镜像内核包含新旧 helper 和旧 MIG handler；ARM64 反汇编确认
  adapter 调用真实 register3，并仅在成功时释放数组。

另有 4 项 ADT、10 项配置、7 项 trust/打包、12 项内核特征测试；
实际 cache observer、联合根拒绝路径、framebuffer 和 panic 入口测试全部通过。
真实 DarwinBoot ARM64 ADT parser 接受 512 MiB 树、拒绝三个异常尺寸；该测试不调用 allocator。

预链接保留相同 15 个 Apple 组件和 30,259 个 bindings，源码可执行段逐字节不变。
没有添加 Sandbox kext 或其他无关组件。

独立解析实际 Android v4/gzip 并提取 FAT，确认：

- Run 36 的 Shim、UEFI FD、原厂 DTB、boot signature 逐字节不变。
- 与 Run 53 的全部 FAT 文件相比，只有 `EFI/UniXNU/Payloads/kernel.macho` 改变。
- 原始 20H392 trust bundle、512 MiB ADT、精简日志和启动参数不变；没有 probe=12。
- FAT32 检查通过；内核 116,375,552 字节，低于 loader 的 128 MiB 文件读取上限。

记录：`out/run54-analysis/container-validation.json`、`firmware-parser.json`、
`registered-ports.instructions`、`out/run54-image/boot.json`。
五项预链接资格仍为 false，镜像 `hardware_tested=false`；这是受控 bring-up 候选，
不宣称 ABI 全面兼容、已修好实机退出或已进入 UI。

## 已有工作区的构建入口

以下命令从设备仓库 `UniXNU-fairlady` 运行，描述本次实际使用的入口。
仅在保留带修改的 controller、工具链、feeds、外部头文件和 VerifiedRoot archive 时可继续；
不是从全新 checkout 一键恢复，也不保证逐字节复现。不同修复请新建 Run 输出，勿覆盖本轮记录。

```sh
export UNIXNU_DEVICE="$PWD"
export UNIXNU_TOOLCHAIN="$PWD/out/linux-toolchain"
export XNU_PMGR_REFERENCE="$PWD/out/run41-prelink/kernel.prelinked.macho"
export XNU_PMGR_ORIGINAL="$PWD/out/ipsw/21H461/kernelcache.decompressed"
python out/linux-controller/unixnu kernel --out out/run54-build -j 8
```

需要联网时可仅对当前终端设置代理 `http://127.0.0.1:7897`。
首次 bootstrap 的预期缺 archive 与实际编译错误必须区分；检查最终命令退出码和
`out/run54-build/fairlady/logs/kernel.log`，不能只看 bootstrap 日志末尾。

原始输入、签名 owner policy、预链接与 Run 36 外层重打包是后续独立步骤，
单独执行 `kernel` 不会产生可供 fastboot 使用的 boot.img。
完整现场依赖保留清单见[交接页](status-through-run92.md#构建现场与保留项)。

## 产物

```text
source kernel SHA256
e7e6b83ad687c7a7b0a8f40c448e91e01f8bc56ad62d1997aeeb82728740967b

prelinked kernel SHA256
6a6fcabb57197fc44607dc93cef4453022fc9864f4c3fb07aa48942a23e5b88b

UniXNU-fairlady-run54-ios16-mach-ports-boot.img
80,654,336 bytes
SHA256 16bebd30a7c15d2036fee4998a4a1667ff94665d24dbed02f4734ba8d60ceeb3
```

在 `/home/osilvfe/Documents/dev/UEFI` 临时启动，保留旧镜像，不写分区：

```sh
fastboot boot UniXNU-fairlady-run54-ios16-mach-ports-boot.img
```

发布时下一轮重点看 `could not set up inheritance port` 是否消失，以及新的 panic 原文或最后阶段。
没有新增逐条 syscall/Mach 刷屏。若仍停在同一分支，再针对 3403 的实际返回值取证，
不以缺失的时区文件或未加载的无关组件替代直接证据。

## 实机结果（2026-10-26 18:15）

用户新照片 `2026-10-26-18-15-47-095.jpg` 显示：

```text
mount[3] exited -- no exit reason available -- (signal 0, exit status 66 )
handoff=0x20000000 kernel=0x20000000
available=0x10c16 critical=0x1999
16K blocks=0x28b79 ready=0x2b
UFS reads=0x615d failures=0
```

inheritance-port 失败已经越过，新的停止点是 mount 子进程正常退出非零状态，
不是 launchd 自身的旧 LIBXPC 错误，也没有信号杀死或 `CS_KILLED` 的现场标记。
PID 1 的观察区还记录了 `/sbin/fsck` 和 `/sbin/mount` 的成功 stat；
不能将其误报成子进程内 mount 操作成功，当前 observer 不记录其完整内部调用。

当前内核 `proc_handle_critical_exit()` 对关键子进程退出触发 panic，符合屏幕格式。
状态码 66 本身不足以证明是哪个文件或属性缺失，需要对照真实 mount 二进制/输出。
上游 `check-mount-phase-checkpoints.py` 已有不同系统输入上的 phase-1 / boot-manifest-hash
案例，是下一步优先参考，不冒充本机 stderr 已被采集。
发布时 JSON 报告保持原样，硬件观察在本文追加；没有反写预链接资格为 true。

后续已提取本机原始 mount 并执行其 ARM64 manifest-reader 正/负控，
Run 55 只启用上游 owner boot-manifest 实现；见[本机取证、修复边界与新候选](run55-owner-boot-manifest.md)。
