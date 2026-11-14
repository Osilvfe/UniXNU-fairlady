# Linux 用户目录工具链与源码构建

## 当前入口（2026-10-26）

本文的首轮构建结果和补丁对照保留为历史记录；当前状态以
[文档索引与交接](status-through-run92.md)、[Run 53 实机结果](run53-owned512-clean-log.md)
以及 [Run 54 ABI 实测](run54-ios16-mach-ports.md)、[Run 55 当前候选](run55-owner-boot-manifest.md)为准。
Run 55 已在实机转入 vnode 引用计数 panic；当前交付为
[Run 56 源码定位版](run56-vnode-ref-trace.md)，不是已解决该引用错误的版本。

本机继续构建必须使用 `python out/linux-controller/unixnu`，不要执行设备根目录的
`./unixnu` 或自动重建/重置 controller。工具链仍完全位于用户目录。
Run 54 的已有工作区重建命令、必要环境和局限见其[构建入口](run54-ios16-mach-ports.md#已有工作区的构建入口)。
下一轮修复应使用新的 Run 输出与镜像名，保留 Run 36 和后续各轮产物。

## 2026-10-25 首轮构建结果（历史）

本机已成功从源码构建 fairlady XNU，构建命令退出码为 0。
全部专用工具和兼容脚本位于 `out/linux-toolchain/`，没有写入 `/usr/bin`。
`tcsh`、`unifdef` 等主机依赖由用户安装。

独立产物：

```text
out/linux-build/fairlady/kernel/kernel.macho
SHA256 c2477d5c761601ab09ee4e30c295d29c64549e21ec18b356f674441aeb8d7fdb
```

这是 source-only 内核：包含源码 corecrypto、libpthread、ArmCpu、ArmDTPlatform、
BootProgress、NativeUfs 和 IOBlockStorageDevice，不含预链接 Apple APFS 等驱动或根文件系统。
不是 Run 37 启动镜像，也不能直接替换 Run 36。

对最终可执行 Mach-O 而非仅中间对象的检查结果：

- `kernel-features.json` 确认 `_cs_native4k_hash_cache_version=1`、准备函数和统计变量已链接。
- `kernel-copyio.txt` 确认 `_copyin`、`_copyout`、`_copyinstr` 均有读取 PAN、关闭 PAN、恢复 PAN 的指令。
- 这些检查不等于原始缓存签名注册、真实缺页校验或 PID 1 已在实机通过。

检查记录位于 `out/linux-build/fairlady/logs/`。
bootstrap 首轮因外部 corecrypto archive 尚未生成而链接失败是预期过程；
driver 随后构建 archives，并完成最终内核链接。不能仅以 bootstrap 日志判断最终结果。

## 工具链

采用[上游构建指南](https://unixnu.com/zh/building)的 Linux 实现：

| 工具 | 实际来源 |
| --- | --- |
| XNU 专用 Clang | LLVM `58c46bae21181fb4240cf964461bea738d96d50e`，应用上游 type builtins 补丁 |
| ld64 / cctools | `1030.6.3-ld64-956.6`，commit `904de2a71d4da6a9b30d2efaf912a10ddc7d9ddb` |
| MIG | `bootstrap_cmds-138` |
| IIG | iig-port `ea6d147d668ca15d490da638012243fcd705f30d` |
| libdispatch | `swift-6.4.0-RELEASE` |
| LZFSE | `e634ca58b4821d9f3d560cdc6df5dec02ffc93fd` |
| xcrun / plutil / codesign | `CommandLineTools/usr/bin/` 下的上游兼容脚本 |

Linux 源码准备将 XNU makefile 中三个固定的 `/usr/bin` 工具路径重定向至 `CLT_PREFIX`。
未修改系统目录或全局 PATH；也未用普通系统 Clang 冒充 XNU 专用 Clang。

从工作区根目录安装或继续构建工具链：

```sh
HTTPS_PROXY=http://127.0.0.1:7897 HTTP_PROXY=http://127.0.0.1:7897 \
  LDFLAGS=-fuse-ld=lld \
  python3 -u UniXNU-fairlady/scripts/setup-linux-toolchain.py -j 2
```

代理仅用于当前命令，网络正常时可移除。使用 `-j 2` 控制编译内存。
工具链清单在 `out/linux-toolchain/toolchain-build.json`，所有阶段均完成至 `ready`。

## 隔离构建与重建

设备 wrapper 的 `upstream.rev` 仍固定在 `d9460ebbbf43dd7f21b0ef3f62e9437c35b2315c`，
没有直接覆盖旧配方或升级该 pin。本次单独建立 `out/linux-controller/`，
基于主仓库本地提交 `eb4405b194dc9af57341a121f36fbf5ba6393b64`，
合并设备的早期日志、4K 内存和定时器适配、source-only 导出和 NativeUfs archive 构建逻辑。
ArmCpu、ArmDTPlatform 与 NativeUfs 的设备差异也分别迁移至隔离副本。

隔离副本保留最新 Linux 构建流程，使用 NativeUfs 而非直接套用 ShengUfs 构建路径。
Python 3.14 的 GitHub 证书链兼容问题通过系统 curl 获取公开头文件解决，
保留 TLS 验证、HTTPS 限制及下载后的 Git blob 哈希校验。

以下为首轮 `out/linux-build` 的历史重建方式，不会生成当前 Run 54 镜像。
保留相应 controller、工具链、owner archive 和生成状态时，从工作区根目录执行：

```sh
UNIXNU_DEVICE="$PWD/UniXNU-fairlady" \
  UNIXNU_TOOLCHAIN="$PWD/UniXNU-fairlady/out/linux-toolchain" \
  HTTPS_PROXY=http://127.0.0.1:7897 HTTP_PROXY=http://127.0.0.1:7897 \
  python UniXNU-fairlady/out/linux-controller/unixnu kernel -j 2 \
  --out "$PWD/UniXNU-fairlady/out/linux-build"
python3 UniXNU-fairlady/scripts/check-fairlady-kernel-features.py \
  UniXNU-fairlady/out/linux-build/fairlady/kernel/kernel.macho
```

本次还在 `out/linux-build/` 保存了 controller、组件和实际 XNU 工作源码的补丁，
新增头文件等未跟踪输入归档、设备构建输入、工具链修改及 `build-manifest.json`。
该 manifest 记录源码 revision、补丁/配置/工具/产物哈希与构建命令。
这些是构建审计和迁移材料，不是已接入旧 wrapper 的一键升级配方，
也不保证不同主机生成逐字节相同的内核。
`out/` 被 Git 忽略；清理前应备份这些材料，不能只保留内核文件。

## 上游补丁参考对当前移植的帮助

[补丁索引](https://unixnu.com/zh/xnu/patch-reference)可用作按启动阶段核对的清单，
不能把补丁名称或配置项当成旧二进制已经包含实现的证据。

| 补丁 | 与当前问题的关系 |
| --- | --- |
| `native-4k-signature-hash-cache` | 直接对应 Run 36 的 `F_ADDFILESIGS_RETURN` / EBADEXEC；验证原始 16K 块后派生只读 4K 哈希，本次已链接 |
| `native-arm-pan` | 对应之前 copyin/copyinstr 的 PAN 异常，本次最终内核已含原生切换，不套旧 SPAN 二进制补丁 |
| `native-4k-user-abi` | 同步用户 map、commpage 和 shared region 的 4K 视图；属于签名之后的映射检查重点 |
| `native-trust-cache-runtime` 与安全初始化预链接补丁 | Run 37 已启用并链接 runtime/static cache 初始化；实际 AMFI/CoreTrust 加载仍需实机验证 |
| `offline-owner-systemos-mount` 等 owner-root 补丁 | 可参考挂载和缓存载体设计，必须对照当前真实卷布局，不能盲开全部选项 |
| `sheng-platform-power` | 不是 SM8850 通用电源适配，不直接移植到 fairlady |

## 首轮预链接边界与后续更新

Run 37/38 曾生成 Apple 驱动预链接实验镜像，但预链接报告明确为
`instruction_relocation_complete=false`、`abi_qualified=false`、
`register_dataflow_qualified=false`、`loadable=false`，因此已撤回，不能继续实机检查。
普通打包入口会拒绝同类报告。之后的受控 bring-up 使用独立源码构建、显式
`--allow-unqualified-prelink` 和逐轮实机取证，并未把报告改为已合格。
Run 53 已实际运行至原始 launchd 初始化，Run 54 的新照片进一步显示 mount 子进程退出 66；
不能把 Run 37/38 的失败直接套到新镜像，也不能据后续实测宣称预链接全面合格。
源码 Mach-O 构建成功与预链接资格仍是独立门槛；历史审计见
[Run 37 回归记录](run37-regression.md)。
用户空间 iOS 16.7.16 与 XNU/APFS 的 iPadOS 17.7 来源不同，不能宣称 ABI 完全一致。

不得对新内核运行固定旧绝对地址的 `patch-fairlady-kernel.py`，也不能从 `.bak` 恢复旧指令。
后续验收应依次覆盖原始签名注册、cache 分片、真实 4K 缺页、shared-region map 和 PID 1。

Run 36 boot 与默认 Run 29 release 未被替换，也没有读写任何设备分区；全屏无标日志策略不变。
