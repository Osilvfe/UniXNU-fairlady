# Run 51：纠正信任缓存输入，而非绕过 EPERM

**实机已推进，但此历史镜像含 `native-ufs-probe=12` 主动诊断 panic；继续启动请用 Run 52。**

## Run 50 实机证据

默认缓存目录打开成功，联合根准备为 mount=0、union=1、dyld=8。
首个缓存错误为 `fcntl(F_ADDFILESIGS_RETURN=97)` 返回 EPERM=1。
原生 16K signing-block 预检计数为零，不能声称缓存通过了签名校验，
也不能把错误描述成 shared-region syscall 536 的拒绝。

审计从 Run 50 FAT 真正取出的 `kernel.macho.trustcache`，SHA256
`1aeee87eee757139b1072a2e5a712afa369e0631f8792e650821e7fefc8e7f9f`：

1. 手工创建的单条 launchd 模块；
2. iPadOS 17.7.11 / 21H461 的 static 模块，2478 条；
3. 同一 iPadOS 的 System 模块，76 条。

但实际磁盘是 iPhone X iOS 16.7.16 / 20H392。当前主 cache 的 SHA256 为
`76874e8375252ee643011ff8063f0cce12355f05cf5f9897a34e5679667a65aa`，
CodeDirectory SHA256 截断为 `2e6af99c2bbd9042f6b658b58739b6265cb3c46d`，页移位 14。
它不在旧包中，却在对应 20H392 的原始 SystemTrustCache 内。
实际 dyld 的 CDHash `684d847c40e6e873eeaec693011d4d997a869d2a` 也不在旧包中。

launchd CDHash `b65c36c9f5b287a6a8f5ca83d9427fb55ef04f4e` 虽在手工模块中，
其后四字节为 `02 00 00 00`，官方原始条目为 `02 00 02 00`：旧做法丢失了约束信息。
修复完整原始输入比继续新增权限/签名返回值绕过更合适。

这是确定的输入错配；EPERM 是否仅由它导致，仍以新镜像实机结果为准。

## 原始输入与打包约束

通过 Apple IPSW 的 HTTP range 请求获取 BuildManifest.plist，确认 build=20H392、
version=16.7.16、Erase identity=d22ap；本地两个 IM4P 的 SHA384 均匹配其 Manifest Digest。

`scripts/build-fairlady-system-trust.py` 提取但不修改原始模块：

- static：2760 条，SHA256 `b7ab28e0009900326ae685a88748008a9653e6bcbd70674135dac4eb5231ad64`；
- System：61 条，SHA256 `8aae4c42fd70770d0d211c080982b3ef9ae5cf2cf98f918fd116fadb095b3f6a`。

新 bundle 只有这两个模块，static 在前，67764 字节，SHA256
`eb1475f643f45a974ebd40596f6e2b1cdf40205d2ca3c6094d774886099399c3`。
没有添加自有代码条目、改写 hash、约束字节或模块 UUID。借用上游原始模块组包方式，
不把 boot-time 外部 TC 注入宣称为 Apple personalized secure boot。

实际 `kern_trustcache.o` 的预处理结果含 `TRUST_CACHE_INCLUDE_INTERNAL_CODE=1`，
未启用 second-static；因此第一个模块由现有 XNU 加载为 Static，第二个按既有 DEVELOPMENT
Engineering 路径加载，没有为此修改内核策略。这与上游双原始模块使用方式一致。

构建时匹配了实际 launchd、dyld 和 41 个可直接提取的 cache 文件 CodeDirectory，共 43 个文件；
其中 42 个文件的 CDHash 不在旧 bundle 中。7z 不支持的三个压缩 cache 文件
`.28.dyldlinkedit`、`.42.dyldlinkedit`、`.symbols` 没有假称已完成这项逐文件审计，
完整原始 System 模块仍保持不变。

