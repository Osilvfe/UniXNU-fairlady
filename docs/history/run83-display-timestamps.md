# Run 83：保留原 SwapEnd 的七个时间戳

## 依据与修复

Run 82 后一张实机照片证实：2560 次 selector 5 请求全部被本轮受限转换拒绝，
首个未知字段为 offset 0。前一张的零调用计数只是较早时刻，不能继续当作当前停点。
没有捕获 BB/SB 退出或 panic，仍无首帧。详细数值见 [Run 82 补记](run82-display-wire.md#run-82-实机补记2026-10-28-1634)。

本轮只扩展 `drivers/Display/Ios16DisplayWire.h` 的已审计子集：

- 20H392 `_iomfb_SwapSetTimestamps` 将 type 1—7 写入请求 `[0,0x38)` 的七个 64 位槽。
  原 `_kern_ingest_timestamp` 已按连接属性，将非零 absolute time 转成 continuous time，
  或直接保留原本就是 continuous time 的值；零仍是零。
- 21H461 `IOMobileFramebufferLegacy::swap_submit` 从相同七个输入槽读取，分别存入
  swap 内部 `0x2d0,0x2e0,0x2e8,0x2f0,0x2f8,0x300,0x308`。
  该显示的时钟虚函数最终调用真实 `mach_continuous_time`。
- 因此这 56 字节应原样复制到新请求的同一位置，**不后移 0x48、不再换算时钟、不截断为 32 位**。
  原 family 自己填写的 `0x2d8` 当前时间不由本适配填充。
- 原 ID/表面/矩形等字段仍按 Run 82 的已审计映射后移。其他所有未知非零字段仍返回 Unsupported；
  特别是 offset `0x38` 及其后的未知指针/附加数据没有放开，不读取用户指针或猜整个尾部布局。

设备源码增量为 `patches/run83/ios16-timestamps.patch`。
原 XNU 默认关闭、设备显式开启的 gate、IPC/MAC/filter、原 userclient、IOSurface 引用、
后端验证与 swap 回收不变。原失败值仍传播，没有以成功替代提交。
ABI 面板只将说明行改成保留七个时间戳，仍是原有三行、原轮询频率。

## 构建与验证

只重编 bridge（包含修改后的 header）与控制台；复用 Run 82 IOUserClient 对象，
其余准确对象不变，再完整链接、预链接和打包。没有操作手机或分区。

```sh
python patches/run83/build-source.py
python patches/run83/build-image.py
python patches/run83/test-timestamps.py
python patches/run83/verify-abi.py
python patches/run83/verify-container.py
python patches/run83/verify-services.py
```

已通过的检查：

- 实际 bridge ASan/UBSan，逐字节覆盖 1132 个位置；七个完整 64 位值、无后移、未知拒绝、
  原返回值、输出缓冲、精确 provider/形状与首次拒绝冻结检查保留。
- **原指令与真实转换串联**：执行准确 20H392 setter/ingest → 实际源码 header 转换 →
  实际最终预链接的原 21H461 时间戳存储块。absolute/continuous 两种模式均核对七个结果；
  包括零和超过 32 位的值，并检查内核自填槽未被覆盖。
  测试的 mutex/clock 调用是受控替身，不是实机时间测量。
- 原显示四个 dispatch 正负对照及字段指令核对，源内核/最终预链接的 MMU-off 对齐检查通过。
- 十一项控制台 ASan/UBSan、紧凑面板、panic 冻结及显示 ownership 回归通过。
- 最终 Android/FAT 独立回读只改变 kernel；正确 Run 36 Shim/UEFI FD/DTB/signature、
  ADT、参数、原 trust、RAM 种子与 512 MiB owned window 不变。
- 28 个组件、原执行段、真实 Sandbox/AppleMatch、必需注册检查、watchdog/事件服务保持；
  复用对象前后哈希、当前源码哈希与 patch reverse-check 通过。

结果在 `out/run83-analysis/`。Run 82 原修改前源码另保留于
`out/run82-analysis/source-snapshot-before-run83.tar.gz`，不以当前 header 冒充旧轮。
历史对象和工具链仍是构建依赖，不宣称无输入全新 checkout 复现。

本轮尚未实机启动。未知字段、原后端格式/单层限制、完整跨版本 IOSurface ABI 与首帧仍需验证；
不能将主机时间戳测试、`map>0` 或空白帧当作 UI 成功。预链接五项未资格状态不变。

## 镜像与回执

```text
UniXNU-fairlady-run83-display-timestamps-boot.img
76,873,728 bytes
SHA256 1d42247d9f447454d29c7bbeed71332156180c60f4027109dc4b98e2de3dd6ed
source kernel 8d248a38afb9217486911dc31477facc110bb167e041ee7392b3f6e15232e1f3
prelinked     2fda4f15ea88aa968922de487ecb050f269df821c96bd7a517e112cfc992a2bf
```

父目录只临时启动，不 flash：

```sh
fastboot boot UniXNU-fairlady-run83-display-timestamps-boot.img
```

Run 82 在约 63 秒时尚未进入转换、约 110 秒已有大量调用，本轮若 30 秒仍为 `n=0`，
等到约 90—120 秒再拍一次完整屏幕；若 `reject>0`，重点保留未知 offset/value。
有黑屏或新 panic 也请反馈，不建议只持续空等数分钟。

## Run 83 实机补记：黑屏文字回执

用户准确补充：**黑屏前最后看到 `ABI5 n=0`、`ABI74 n=x`**，后者具体计数未提供。
没有 Run 83 黑屏后的照片、copy/retirement 状态或 panic 回执。
之前将口述误写成其他 selector 的说法不作为依据。

面板约一秒刷新一次；`ABI5 n` 又只统计进入受限旧形状转换的请求，不能排除
上次刷新后开始提交或其他原生形状调用。`ABI74` 也不是 swap 或复制计数。
因此黑屏不证明七个时间戳转换已在实机通过，更不证明 UI、首帧或没有 panic。

源码存在真实 blank swap 填黑和普通表面复制后不再绘制控制台的路径，但尚未确认本次走了它。
后续 [Run 84](run84-scanout-hud.md)不改变这些提交/填黑/回收路径，只补交接后的轻量证据。
