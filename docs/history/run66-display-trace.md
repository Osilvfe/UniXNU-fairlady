# Run 66：区分客户端打开与首帧提交

## 实机输入与结论

Run 65 用户文字反馈 `DISPLAY stage=10 clients=1 ... status=ffffffff`，随后确认状态不变。
未提供完整 copies 数字或新照片。stage=10 表示显示 start 已成功返回；clients 在调用原始
newUserClient 前增加，不能证明打开完成。status 是 transfer 状态，初始值为 -1，不能当成
已经发生的复制错误。目前不具备直接修改显示等待/提交行为的证据。

离线核对实际原始 Legacy slot 141 为 `0xfffffff005789080`。其流程包含真实用户客户端的
分配、initWithTask、attach、start，失败清理后返回原错误。新子类仍通过这张原始表调用，
没有换成自制客户端。后端只有在真实 swap 入队并通过 validate 后才尝试复制。

本轮是源码定位版，不宣称修好首帧或进入 UI，也没有启用 GPU。

## 后续实机结果

照片 `2026-10-27-17-29-55-066.jpg` 确认 RUN66：`open=1/1 rc=0`、
`UC IOMFB_FDR_[89] t=0 F=1/0`、`M=0/0 s=0 p=0 rc=NA V=0/0 v=0`。
alive 为 `6d`，pages 为 `53b3`；copy 字段部分被反光遮挡，不补写未看清的数字。
显示打开已返回成功，但打开者是 FDR 辅助程序的前缀，尚无合成器/首帧证据。
M=0 只表示本轮观察点没记录到调用；过滤前失败、其他调用路径或 provider 过滤盲区仍须
排查，不能据此断言用户态完全没有发请求。后续见 [Run 67](run67-ui-state.md)。

## 源码变化

- 设备显式启用 `CONFIG_XNU_NATIVE_LEGACY_TRACE=y`，依赖现有 Legacy display。
  controller 新增独立的默认关闭开关，仅给 IOUserClient 编译单元传参；切换时清理对应
  object，避免旧 flags 残留。其他 Legacy 配置不会被迫链接设备回调。
- `native-legacy-userclient-trace.patch` 在 common open 的返回路径、方法分发和 32/64 位
  通知注册中加入只读回调。通过真实 provider 的 NativeLegacyDisplay 类型过滤；不观察
  其他 userclient，不跳过锁、sandbox/entitlement、不改参数、返回值或原始执行顺序。
- `FairladyDisplay.cpp` 记录原始 factory 的返回次数/状态与 common open 返回次数/状态，
  记录最近 factory 请求的进程名、PID、连接 type。没有原始 vtable interposition。
- `DisplayTrace.h` 为最多 16 个同时在途调用保留 RAM 槽；完成后可复用，但不会覆盖等待中
  的调用。满时只增加 dropped 计数并放弃该次观察，不等待、不影响原分发。屏幕选择最早的
  在途调用；没有在途时选择最新开始且已完成的记录。每条记录另存真实调用者 PID。
- 正常页面只显示三行摘要，最多每秒一次；未变化的摘要不重绘。ROOT 行下移至独立位置，
  exec 仍只写 RAM，首帧后仍停止正常绘屏，失败归还与 panic 接管保持。
  初始状态显示 `NA`，不再把 -1 展示成容易误判的 `ffffffff`。

回归发现旧 heartbeat 的固定宽度十六进制文本在 960 像素宽度会换行并擦掉下一行。
此前每秒重画 DISPLAY 掩盖了这个布局问题；本轮改为短格式，并测试重复 poll、屏幕归还和
960/1216 两种宽度，避免“跳过未变行”后把状态清空。

## 顶部字段

示例是格式说明，不是实机采集：

```text
DISPLAY s=10 open=1/1 rc=0 copy=0/NA
UC backboardd[77] t=0 F=1/0
M=8/9 s=6 p=2 rc=NA V=0/0 v=0
```

