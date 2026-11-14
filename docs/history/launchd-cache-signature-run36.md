# Run 36：共享缓存签名页大小不兼容

## 实机证据

照片 `2026-10-25-19-02-30-297.jpg` 中，最后的缓存调用依次为：

| 调用 | 返回值 | 判断 |
| --- | --- | --- |
| cache open `/private/preboot/System/Library/…` | `0, C=0` | 目录打开成功；fd 0 合法 |
| cache openat `dyld_shared_cache_arm64` | `1, C=0` | 主缓存打开成功 |
| cache fstat | `0, C=0` | 成功 |
| cache pread | `0x4000, C=0` | 成功读取 16 KiB 首部 |
| cache signature | `0x55, C=1` | errno 85，EBADEXEC |

签名调用为 `fcntl(F_ADDFILESIGS_RETURN=97)`。本图尚未进入 cache mmap / shared-region map；
不是缓存路径不存在，也不是环境变量没有生效。前面的 `cache check` 返回 `0xc`（ENOMEM），
不是 EINVAL，更不是最后的签名错误。

这也证明 Run 36 的 Android v4 外层、gzip 内嵌 BootShim/UEFI/FAT、FAT Block I/O 和 XNU 交接均已
工作到足以读取 SystemOS 文件的阶段。`0x55/EBADEXEC` 不能归因于 USB、payload 路径或镜像拼接。

dyld 随后因没有可用缓存，不能解析 `/usr/lib/libSystem.B.dylib`，
以 namespace 6 / subcode 1 退出，触发 `initproc failed to start`。

## 原始缓存及实际机器码复现

从主机已有 `/tmp/systemos.apfs` 中仅提取主缓存，没有读取设备或修改镜像。
主缓存为 393,216 字节，签名在 `0x5c000`，签名保留区为 `0x4000` 字节。

- SuperBlob 长度 981 字节，主 CodeDirectory 长度 925 字节，版本 `0x20400`。
- 使用 SHA-256，单个哈希 32 字节，`pageSize=14`，即签名块大小 16 KiB。
- `codeLimit=376832`，23 个原始完整块的 SHA-256 均与 CodeDirectory 匹配。
- 主缓存 SHA-256：`76874e8375252ee643011ff8063f0cce12355f05cf5f9897a34e5679667a65aa`。
- CodeDirectory SHA-256：`2e6af99c2bbd9042f6b658b58739b6265cb3c46df732a479a17327b8a99ca20a`。

当前旧预链接内核中的 `_cs_validate_codedirectory` 位于 `0xfffffff007749a3c`。
`0xfffffff007749a78` 比较签名 shift 是否为 12，随后比较 `_PAGE_SHIFT_CONST`；
`0xfffffff007749a80` 在两者均不匹配时分支到 `0xfffffff007749b50`，
打印 unsupported code signature page shift，最终返回 85。
该内核没有 `_cs_native4k_prepare`、版本标记或对应统计符号。
同时核对并执行 `_arm_init` 在 `0xfffffff0079faedc` 开始的真实初始化片段：
它将 `_PAGE_SHIFT_CONST` 明确写为 12，而非仅从页表粒度猜测此软件常量。

`scripts/test-fairlady-cache-signature.py` 用 Unicorn 执行实际完整解析函数及其真实 `memchr`，
仅替代 printf 输出，不替代验证器；先检查该函数 556 字节的 SHA-256，拒绝未知构建。
9 项测试通过，包括真实启动页大小初始化和以下对照：

| 模拟中的内核页 shift | 内存中的签名 shift | 结构校验结果 |
| --- | --- | --- |
| 12 | 原始 14 | 85，明确进入 unsupported-page-shift 分支 |
| 14 | 原始 14 | 0 |
| 12 | 仅在测试副本中改为 12 | 0，但原来的哈希不匹配 4K 数据 |
| 12 / 14 | 测试副本中的 13 | 85 |

模拟中的 16K 对照不改变实际页表或内核文件。结构校验成功不等于页内容验签成功。
分别篡改第一个原始签名块的四个 4K 部分，均会破坏其原始 16K 哈希。
这不是缓存损坏的证据，也不是整套缓存、AMFI 信任或后续 mmap 已通过的证明。

可复现命令，从工作区根目录运行：

```sh
7z x -so /tmp/systemos.apfs System/Library/Caches/com.apple.dyld/dyld_shared_cache_arm64 \
  > /tmp/fairlady-dyld-cache-main
python UniXNU-fairlady/scripts/test-fairlady-cache-signature.py \
  --kernel UniXNU-fairlady/out/fairlady/kernel/kernel.prelinked.macho \
  --cache /tmp/fairlady-dyld-cache-main \
  --report UniXNU-fairlady/out/fairlady/logs/run36-cache-signature-audit.json -v
```

## 修复方向及本次更改

