# Run 37：源码化签名与 SystemOS 回归镜像

## 状态

**Run 37/38 已撤回，禁止继续实机启动。** 容器、内核符号、payload 解包和 host 回归检查
均不能覆盖预链接器自己明确标出的加载缺口。实际 `kernel.prelinked.json` 为：

```text
instruction_relocation_complete=false
abi_qualified=false
register_dataflow_qualified=false
loadable=false
runtime_qualified=false
```

此前只强调 `runtime_qualified=false`，遗漏了更基础的 `loadable=false`，判断错误。当前构建入口已经
改为只要上述任一静态资格不是 `true` 就失败，不再输出可供实机启动的候选。以下内容仅作为历史构建记录。

```text
镜像      UniXNU-fairlady-run37-boot.img
大小      10,928,128 字节
SHA256    2a260786f9e245522d043a533e320083c6550197c02f70e261e6cfd16c248865
payload   188,743,680 字节
SHA256    7bfe58081d641b54731244e7376bf5950f123bb3f30dd74a97eefba1daa043d2
内核      50,835,456 字节
SHA256    2e04ec4eb36caf1434a1a2e4e18f91543b95447f19a9ee3741fc6484a96e3398
```

启动参数包含 `native-ufs-root=1 fairlady-regression=37`。从工作区根目录临时启动：

```sh
fastboot boot UniXNU-fairlady-run37-boot.img
```

本轮没有刷写分区、提交代码或替换 canonical 内核、Run 36 镜像和默认 Run 29 release。

## 本轮目标与实现

Run 36 已完成共享缓存打开和 16 KiB 首部读取，但在
`fcntl(F_ADDFILESIGS_RETURN)` 返回 `0x55`（`EBADEXEC`）。本轮不再修改旧预链接内核的
绝对地址，而是重建源码 XNU，并只在回归模式下接入以下路径：

- 原生 PAN 的 `copyin`、`copyout`、`copyinstr`，不恢复旧 SPAN 文本补丁。
- upstream native 4K signature hash cache：保留原始 16 KiB 签名验证，再派生 4K 哈希。
- 源码 trust-cache runtime 与静态 trust cache 加载初始化。
- SystemOS 只读挂载探测及 `DYLD_SHARED_CACHE_DIR` 注入。
- PID 1 的签名返回值、4K 块计数和 exec errno 日志。
- root、MAC、Code Signing 的回归模式兼容路径，仅在 DEVELOPMENT/DEBUG 且
  `fairlady-regression=37` 时启用。
- NativeUfs 回归发布路径；没有专用 `unixnu` 分区时拒绝访问 Android `userdata`。

源码补丁位于 `patches/run37/`：

| 文件 | 作用 |
| --- | --- |
| `xnu.patch` | SystemOS 挂载、环境注入、签名统计、回归门控和 root/MAC/CS 兼容 |
| `ArmCpu.patch` | GICv3 初始化阶段日志 |
| `ArmDTPlatform.patch` | 平台配置和 NVRAM proxy 日志 |
| `NativeUfs.patch` | SMMU 映射范围、回归发布路径和分区边界 |

预链接使用 `scripts/prelink-fairlady-regression.py`。没有调用固定绝对地址的
`scripts/patch-fairlady-kernel.py`，也没有保留 trust-cache 空指针绕过、
corecrypto 文本绕过、全局锁断言绕过或 Apple 标志替换。

## 预链接闭包与二进制例外

实验候选复制了 15 个原始 Apple 组件根，覆盖 APFS、AMFI、CoreTrust、corecrypto、
AppleImage4、IOStorageFamily、AppleARMPlatform、ApplePMGR 等。预链接报告同时明确：

- `instruction_relocation_complete=false`、`abi_qualified=false`、
  `register_dataflow_qualified=false`、`loadable=false`。
- `runtime_qualified=false`，也没有实机资格。
- `legacy_absolute_kernel_patcher_used=false`。
- `original_corecrypto_text_modified=false`。
- `trust_cache_null_dereference_bypass=false`。
- 只有 4 个无 Apple 源码模块的相对偏移兼容点，且都校验修改前原始字节。

| 组件 | 模块内偏移 | 原因 |
| --- | ---: | --- |
| `com.apple.security.AppleImage4` | `0xc620` | manifest presence |
| `com.apple.security.AppleImage4` | `0x160bc` | manifest comparison |
| `com.apple.driver.AppleMobileFileIntegrity` | `0x4b38` | non-Apple PMGR |
| `com.apple.driver.AppleMobileFileIntegrity` | `0xaf20` | development CS enforcement |