- 第一行：s 为初始化阶段；open 为 common open 返回次数 / factory 请求次数，rc 是
  common open 最后结果。极早的权限拒绝不经过此返回观察点。copy 为复制尝试次数 / 最后
  返回值，不能把次数等同于成功次数。NA 表示尚无记录，不是成功也不是失败。
- 第二行：最近 factory 请求进程名（最多十字符）、PID、连接 type；F 为 factory 返回
  次数 / 最后状态。F=0/NA 可以与 open=0/1 区分打开内部尚未返回的情况。
- 第三行：M 为方法返回数 / 进入数；若当前记录是通知注册则显示 N 的对应计数。
  s 为 selector（N 时为 notification type）。p=0 无记录；1 已进入、尚未取得客户端锁；
  2 已取锁、尚未从原始方法返回；3 方法已返回、尚未完成解锁；4 已返回。rc 为这条记录
  的结果；p=1/2 时通常为 NA，不能当成失败。V 为 validate 次数 / 最后 reason；
  v 为已发送的定时 vsync 通知数，不是硬件 vblank 计数。

最近 factory 进程不一定就是所选在途调用者；多客户端时不能只凭这两行建立进程对应。
详细 PID、丢失计数和通知计数仍保存在 RAM，正常摘要有意保持紧凑。

## 构建与验证

独立 `out/run66-build` 从原始 XNU feed 开始构建，没有复用旧内核 object。
只复用固定版本的 Linux 依赖/fakeroot 缓存；原用户目录工具链、Run 65 的 ABI reference、
owner 签名策略、原始 watchdogd/launchd、原始系统 trust 和 RAM-only Data 均保留。
controller 仍为带必要 dirty 修改的 `eb4405b`，不 reset、不提交、不覆盖上游源码 pin。

复用 Run 65 构建环境并把输出改成 `out/run66-build`；新树须按既有命令显式生成 owner
archive。准确 prelink/pack 命令位于 `out/run66-analysis/*-command.json`。
本轮对已有 source patch 的重新应用顺序增加 trace 的反向移除，防止覆盖相邻旧补丁上下文。
新增源码补丁和 controller 增量、完整本轮源码与清单归档于 `patches/run66/`。

主机验证包括 ASan/UBSan 下的真实 renderer、重复摘要/ROOT 不互相覆盖、复制失败后的
摘要恢复、panic 冻结、原始 swap bounds，以及有界 trace 保留最早等待/溢出不阻塞。
额外提取实际 XNU callExternalMethod 和设备 provider filter，在启用/关闭开关下编译执行，
核对锁前、原方法内、解锁前和返回四阶段，以及错误返回值、输出参数保持不变。
这些主机测试不证明实机 Apple 客户端已通过 ABI 或首帧测试。

## 临时启动

最终镜像大小为 75,853,824 字节；哈希见文档索引及
`out/run66-analysis/container-validation.json`：

```text
source kernel d939d5f78fb377500e9001e8b70e328d1ed14ce16b6aea12a11c335499ca6763
prelinked     69a0d9b54daa9ae35fd09b22d3ae5c398597fddc0f4ede22805908f18d0ae4cd
boot image    c67103406da1bc2aae56dc67dad6e3d3ee8624fc3eb4b817f2475260c19d50ba
```

17 条回归全部通过，现场 panic 重放为 25 行；FAT/APFS 只读检查、固定 RELEASE loader 的
实际 ARM64 ADT parser 及原生 4K 签名/PAN 特征检查通过。原始 26 个组件可执行段保持
Run 65 哈希，五项预链接资格仍为 false；主机通过不等同于实机资格。
相对 Run 65 不增加 boot args，不更换 UEFI、Shim、DTB、ADT、trust 或 RAM Data 种子。

```sh
fastboot boot UniXNU-fairlady-run66-display-trace-boot.img
```

核对 RUN66，并拍到 DISPLAY、UC、M/N 三行。先区分 open 是否返回，再看是否存在在途
selector 和 validate；没有这些证据前，不绕过等待、伪造首帧或完成通知。不 flash。