不能仅删掉页大小检查、改签名 shift，或让 fcntl 假装成功。
旧 `_cs_validate_hash` 仍按 16K 签名边界处理缺页，遇到 4K 偏移会失败或 panic；
fcntl 还必须真正注册 cs_blob，并返回签名覆盖范围。

上游 `native-4k-signature-hash-cache.patch` 提供完整路径：
先用原始 CodeDirectory 验证完整 16K 数据块，从同一已验证输入派生 4K 哈希，
将派生表设为只读后发布 cs_blob，缺页路径再使用派生哈希检查原生 4K 页。
不能在 VM 对象锁内临时做 vnode I/O 来拼接 16K 数据。

本次更改：

- `fairlady_defconfig` 增加 `CONFIG_XNU_NATIVE_CS_HASH_CACHE=y`，保留 `CONFIG_XNU_NATIVE_PAN=y`。
- `scripts/check-fairlady-kernel-features.py` 检查实际 ARM64 Mach-O 的定义符号、
  版本值 1、可执行准备函数和合法映射中的统计变量；允许统计变量位于零填充区。
- Actions 在 kernel 编译后、payload 打包前执行此检查；缺少实现就停止，不靠配置文本推断成功。
- 11 项产物检查测试、4 项上游/配置测试、9 项真实解析器/初始化测试通过。

连同 43 项挂载/机器码、15 项缓存探针、9 项 boot 容器及 3 项 ADT 回归，共 94 项测试通过。
两个仓库的 `git diff --check` 通过。

此产物检查只证明实现已链接，不证明完整签名路径或实机已运行。
对当前 Run 36 内核执行检查应当失败，这是预期结果：它没有包含该实现。

```sh
python UniXNU-fairlady/scripts/test-fairlady-kernel-features.py -v
python UniXNU-fairlady/scripts/check-fairlady-kernel-features.py /path/to/rebuilt/kernel.macho
```

## Linux 与 Actions 的实际条件

以下为工具链准备前的排查记录。随后已完成用户目录工具链和独立源码构建，
最终 Mach-O 已通过哈希缓存与 PAN 静态核验；未预链接 APFS 或实机验证。
最新命令、产物哈希及限制见 [Linux 源码构建](linux-source-build.md)。

最新 `UniXNU/docs/guide/requirements.md` 已支持 Linux，无需 macOS 才能编译 XNU。
需要带 XNU type builtins 的 Clang、指定版本 ld64、mig、iig 及 xcrun 等兼容工具。
普通系统 Clang 不能替代整套工具链。

本机运行 `python UniXNU/scripts/linux/setup-toolchain.py --check`，首先报告缺少 `tcsh`、`unifdef`；
默认 `/opt/unixnu-linux` 工具链和 `/usr/bin/xcrun` 也不存在。
可在普通主机终端按上游文档安装并检查：

```sh
cd /home/osilvfe/Documents/dev/UEFI/UniXNU
sudo python3 scripts/linux/setup-toolchain.py
python3 scripts/linux/setup-toolchain.py --check
```

本轮通过代理 `127.0.0.1:7897` 查询 GitHub Actions 仍得到 `socket: operation not permitted`。
当前会话策略自动拒绝 sandbox 提权，不会弹出待批准的网络/系统写入请求。
没有安装系统包、下载工具链、提交或推送代码，也没有触发远程 workflow。

此外，不能直接把原有 Actions 的 source-only 产物当成 Run 36 的替换品：

- 设备 wrapper 仍固定在 `upstream.rev=d9460ebbbf43dd7f21b0ef3f62e9437c35b2315c`，
  该固定基线没有新的 Linux 构建入口；同步主仓库并不自动升级此 wrapper。
- 当前 `board.toml` 使用 `source_only=true`，没有 Apple kernelcache 预链接配方；
  现有 archives 还不包含 NativeUfs 的构建配方。源码候选不等于带 APFS 的已验证启动内核。
- 正式重编译还需迁移/核对 fairlady 的构建基线、archive 和 prelink 配方，
  并保留 SM8850 UFS/SMMU、PAN、挂载及显示等已验证适配，不能对新布局套用旧绝对地址 patcher。

后续验收应依次覆盖完整原始签名注册、各 cache 分片、真实 4K 缺页校验、共享区域映射和 PID 1。
若推进到 shared-region map，再按实际 errno 检查预启动卷授权，不提前放宽卷策略。

## 保留边界

Run 36 这一轮未生成 Run 37 启动镜像，未改 canonical 内核、Run 36 boot 或默认 Run 29 release。
后续独立源码构建已完成，但不把成功链接当成实机签名路径已经通过。
全屏原生日志、无 Apple 标志及 Run 35 的旧构建 SPAN 兼容修正全部保留。
没有启动手机、刷写或读写设备分区，没有访问 Android `/dev/block/sda15`。
