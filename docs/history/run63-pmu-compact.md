# Run 63：整数 PMU 匹配与单屏 panic

## 实机证据与修复范围

Run 62 最新照片 `2026-10-27-14-36-48-733.jpg` 表明 watchdog 服务/open 已通过，
但 `check=0`，原程序停在 PMU discovery 的 `0x10000b82c`。
原始照片、地址归一及旧测试覆盖缺口见 [Run 62 勘误](run62-watchdog-compat.md)。

重新解码原始 20H392 watchdogd 的 Mach-O `LC_DYLD_CHAINED_FIXUPS`，
确认 `IOPropertyMatch` 的唯一键为 `IOPMUPrimary`，value 是
`_OBJC_CLASS_$_NSConstantIntegerNumber`，ObjC 编码 `i`、数值 `1`。
Run 62 发布的布尔值不满足 XNU IOPropertyMatch 的类型敏感比较。

`NativeWatchdogCompat::start()` 改用三参数 `setProperty("IOPMUPrimary", 1ULL, 32)`，
发布 OSNumber(1)，不再发布 OSBoolean(true)。没有修改原始 watchdogd、launchd，
也没有扩大匹配别名或伪造硬件 watchdog/PMU 能力。管理员、type=1、selector 0
返回监控关闭、仅 RAM 的 boot stage 记录及其余操作拒绝的边界保持不变。

## 屏幕精简

用户要求关键信息不要超出屏幕。本轮保留字号、全屏、无 logo、自上而下覆盖、panic 冻结：

- 原始 panic message 与 caller 优先，异常长文本设行数预算，明确提示缩短。
- 保留退出进程、UX 信号、首次目标断点 PC/LR、最多六个 FP 返回地址。
- 删除重复 critical/exit hook、SP/FP 和通用寄存器、失败的字符串 copy 噪声。
- 删除已越过的 keybag ephemeral 成功行、旧 dyld/cache 探测计数和重复阶段历史。
- keybag 的已记录重启请求仍按需展示，RAM Data 与内存各压缩为两行，UFS 仅在失败时显示。
- 屏幕不再打印的数据仍保留在原有有界 RAM observer 中；没有撤销异常策略、屏蔽 panic 或自动重启。

真实 renderer 主机测试重放 Run 62 的现场，逐像素解码 framebuffer：
1216×2640 和 960×1920 两种 geometry 的主体均为 **22 行**（含顶部保留行），
分别小于可用 62/45 行；底部只保留冻结提示。
该预览是主机合成重放，不是 Run 63 实机成功证据。
超长 message 测试确认保留首错和当前状态、不会覆盖标题或循环刷屏。

## 测试边界

`scripts/test-fairlady-watchdog-compat.py` 现在核验原程序字典的类绑定、整数编码和数值，
不再只检查 key。原始指令的外部 IOKit/CF 接口仍是主机替身，但 PMU 返回值按类型匹配：
OSNumber(1) 路径到达监控关闭、`IOPMUBootStage=0xff`、exit(0)；
缺失属性、旧布尔值 true、错误整数 0 均保留原生 BRK `0x10000b82c`。
另外从实际 XNU 提取并编译执行 OSNumber/OSBoolean 的相等比较方法，确认两种类型双向不等。
真实驱动源码的主机测试检查实际调用的是整数重载及 value=1/bits=32。

这不等于实机已经越过该断点。仍需用户临时启动后核对 `/ RUN63` 及下一处错误。
所有五项预链接资格继续为 false；不宣称进入 UI、修好全部服务或具备硬件密钥保护。

## 构建与验证

独立现场为 `out/run63-{build,prelink,image,analysis}`。
Linux bootstrap 的 LLVM 源码下载遇到 TLS 中断，复用了 Run 62 中已核对固定 commit
的 `.cache/linux` 依赖源码，没有回退内核或使用旧链接产物。
新树重新构建 owner archive，沿用现有 owner key，不上传私钥。

构建环境及步骤沿用 [Run 62](run62-watchdog-compat.md)。新树入口：

```sh
export UNIXNU_DEVICE="$PWD"
export UNIXNU_TOOLCHAIN="$PWD/out/linux-toolchain"
export XNU_PMGR_REFERENCE="$PWD/out/run41-prelink/kernel.prelinked.macho"
export XNU_PMGR_ORIGINAL="$PWD/out/ipsw/21H461/kernelcache.decompressed"
export PATH="$HOME/.local/bin:$PATH"
python out/linux-controller/unixnu kernel -D "$PWD" --out out/run63-build -j 8
```

构建、预链接、独立容器回读与镜像身份报告保存在 `out/run63-analysis/`；
源码变更与清单保存在 `patches/run63/`。完整 owner archive 初次创建仍需 Run 62 的显式命令。
只使用 Run 36 的正确 Shim/UEFI FD/DTB/signature，原始 20H392 trust、512 MiB owned
window 和既有 RAM Data 种子保持不变。不 flash、不写设备分区，旧镜像继续保留。

最终源码构建和重复构建均成功；18 条回归命令（含编译）全部通过，包含 ASan/UBSan
renderer/client、真实 XNU panic wrapper、配置/ADT/签名/trust、PMU 类型和 owner manifest。
独立从 boot.img 回读，确认相对 Run 62 仅 FAT 中的 `kernel.macho` 改变；
FAT32 的 `fsck.fat -n` 和 RAM APFS 的 `apfsck` 均返回 0。
固定 SHA256 的 RELEASE DarwinBoot ARM64 parser 接受 512 MiB ADT/RAMDisk 占位，
拒绝三个非法 owned window。这不是已观察到的实机分配结果。

构建树中的设备组件是符号链接，不能当作单轮冻结源码；本轮归档了实际源码/测试，
生产源码增量经 Run 62 清单哈希校验后生成。归档不包含 owner key，亦未提交或上传。

## 产物与临时启动

```text
source kernel SHA256
9ec601b6e09687eebcb32c57889b331f2303dccf0d1334805c10353492360166

prelinked kernel SHA256
66c8fb07e02dc018f6379fd71198488d72916a49f82fe18ab27c001bf0b65099

UniXNU-fairlady-run63-pmu-compact-boot.img
75,046,912 bytes
SHA256 a4e17e5349804ba5efe43bced623055cbff8e9f786b299b0f008a148caffbb33
```

在父目录 UEFI 下手动临时启动：

```sh
fastboot boot UniXNU-fairlady-run63-pmu-compact-boot.img
```

下一张照片先核对 `/ RUN63`，再看原始 MESSAGE、进程名、PC/FP、`WD check`、
`PMU stage/writes` 和 RAM Data。若仍是 PMU 断点，应继续查实际 IORegistry 匹配，
不能再次凭主机 exit(0) 判定成功。若换成其他服务，保留新首错而非恢复旧调试刷屏。
