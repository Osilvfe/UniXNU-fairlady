# Run 80：补齐真实 Sandbox 策略装载

## 已定位的缺项

[Run 79 实机](run79-xpc-reason.md#run-79-实机补记2026-10-28-1348)的原版连接失效文本为：

```text
failed at lookup with error 159 - Sandbox restriction
```

不是 Data 目录错误，也不是等待容器进程启动超时。
核对实际 Run 79 预链接：26 个组件中没有 `com.apple.security.sandbox`，
源码中也没有名为 Sandbox 的替代 MAC 策略。
这是早期最小预链接集进入完整用户态后没有补齐的依赖，前轮身份/initial-var 修正不能解决它。

原版 20H392 launchd 在 `0x100019404` 调用 `sandbox_check_by_audit_token`，
只将零返回当作允许；mach-lookup 检查失败在 `0x10002e36c` 分支生成 159。
同版 libsystem_sandbox 的检查通过 `Sandbox` policy syscall 2，接口失败返回 -1。
当前 XNU `__mac_syscall` 找不到对应策略会返回 `ENOPOLICY=103`。
因此没有策略并不意味着原版 launchd 自动按“不受限制”处理，而会阻止服务查找。

159 是实机原始文本；103 是根据准确构建输入和原代码核对的缺策略路径，
不是本机另行抓到的 syscall 返回值。此区分保留，不能把推导写成实机抓包。

## 本轮修复

### 真实策略，不是全局放行

`patches/run80/build-image.py` 在准确 Run 79 预链接命令上增加
`--root com.apple.security.sandbox`，依赖解析另带入 `com.apple.kext.AppleMatch`。
两者均来自当前 XNU 配套的原始 21H461 kernelcache，不是自制的同名成功应答器。
其余 26 组件与原 AMFI early initializer 保留。

Sandbox 本身的实现仍是 Apple 原闭源组件；本轮没有声称将它改写成开源实现。
修复的是实际预链接选择与安全初始化完整性，符合当前源码内核加原始预链接组件的架构。
其 `AppleSecurityExtension=true`、`OSBundleRequired=Root` 元数据保留，
由原 `KLDBootstrap::loadSecurityExtensions` 在 MAC lockdown 前加载，
原 kmod start callback 调用真实源码内核的 `mac_policy_register`。
不新增手动 Sandbox initializer，不改变 policy syscall、权限返回或 profile 结果。

本轮也检查了 Pong 的源代码替代策略；它会允许所有查询并让 profile 应用空成功，
不符合这里保留真实策略的方向，因此不合入其 minisandbox/miniamfi 实现。
没有关闭签名、根盘验证、真实权限错误、launchd/watchdogd、异常或 jetsam。

### 源码注册校验

`patches/run80/zzzm-fairlady-require-sandbox.patch` 在 `mac_policy_initmach` 的真实加载函数返回后、
`mac_late=1` 前确认：存在名为 `Sandbox` 的策略、具有 REGISTERED 标志和实际 syscall hook。
若装载失败，直接以 `NativePrelink: required Sandbox policy not registered` panic，
不再让缺少必需安全策略的构建静默进入服务重启循环。
这是必需组件不变式，不是用 panic 显示可选探针结果；检查不替代注册或初始化。

`XNU_FAIRLADY_REQUIRE_SANDBOX` 默认关闭，本轮 `mac_base.o` 的实际命令显式设为 1。
独立源码在 `out/run80-build/fairlady/xnu-source/security/mac_base.c`；
只有这份源码重编，旧构建树不被覆盖。以后重建必须同时保留 Sandbox root 和该源码开关。
正常面板继续单屏，移除重复 `why end`/pending 行，保留 Run 79 原始原因采集。

## 构建与验证

只重编 MAC 基础文件和控制台，复用准确 Run 78 initial-var 对象、Run 74 SVC 对象、
Run 78 显示 archive 和其他链接输入。链接前后核对复用输入哈希，再完整链接/预链接/打包。

```sh
python scripts/test-fairlady-sandbox-policy.py --source out/run80-build/fairlady/xnu-source/security/mac_base.c
python patches/run80/build-source.py
python patches/run80/build-image.py
python patches/run80/verify-container.py
python patches/run80/verify-sandbox.py
```

源码应先从保留的 Run 69 `security/mac_base.c` 复制到上述独立路径，再应用本轮源码 patch。
命令依赖现场工具链、前轮编译记录与对象；不承诺无输入的全新 checkout 一键重建。
源码/预链接候选拒绝覆盖旧输出；不要在已发布产物上直接重复构建。

通过的检查：

- 实际 MAC-init 函数三种开关的 ASan/UBSan：原加载顺序、准确名称、注册标志、syscall hook、
  缺失失败、遍历空槽和末槽；源码 patch 反向检查。
- 十项实际控制台回归，含活动帧/UUID/指针界限、panic 布局、首错冻结与显示交接。
- 最终 28 组件、61,248 bindings；原 Sandbox callback、policy-conf、syscall 指针与
  `_mac_policy_register` 的实际重绑定和 Root security 元数据。
- 新增两组件的整个 `__TEXT_EXEC` 与原版逐字节相同：Sandbox 176,924 字节，AppleMatch 7,940 字节。
  没有修改原指令以强行返回允许。
- 源内核与最终预链接的 MMU 关闭物理入口对齐执行；预链接 117,358,592 字节，低于 128 MiB loader 上限。
- 独立 Android/FAT 解包回读：相对 Run 79 仅 kernel 改变；正确 Run 36 Shim/UEFI/DTB/signature、
  iPhone10,3/D22 ADT、启动参数、原始 20H392 trust、32 MiB 初始 Data 种子不变。

报告在 `out/run80-analysis/`。这些主机验证不等于 Sandbox 已在实机注册或策略 ABI 已全面兼容。
预链接资格仍保持 false，XNU/组件为 21H461、用户态为 20H392 的版本边界仍须实测。
原策略可能揭示新的真实权限或 ABI 错误，不能通过改返回值掩盖。
RAM 仍为真实 512 MiB，Data 仍无 SEP/密码加密、重启丢失，不写手机分区。

## 产物与下一次观察

```text
UniXNU-fairlady-run80-sandbox-policy-boot.img
76,877,824 bytes
SHA256 a5f0bde12932f32f635ecd4a3bb33f21814f35157a9e3e7723a7ad35ec2a63f9
source kernel 00780fb2b37546b12d79debcc978f40368774ca7b97d308636513decd2c9cb37
prelinked     dcff70d13840cf992da036d2659b047a9ca3fec59271263aac7b9fdc5300f5f1
```

在父目录临时启动，禁止 flash：

```sh
fastboot boot UniXNU-fairlady-run80-sandbox-policy-boot.img
```

约 30 秒拍完整面板；若有新 panic，优先拍 panic。
本轮实际补齐必需组件，但**尚未实测，不宣称错误 159/51 或 UI 已修复**。
即使 cancel=0 或 peer 非零，也须另行验证容器请求完成、主 CADisplay 与首帧。

## Run 80 实机补记（2026-10-28 14:43–14:44）

照片依次为 `2026-10-28-14-43-08-133.jpg`、`14-43-54-005.jpg`、`14-44-46-268.jpg`。
已进入用户态，必需 Sandbox 注册校验没有触发；此路径意味着策略已注册且具有 syscall hook。

- BB PID 56 实际打开显示服务，`open=3/3 rc=0`；之后有 MobileGest 打开者，共 4/4。
- 原连接快照变为 `state=5 cancel=0`，send port 非零；原 MCM 错误观察在 4096 次 SVC 内未捕获旧错误，
  `m=0 r=0`。BB 到最后照片仍 X=0/E=0。它们支持越过旧停止点，但不是所有容器请求成功的证明。
- SpringBoard 首错已转到 MobileKeyBag `_MKBEventsRegister.cold.2+0x2c`，
  PC `0x1e108a8c0` 扣除 slide `0x32c84000` 为 `0x1ae4068c0`。
  返回帧 `0x1e107a608` 对应 `_MKBEventsRegister+0x180`，准确指向 AppleKeyStore 匹配返回空的分支。
  **不是此前 FrontBoardServices 的 main CADisplay 断点**，也不能据此证明后者已完全可用。
- 最终真实 panic 为 watchdogd[171] SIGTRAP。首个 watchdogd 原生 IOServiceOpen 失败断点可归一到
  `0x10000b220`；同时 `WD svc=1 open=0 check=0 close=0 reject=0`，尚未进入兼容服务的 factory。
  新 Sandbox 与既有 native 服务的授权接线需补齐，不能关闭 watchdogd 或吞掉 panic。
- 显示已出现实际 externalMethod 调用，最后 selector 5/74 的返回为 `0xe00002c2=BadArgument`、phase=4；
  没有复制/首帧或 vsync 证据。不能将这些参数错误直接当作 Sandbox 拒绝，也不强改成功。

最后 free=702 pages、available=13775 接近 critical=13106，但此次退出原因明确为 SIGNAL 5，
不是已证实的 jetsam。本轮不伪增 RAM、不关 jetsam。下一步见 [Run 81](run81-native-services.md)。
