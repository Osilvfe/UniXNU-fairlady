# Run 81：native watchdog 授权与 keystore 事件入口

## 实机依据

[Run 80 三张照片](run80-sandbox-policy.md#run-80-实机补记2026-10-28-14431444)显示：
backboardd 已实际打开显示，未捕获旧容器错误；最终 watchdogd IOServiceOpen 失败并触发原生关键进程 panic，
SpringBoard 另在 MobileKeyBag 找不到 AppleKeyStore 时 BRK。仍无首帧。
这不是继续猜目录，也不是将所有显示方法错误解释成同一个原因。

## 源码修正

### watchdog 只授予自己公开的兼容接口

`NativeWatchdogCompat` 在自己的服务对象上增加准确 OSString：
`NativeSandboxGrantProcess="watchdogd"`。这复用已经编译进当前 XNU 的上游
`zzw-native-adreno-sandbox-grant` 与 `zzwb-native-sandbox-grant-set-properties` 机制，
不新建全局 Sandbox 放行分支。

原版 profile 不包含这个 native userclient；MAC open 检查发生在 native factory 之前。
照片的 open/reject 同为零与该路径相符；未直接抓到 IOServiceOpen 的完整错误数值，
不能把推断的 NotPermitted 写成实机测量。
这里为自有服务明确设置定向授权，原真实 Sandbox 仍保留。

授权仅涉及该服务的 open/filter/property 检查，不涉及显示、磁盘或其他对象。
进程名不是密码学身份；必须继续依靠原 factory 的管理员/type=1 检查和
`setProperties` 的管理员、单键 OSNumber(0xff) 检查收敛能力。
非管理员、错误 type/selector/属性仍拒绝，不提供物理 watchdog、PMU 或密码/密钥能力。

### AppleKeyStore 仅事件匹配，不提供状态替身

准确 20H392 `_MKBEventsRegister` 调用 `IOServiceMatching("AppleKeyStore")`、
`IOServiceGetMatchingService`，返回空即走本次 cold.2 断点；尚未到后续 interest 注册。
原版 PC、LR、slide、cache UUID 均与该分支一致。

新增设备适配 `drivers/AppleKeyStoreState/NativeKeyStoreEvents.cpp`，依据上游
AppleKeyStoreState `42ff83e08b2265fe741d4adaf084bebe003452ba` 的默认事件服务部分。
保留源文件名、runtime class 和工厂入口，保留原许可证，但**不编入其可选 keystore 状态用户客户端**。

- 发布真实普通 IOService，供原 `MKBEventsRegister` 匹配并请求 IOKit interest 注册。
- 两种 `newUserClient` 永远置空 output、返回 NotReady，包括 root/管理员和任何 type。
- 不实现 selector，不回答锁定/解锁状态，不生成 DER 状态、keybag、密码或密钥。
- 明示 `NativeKeyStoreEvents=true`、`KeyOperationsAvailable=false`、`HardwareSEPAvailable=false`。
- 不合成解锁事件；服务存在不等于事件投递成功，更不等于 SEP、完整 MKB 或安全存储等价。
- `sheng-aks=1` 在本适配也不能启用状态替身，因为没有编入对应代码。

`zzzn-fairlady-keystore-events.patch` 在内置 catalog 添加独立 IOBSD personality，
`XNU_FAIRLADY_KEYSTORE_EVENTS` 默认关闭，本轮 catalog 对象显式设为 1。
独立修改源码在 `out/run81-build/fairlady/xnu-source/iokit/KernelConfigTables.cpp`，
不会覆盖旧轮构建树。新 archive 通过普通 native 构造/匹配路径启动，不修改 Apple 用户态程序。
后续状态查询仍可能真实失败；不以空成功掩盖，也不宣称已完成无 SEP 用户态支持。

### 单屏继续保留新首错

普通面板出现 SB/BB 首错后重新显示已有的固定故障详情，不再一直占用六行显示旧 CM 连接。
没有新增每事件绘屏或用户内存探针；仍保留原 panic、退出、预算、锁/IRQ 和首错冻结策略。
显示 selector 的 BadArgument 暂不修改，尚未证明其 ABI 根因。

## 构建与检查

重编 watchdog、事件服务、catalog 和控制台，再完整链接/预链接/打包；
Run 80 真实 Sandbox/AppleMatch 与必需注册校验对象、Run 78 initial-var、Run 74 SVC、
显示 archive 与其他输入保留并核对哈希。没有二进制改返回值、移除服务或扩大 owned RAM。

```sh
python patches/run81/build-source.py
python patches/run81/build-image.py
python patches/run81/verify-container.py
python patches/run81/verify-services.py
```

catalog 源码先从 Run 69 原现场复制到本轮独立路径并应用 patch，命令依赖准确历史对象、
工具链与编译记录，不是无现场输入的一键 checkout 重建。所有输出不得覆盖旧轮。

已通过：

- watchdog 原驱动实际代码 ASan/UBSan，管理员/type/selector/属性与失败清理边界保留；
  原版 watchdogd 指令的 disabled 正常退出与缺 PMU/错误属性类型负控。
- 实际上游 grant resolver 的精确服务/进程名、相似前缀和非 OSString 拒绝测试，
  编译对象具有真实字符串属性 setter 和管理员检查引用。
- 事件服务实际代码 ASan/UBSan：启动/属性失败不发布，两种 open 和空 output，
  256 种 type 共 768 次调用全部拒绝、没有用户客户端分配。
- 实际 kernel catalog 的唯一 personality、native metaclass/符号，
  没有 AppleKeyStoreUserClient 或 native_aks 状态编码器。
- 十项实际控制台回归、源内核与最终预链接的 MMU 关闭入口对齐执行。
- 原版 Sandbox/AppleMatch 全执行段及真实注册目标、原注册校验对象仍保持；28 组件不变。
- Android/FAT 独立回读：相对 Run 80 仅 kernel 改变，正确 Run 36 固件链、ADT、参数、
  原始 20H392 trust 与 RAM Data 种子均不变。owned RAM 仍为真实 512 MiB。

测试不模拟完整 IOKit notification 子系统，也不证明实机 interest 注册、watchdog 正常退出或首帧。
源组件和 20H392 用户态的版本边界、预链接五项未资格状态保留。
报告在 `out/run81-analysis/`；未操作手机或分区。

## 产物

```text
UniXNU-fairlady-run81-native-services-boot.img
76,877,824 bytes
SHA256 1854e3478aee9e2713028613a5caebe7c2748857fe4087b96e724d103bc8052b
source kernel aecaab8a43a482fa9310fca92ec18bbaa67935d50d712b99c52c85ebbd0ebf5c
prelinked     cad78bbd8763caf3061207ad52fb4ac25af6a8611c11ccc8059ab9d99b3d48c1
```

父目录临时启动，禁止 flash：

```sh
fastboot boot UniXNU-fairlady-run81-native-services-boot.img
```

约 30 秒拍完整面板，或优先拍新 panic。若没有变化不必持续空等数分钟。
本轮尚未实测，不宣称已解除 watchdog/MKB 错误或进入 UI。

## Run 81 实机补记：2026-10-28 15:28—15:29

照片：`2026-10-28-15-28-55-635.jpg`、`2026-10-28-15-29-51-563.jpg`。
面板 `alive=27→5d`，即约 39→93 次一秒轮询，两张均没有 panic 或 SB/BB 首错，
`BB X=0 E=0`、`SB X=0 E=0`。这是越过此前停止时间窗口的证据，
但没有 watchdog 打开/退出或 MKB interest 投递计数，不能宣称完整服务功能通过。

- backboardd[56] 已打开显示，`open=3/3 rc=0`；后图包含 MobileGest[96]，累计 4/4。
- 显示方法累计从 11/11 增至 3040/3040，最后 selector 74→5，phase=4，
  返回 `0xe00002c2`。`V=0/0 v=0`；copy 字段有相机孔遮挡，不据此读取完整数值。
  没有首帧或 UI 证据，也不是方法内部长期不返回。
- 原 CM 快照继续是 `state=5 cancel=0`，send port 非零；4096 样本的旧错误计数为零。
  不等于所有容器 RPC 成功。
- `memorystatus_available_pages=91ab→349d`；后值为 13469 个 4K 页，约 52.6 MiB。
  内存预算紧，但两图未出现 jetsam 或 panic，不能将数值下降直接解释成这两者。

后续准确原库审计和指令执行确认了 **20H392 用户态与 21H461 显示 family 的 wire ABI 差异**：
SwapEnd 发送 0x46c，原 dispatch 要求 0x508；SupportedFrameInfo 请求一个 scalar 输出，
原 dispatch 要求两个。未转换时，两种形状都在原通用校验返回 BadArgument，provider 不会进入。
受限源码转换和未实现字段边界见 [Run 82](run82-display-wire.md)。
