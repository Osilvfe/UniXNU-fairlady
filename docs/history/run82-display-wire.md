# Run 82：iOS 16 显示 wire ABI 的受限源码适配

## 实机依据与根因

[Run 81 两张照片](run81-native-services.md#run-81-实机补记2026-10-28-15281529)没有此前的
watchdog/MKB panic 或 BB/SB 名字退出；显示打开正常，但实际方法反复返回 BadArgument，仍无首帧。
不再围绕旧 CM 目录增加探针，也不把所有方法错误归因于 Sandbox。

准确 20H392 dyld cache UUID 为 `8f970452c9e33e88b114feb1864bc9e0`。
原 `IOMobileFramebuffer` 与本轮保留的 21H461 原始 family 确有两处不兼容：

| 接口 | 20H392 调用 | 21H461 原 dispatch |
| --- | --- | --- |
| selector 5 / SwapEnd | structure input `0x46c` | structure input `0x508` |
| selector 74 / SupportedFrameInfo | scalar output count 1 | scalar output count 2；结构输出仍为 64 字节 |

对实际最终预链接执行原 userclient 与源内核通用 dispatch 指令，旧形状均返回 `0xe00002c2`，
尚未进入 provider；使用新形状后才进入对应 provider callback。
回调在主机测试中是受控替身，返回值仍是 Busy/Unsupported，不冒充实机呈现。
这是确认的协议阻塞，不是对照片中完整输入参数的实机抓包。

## 源码改动与严格边界

`zzzo-fairlady-ios16-display-wire.patch` 增加默认关闭的
`XNU_FAIRLADY_DISPLAY_IOS16_ABI`，设备编译明确开启。
仅在已有 IPC 锁内、非 IOUserClient2022 路径调用设备适配；原 MAC/filter 决策在它之前，
不修改权限、原客户端 vtable、Apple 指令或返回成功分支。

`drivers/Display/Ios16DisplayBridge.cpp` 要求真实 provider 是自有 `NativeLegacyDisplay`，
拒绝接管 async、descriptor 或不匹配的输入/输出形状；其他请求继续走原路径。

- **SwapEnd 仅基础子集**：已对照两版字段的 swap ID、四个 IOSurface ID、源/目标矩形、
  四个 enabled 值、set/clear masks 和背景颜色转换为原 family 所需位置。
  旧 `[0x50,0xb4)` 和 `[0xc4,0x110)` 各后移 0x48，目标其他字节清零。
- **不按长度猜整个结构**：所有未分类旧字段必须为零，包含时间戳、附加选项和尾部字段。
  任一非零即返回 Unsupported，冻结首个未知 offset/value；不会静默丢弃它继续提交。
  因此普通合成器若附带非零时间戳，本轮仍可能被明确拒绝。这不是完整 SwapEnd ABI 修复。
- 转换通过后仍调用原 userclient，由原 family 完成 IOSurface 查找、生命周期、权限、提交与回收。
  原 GOP 后端的单层/格式/几何限制仍在，错误原样返回；`map` 只代表转换，不代表已显示。
- selector 74 使用两个本地 scalar 输出承接原 ABI；成功时只向旧调用者写回第一个。
  原 GOP 的可选 frame-info 未实现，仍会返回 Unsupported，不伪造 trace-key 能力。
- 三行 `ABI5`/`ABI74` 替换旧 CM 面板，余行清空，不增加屏幕预算或绘制频率。
  SB/BB 首错仍优先切回原固定故障详情，退出/容器 RAM 记录保留。

上游主仓库本次 fetch 后仍是 `40d21cc65171c3a24faa130a2a8e899f85790485`。
显示指南继续要求匹配选定 OS ABI；Pong 的版本迁移记录也指出 wire 大小和字段位置变化，
但其 iPadOS 18 Mini 显示后端不是本工程原版 21H461 family 的可直接替换实现。
本轮未混入其 surface 替身或照搬 18.x 偏移；字段以本地准确原库/原 family 核对。

## 构建和检查

只重编 `IOUserClient.cpp`、设备 bridge 和控制台，再完整链接、预链接和打包。
Run 81 watchdog、事件服务、catalog、Run 80 必需 Sandbox 注册校验、initial-var 与显示后端原对象保持。
没有新增用户态程序、扩大 512 MiB owned RAM、启用 GPU、关闭 jetsam 或密钥状态替身。

```sh
python patches/run82/build-source.py
python patches/run82/build-image.py
python patches/run82/audit-wire.py
python patches/run82/test-original-dispatch.py
python patches/run82/verify-container.py
python patches/run82/verify-services.py
```

现场仍依赖准确历史对象、工具链与编译记录，不是无输入的一键 checkout 重建。
测试/审核报告在 `out/run82-analysis/`。

- 实际 bridge 代码 ASan/UBSan，逐字节覆盖全部 1132 个输入位置，未知非零拒绝且不写目标；
  精确 provider/selector/形状、失败原值、旧输出缓冲边界与首错冻结通过。
- 准确 20H392 调用点、原 21H461 字段指令和 dispatch 表核对；原指令执行的四个正负对照通过。
- 十一项控制台 ASan/UBSan 回归，包括三行替换、原故障详情、窄屏、panic 冻结和首帧 ownership。
- 当前 XNU wrapper 的 trace 开/关、过滤、锁/返回阶段主机回归通过。
- 源内核和最终预链接的 MMU-off 物理入口实际指令对齐检查通过。
- Android/FAT 独立回读仅 kernel 改变；Run 36 Shim/UEFI FD/DTB/signature、ADT、参数、
  原 trust 和 RAM 种子不变。真实 Sandbox/AppleMatch、28 组件和全部原执行段哈希保留。
- 源 patch reverse-check、复用输入前后哈希和当前源码哈希通过。

这些检查不证明 notification、真实 swap、首帧、UI 或完整跨版本 IOSurface ABI 已通过。
预链接的五项未资格状态不变，尚未实机启动 Run 82，也没有操作手机或分区。

## 产物与回执

```text
UniXNU-fairlady-run82-display-wire-boot.img
76,873,728 bytes
SHA256 e185af24de2b511a608a5164f578c953dc354d5d420c444eb23656f60cb3457e
source kernel 7ac27724fb85898f7749df87e00d002ca914f3a0413b6acd8b9d4524519a3afd
prelinked     c30bde8d4c2299e97e5140b105b64088e65a36b2b6f48d68df43cbaf67d41628
```

父目录只临时启动，不 flash：

```sh
fastboot boot UniXNU-fairlady-run82-display-wire-boot.img
```

约 30 秒拍完整屏幕，重点是 `ABI5` 两行与 `ABI74`，或新的 panic。
`map>0` 不等于呈现；`reject>0` 要结合首个未知字段，不能继续只延长等待。
如进入黑屏也需反馈：可能是原后端接受空白帧后交接，不据此宣称 UI 或崩溃。

## Run 82 实机补记：2026-10-28 16:34

照片 `2026-10-28-16-34-04-886.jpg`：`alive=3f`，约 63 次轮询，
`open=4/4 rc=0`，最后方法 selector 8 已返回 0，`ABI74 n=1 rc=e00002c7`。
selector 74 已从 BadArgument 进入原后端的 Unsupported；是可选 frame-info 能力未实现，
不是 ABI 适配伪造了成功。`ABI5 n=0` 在此时只说明还没有形状匹配的请求进入本转换，
不能独立证明用户态永远未调用 selector 5 或被某个前置等待永久卡住。

补图 `2026-10-28-16-34-54-736.jpg`：`alive=6e`，约 110 次轮询，
`M=5140/5140 s=5 p=4 rc=e00002c7`；`ABI5 n=2560 map=0 reject=2560`。
首个未知字段为 `byte=0 value=869965bf`，直接证实这些调用进入了本轮转换并被其拒绝，
不是继续缺少启动服务或没有提交。四字节 value 不是完整 64 位时间戳。

两张都没有 panic、捕获的 BB/SB 名字退出或首错；`V=0/0 v=0`，无首帧证据。
后图 available pages 为 `362c`（13868 个 4K 页，约 54.2 MiB），不能据此断言发生 jetsam。
Run 82 选择拒绝未审计的时间戳是明确的实现边界；实机现在确认它确实阻挡了普通提交。
后续 [Run 83](run83-display-timestamps.md)只补已核对的七个时间戳，不扩大到未知字段。