`scripts/build-run40-source-prelink.py --trust-cache ...` 在写入前和读回后检查原始模块的
结构、顺序和固定 SHA256。以后必须显式选择 `--trust-cache` 或
`--preserve-baseline-trust-cache`；后者只用于复现历史已知错配，避免默认静默继承旧包。

## 本次只改一个变量

保留 Run 50 的源码内核与预链接输入，不重新编译，不增加源码/二进制绕过。
独立解压 Android v4/gzip、提取全部 FAT 文件并逐项比较，Run 51 相对 Run 50
只有 `EFI/UniXNU/Payloads/kernel.macho.trustcache` 的文件内容不同：

- 内核 SHA256 仍为 `24fbc76ee8eebcef7bf7f69d1567590d286564cb3e653d5c91961d2507879d5b`；
- Shim、UEFI FD、DTB、boot signature、启动参数和其他 FAT 文件不变；
- 固定 180 MiB FAT32 通过检查，独立提取内核与输入逐字节一致；
- 五项 prelink 资格仍为 false，新镜像 `hardware_tested=false`。

信任模块的格式、顺序、元数据变更拒绝、外国模块拒绝、签名 CDHash 解析与打包参数
防回归测试通过；既有 8 项配置与 12 项内核特征测试通过。

复现打包（先按脚本帮助生成并审核原始 trust bundle）：

```sh
export PATH="$PWD/out/user-tools/mtools/usr/bin:$PATH"
python scripts/build-run40-source-prelink.py \
  --baseline ../UniXNU-fairlady-run36-boot.img \
  --kernel out/run50-prelink/kernel.prelinked.macho \
  --prelink-report out/run50-prelink/kernel.prelinked.json \
  --pmgr-report out/run50-build/fairlady/tree/build/sheng-platform-power/build-report.json \
  --trust-cache out/run51-analysis/20H392-original-system.bundle \
  --output ../UniXNU-fairlady-run51-original-system-trust-boot.img \
  --output-fat out/run51-image/payload.fat --report out/run51-image/boot.json \
  --allow-unqualified-prelink --allow-ufs-probe-panic --append-kernel-arg sheng-pmgr=2 \
  --append-kernel-arg native-ufs-diagnostics=1 --append-kernel-arg native-ufs-probe=12
```

## 产物与实测

```text
UniXNU-fairlady-run51-original-system-trust-boot.img
80654336 bytes
SHA256 913804ae37bee3318ed809b75140175030e766b1683481c8ea1045a7fb187296
```

只临时启动，不写分区：

```sh
fastboot boot UniXNU-fairlady-run51-original-system-trust-boot.img
```

由于内核字节未变，诊断标题仍是 `RUN50 CACHE`，这是有意隔离 trust 输入，非启动错镜像。
请保留 `FIRST CACHE ERROR`、`16K blocks/ready` 和新的 panic 内容。
如果完整验签开始，日志可能在读取缓存期间安静较久，不凭静止画面声称启动成功或死锁。

## 实机结果

照片 `2026-10-26-16-45-01-450.jpg` 确认：

- 主 cache 的 fcntl 97 成功，随后 mmap 返回 `0x100c87000`；
- `.01` 子 cache 打开为 fd 2，读取 `0x4000` 字节成功；
- `16K blocks=0x597`（1431），ready=1；这是一个 blob 已准备完成，不是全部 cache 验签完成；
- UFS reads=0x214（532）、failures=0；没有 `FIRST CACHE ERROR`；
- 最近阶段没有再出现 `exec MAC owner-init override`。

本次 panic 文本是 `NATIVE_UFS media report`，位置 `NativeUfs.cpp:1874`。
源码表明这是 `native-ufs-probe=12` 启动的诊断线程主动调用 panic，而非新的存储故障或
dyld 失败。该线程等待 IOMedia 数量达到 4（最多等 20 秒），再睡眠 500ms 输出报告并停止。
过去更早的签名拒绝先发生，掩盖了这个沿用参数的副作用；这次验签推进后被它截断。
Run 52 只去掉该参数，保留根启动和其他字节。
