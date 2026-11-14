# Run 50：上游原生只读联合根

## 证据与边界

Run 49 实机仍为 `no dyld cache`，完整 16K hash 预检和 carrier 调用均为零。
最后八条 syscall 已被普通库探测覆盖，未定位最早的缓存失败。
本版不把最终 dyld 文本当作缓存的具体 errno，也不声称根因已经实机确认。

从本机实际 OS 卷提取 `/usr/lib/dyld`，SHA256 为
`5806834564fe6462ae981d0915d612b1eb2f6f168822b5d278bee56254933757`。
它与上游检查点的 dyld 不是相同输入；本机 launchd UUID
`5C15DB07-B3BC-3DF3-B62F-3E498B993B8E` 与照片一致，平台为 iOS。

`scripts/test-fairlady-dyld-discovery.py` 执行该 dyld 的原始 ARM64 Security 与
CacheFinder 指令，AMFI flags、internal-install、libc 原语和 open 为合成委托：

- iOS platform 2、AMFI flags 0 不会清理 `DYLD_SHARED_CACHE_DIR`。
- prune 的平台位掩码 `0x442` 含 1、6、10，不含 2；不能据此放宽 iOS 的 AMFI policy。
- 有环境变量时选择 `/private/preboot/System/Library/Caches/com.apple.dyld`；
  无环境变量时选择 `/System/Library/Caches/com.apple.dyld/`。
- no-ignition flag 8 跳过 ignition；CacheFinder 接受成功返回的 fd 0。

这些测试排除了特定控制流猜测，不代表已观测实机 AMFI flags、环境或目录返回值。

## 源码变更

复用上游 `offline-owner-systemos-mount.patch` 的
`CONFIG_XNU_OWNER_UNION_SYSTEMOS=y`，同时关闭 `CONFIG_XNU_OWNER_CACHE_CARRIER`。
已授权的 SystemOS 以 `MNT_RDONLY | MNT_UNION` 挂到 `/`，通过原生路径暴露默认缓存目录，
不再注入 `DYLD_SHARED_CACHE_DIR`，也不再使用跨 mount carrier 例外。

原有保护保留：OS 与 SystemOS 的 owner 授权、真实 dev_t、APFS 类型、只读状态、原 OS
再次授权，以及 `vnode_mountedhere(original_os_root) == cache_mount` 和
`rootvnode == mounted_root` 的联合根图检查。不修改 AMFI dyld 环境权限或 cache 签名结果。
Run 47 的受约束 PID 1 launchd exec policy 保持不变，没有扩大适用范围。

`patches/run50/zzze-cache-discovery-state.patch` 仅增加源码观察状态：

- `DISCOVERY`：最近一次含 `com.apple.dyld` 路径的 open 返回，不受后续普通路径覆盖。
- `FIRST CACHE ERROR`：首个被观察到的 cache read/pread/mmap、fcntl 97 或 map 536 错误；
  不把正常探测的 ENOENT 或初始 shared-region-check 的 ENOMEM 当成该错误。
- `RUN50 CACHE` 显示 mount status、native union 和已发布的 dyld flags。
  这些 flags 是内核发布记录，不冒充实机用户态读取值。
- 环形区仍保留八条、屏幕回放最后六条，为固定状态留空间；正常运行只写内存，不逐条刷屏。

## 验证

在独立 `out/run50-build` 从干净 XNU feed 重编译，未复用旧 object。
实际 compile records 确认为 union=1、carrier=0、init exec policy=1、cache trace=1。

- 源码挂载 C/ASan/UBSan：union/nonunion、只读 payload、设备/根图绑定、限定 PID/name，
  以及授权、卷缺失、copyout、mount、lookup、非只读、错设备、错类型和根重检失败。
- 真实 syscall observer C/ASan/UBSan：fd 0、openat、64 位返回值、carry/errno、首错保留、
  目录记录保留、关闭/边界和不修改参数。
- framebuffer、panic entry 测试通过，1216×2640 长路径及长 panic 场景未裁切。
- 8 项配置测试、12 项内核特征测试通过；源码与预链接均保留原生 4K hash 实现。
- 15 个原组件、30,259 个 bindings，原组件 executable bytes 未改；五项 prelink 资格仍为 false。
- FAT32 检查通过；独立提取的 kernel 与预链接输入一致。独立解析 Android v4/gzip，确认
  Run 36 Shim、UEFI FD、DTB、boot signature 和除 kernel-size 字段外的 header 未变。
- 其他 FAT 文件与启动参数和 Run 49 一致。没有运行旧绝对偏移 kernel patcher。

构建控制器仍为保留本机修改的 `out/linux-controller`；本次 fetch 确认上游
`origin/main=ae68700`。联合根实现已存在于当前控制器，不混入其他未验证功能。
控制器的晚应用补丁逆序列表增加 Run 50 补丁，其余沿用 Run 49 构建流程。

```text
source kernel SHA256
3594b90b52a517e598bf0b5e81af2dfe477985b53e28460cd74b9d2141857dfe

prelinked kernel SHA256
24fbc76ee8eebcef7bf7f69d1567590d286564cb3e653d5c91961d2507879d5b

UniXNU-fairlady-run50-source-union-root-boot.img
80592896 bytes
SHA256 5e72982ed7f9d12617b2bb18e001c2659d2f3b89fa76dc5f60c53456555b2983
```

## 实机回归

镜像是未实机验证的实验候选，`hardware_tested=false`；不预设 cache、launchd main 或 UI 成功。
保留 Run 36 与 Run 42–49 文件，只临时启动，不写分区：

```sh
fastboot boot UniXNU-fairlady-run50-source-union-root-boot.img
```

请拍下最后一屏，尤其 `RUN50 CACHE`、`mount/union/dyld`、`DISCOVERY`、
`FIRST CACHE ERROR`、`16K blocks/ready` 与 `CACHE CALLS`。
成功的联合根准备应为 mount=0、union=1、dyld=8；这只能证明准备阶段，不能代替缓存验签/映射证据。
若先停在 SystemOS mount 错误，应保留该真实拒绝，不放宽保护去隐藏它。

## 实机结果与新的确定性输入错误

照片 `2026-10-26-16-01-42-399.jpg` 确认 mount=0、union=1、dyld=8，默认缓存目录
open 成功。UFS reads 为 `0x149`、failures=0，PID 1 syscall 总数仍为 `0x39`。
`FIRST CACHE ERROR sc=92 fd=1 cmd=97 C=1 ret=1` 是签名注册返回 EPERM，
完整 16K hash 预检仍为零；本次不能误认成旧 0x55/EBADEXEC 或 shared-region 536 的拒绝。

随后审计实际 FAT trustcache，发现 Run 36 沿用的副文件不是磁盘 iOS 16.7.16 的原始模块：
它包含手工 launchd 单项模块，以及上游 iPadOS 17.7.11 的 static/System 模块。
当前主缓存的 CDHash 不在旧包中，却存在于官方 20H392 SystemTrustCache。
此外，手工 launchd 条目没有保留原始约束字节。Run 51 只纠正这个输入，不扩大源码绕过。
详见 [Run 51](run51-original-system-trust.md)。