这些例外是闭源模块兼容点，不等于完成预链接或已在真机验证安全路径。出现未知原始字节、
可写模块或截断模块时脚本会拒绝，但这些局部拒绝条件不能弥补整体 `loadable=false`。

## 已完成的验证

最终 payload 已独立解包，`EFI/UniXNU/Payloads/kernel.macho` 的大小和 SHA256 与
实验 `kernel.prelinked.macho` 完全一致。这只证明打包忠实，不证明该内核可加载。主要 host 检查结果：

- `scripts/test-fairlady-regression.py -q`：15 项通过。
- `scripts/test-fairlady-kernel-features.py -q`：12 项通过。
- 最终 `kernel.macho` 的 native signature hash-cache 版本为 1，准备函数和统计变量均已链接。
- `_copyin`、`_copyout`、`_copyinstr` 均含 PAN 读取、清除和恢复指令。
- `_kernel_bootstrap_thread` 调用 `_trust_cache_runtime_init` 和 `_load_static_trust_cache`。
- NativeUfs host：`RootLayout`、`RootWindowRead`、`RootDiagnostics`、`RootPublication` 全部通过。
- `scripts/test-adt.py`：3 项通过。
- `scripts/test-upstream.py`：4 项通过。
- `scripts/test-bootimg.py`：9 项通过。
- controller 的 `scripts/test-kernel-source.py`：7 项通过。
- 两个仓库、controller 和实际 XNU 工作树的 `git diff --check` 通过。

本轮同时修正了 `RootWindowRead.cpp` 的 C++17 初始化列表类型推断错误，这只影响
host 测试编译，没有改动生产 UFS 驱动逻辑。

## 干净源码重建

除现有 `out/run37-build/` 外，本轮在全新目录 `out/run37-clean/` 从干净 XNU HEAD
重新执行了 bootstrap、corecrypto、libpthread、Arm 平台 archive 和最终内核链接，
构建退出码为 0。源码内核实测：

```text
out/run37-clean/fairlady/kernel/kernel.macho
18,250,624 字节
SHA256 f4f45ad60445e99ad420231c060b450ad186105f6b70525970782da23fecffb2
```

它与 Run 37 使用的源码内核不是逐字节相同，但大小一致，`__TEXT_EXEC`、
`__DATA_CONST`、`__KLD` 和 `__DATA` 段哈希完全一致。差异集中在 `__TEXT` 的编译时间、
工作目录路径和 UUID，以及 `__LINKEDIT` 元数据；没有发现功能代码段差异。
`kernel-features.json` 对干净内核也确认版本 1、准备函数和统计符号。

补丁序列也已独立核验：在干净 XNU commit `d8b80295118ef25ac3a784134bcf95cd8e88109f`
上依次应用 63 个既有 controller 补丁后，`patches/run37/xnu.patch` 可正常应用；
三个驱动补丁可在各自干净 HEAD 上应用。`xnu.patch` 依赖既有 `kern_exec.c` 挂载上下文，
不是脱离完整 patch series 的 standalone patch。

本轮没有重新预链接干净内核：工作区已不再保留原始
`kernelcache.release.ipad7.decompressed`，无法在不重新下载 IPSW 的情况下完成新的
原始缓存预链接。现有 Run 37 预链接报告仍绑定已知原始缓存 SHA256
`f18b4df865405f2a287b84977d7aca745e056d656d9fc9df1662970ce2969de7`。
因此干净重建证明了源码构建流程，但没有证明预链接逐字节可复现。

## 实机观察点

保留全屏原生日志且不显示 Apple 标志。启动后重点检查：

```text
[RUN37] source PAN + 16K signature; root ...
[RUN37] SystemOS cache visible ...
[RUN37] signature fd=... errno=... blocks=... pages=... blobs=...
[RUN37] exec /sbin/launchd errno=...
```

- `signature ... errno=0` 才表示 `F_ADDFILESIGS_RETURN` 注册成功。
- 之后仍需观察真实 4K 缺页、shared-region map 和 PID 1，不能只凭签名返回值判定成功。
- 若在挂载阶段 panic，应记录实际的 `[RUN37] SystemOS ... mount errno=`。
- 若出现 panic，保留完整屏幕照片、panic 字符串和最后几行日志，再定位源码路径。

## 安全与发布边界

回归模式会主动放宽 root、MAC 和 Code Signing 检查，**只用于受控启动诊断，不能用于生产**。
该模式只在 DEVELOPMENT/DEBUG 构建且显式传入 `fairlady-regression=37` 时生效。
当前没有证明原始签名注册、全部缓存分片、真实 4K 缺页、shared-region map 或 PID 1
已在设备上成功，也没有实机验证 UFS/SMMU 和显示没有回退。
