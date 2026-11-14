# Run106：上游RAM状态接口与精简诊断

更新：2026-10-31。离线构建、实际ARM64查询和封装验收通过，实机待测，未操作手机。
Run105用户反馈画面持续显示，支持防闲置熄屏设置有效；没有新录像、时长或触控/持续刷新验收，
单项偏好的因果关系未隔离。原发布报告与预链接五项资格不改写。

## 上游与明确遗漏

- [AppleKeyStoreState，42ff83e0](https://github.com/UniXNU/AppleKeyStoreState/tree/42ff83e08b2265fe741d4adaf084bebe003452ba)
  提供显式开启的无SEP临时状态接口；本次只读查询HEAD仍为该版本。
  NativeKeyStoreEvents.cpp的SHA256为273b030afee897e48c30bc917c4df8a9c4d94a189d073ef80c0e0a15caef82ee。
- [同版Sheng KeyStoreProbe.cpp，08cde20e](https://github.com/UniXNU/UniXNU-sheng/blob/08cde20edc3254ed6f7df8d0f5384fb887786e8f/package/KeyStoreProbe.cpp)
  选用21H461并以sheng-aks=1启用上述组件，默认sls0；其可选任意状态覆盖参数本轮不导入。
- [上游组件说明](https://unixnu.com/zh/drivers/apple-key-store-state)与[Skip Setup](https://unixnu.com/zh/guide/skip-setup)
  是不同环节。Skip Setup不是密码认证接口，本轮不加入Setup标记、额外服务隔离或watchdog例外。

我们此前只移植该组件的事件匹配部分，所有用户客户端连接都返回NotReady。
这是已确认的接口缺口；连接错误不等于明确回答“没有密码”。
同版原始Security/ManagedConfiguration内的libaks ARM64包装器已经实际执行：
selector7为1输入/1输出标量，17/35为1输入标量及4096字节结构输出，缺连接返回e00002bc而非无密码状态。
原代码页与主缓存UUID对应关系重新校验，证据为analysis/native17-aks-abi.json。
这些结果核对ABI及错误传播，并不单独证明整个SpringBoard密码页的分支根因。

## 有意限定的临时状态兼容

本轮以固定上游源码替换候选里的事件-only归档，保留旧服务作为Run105回退。
仅同时满足以下条件才开放type0用户客户端，且每次selector调用重新检查：

```text
sheng-aks=1
sheng-data-persist=0
/chosen/ephemeral-storage = uint32(1)
RAM Data stage=4, status=0, readonly=0
```

缺参数、持久模式、无ephemeral标记、挂载/初始化未就绪或错误均拒绝，不能用于真实用户持久Data。
当前seed是同版全新空RAM Data，原208项输入不含密码/keybag载荷，旧overlay仍不打开。
不引入上游允许持久Data启用的放宽条件，也没有sheng-aks-sls任意覆盖参数。

上游接口约定为：7返回flags4，17/35返回含ss4/sls0等十项的DER状态，14返回临时系统handle0；
0/4/5/9/12/13/26/27/55/101/102为无输出的握手/记账空操作，其余selector返回Unsupported。
这是为无SEP、无实际密码的RAM环境合成最小兼容状态，不是实现真实安全存储，也不是验证真实密码成功。
不能因此保存机密数据或宣称密码/数据加密保护。实际密钥/密码/加密操作没有实现。
属性明确标记HardwareSEPAvailable=false、KeyOperationsAvailable=false、RAMOnlyStateCompatibility=true。
增加descriptor短写拒绝和空输入检查，不把写入失败报告成功；无Apple用户态指令patch或认证分支强改。

## 旧诊断输出清理

常驻HUD由14行缩为4行：

1. copy/retire/sample，保留真实S表面及B blank区分。
2. SW5真实进入/返回与验证计数。
3. RUN106、实际交接/内核RAM、Data状态、init208、W=OFF；有UI退出则优先显示退出计数。
4. AKS服务发布、open、7/17/35查询次数及最近selector/返回值。

不再轮播LS/VAR/IO和SB/CH/LA分页栈；后台旧采样实现及异常原始记录保留，避免同时改动显示archive。
HUD仍按变化绘制，有实际UI fault时最后两行优先显示真实故障及细节；同时SB/BB故障时显示两者摘要。
panic保留完整原输出，不被HUD覆盖。没有为清理画面而吞掉故障或伪造首帧。
AKS on表示服务已发布，不是解锁证明；q非零只证明查询发生。最近rc可能属于未实现的其他selector，需连同last读取。

## 验收与产物

ASan/UBSan执行实际上游适配服务、DER解析、关闭默认边界、已有客户端重新门控、错误类型、短输出/descriptor短写及未实现selector。
RAM门控组合检查覆盖1944组参数；实际renderer在360/788/1216宽度验证4行边界、无旧探针绘制、静止不重画和退出/fault/panic优先级。
首个未验收草稿暴露缩行后BB故障摘要不可见，已修正后重编；草稿哈希和失败日志独立保留，不作为测试镜像。
源内核和最终预链接实际MMU-off对齐、三份源码patch双向检查、全部源码/复用对象哈希、Android/FAT回读通过。
Run105旧成品回归通过。正确Run36 Shim/UEFI/DTB、原28个组件/安全初始化、ADT/trust/seed、
整个显示archive、208项var及4 GiB RAM/1 GiB Data保持；配置只增加sheng-aks=1。
五项预链接运行资格仍false，不把离线测试当成消除密码页、Hello或输入成功。
源码、补丁、配方、上游依据及报告归档为analysis/source-snapshot.tar.gz，逐文件回读验证、不含私钥；
它仍依赖本机已保存的SDK/对象/原始系统输入，不是从零独立构建包。

```text
artifacts/current/run106/UniXNU-fairlady-run106-ram-keystore-boot.img
90,173,440 bytes
SHA256 a1efb74ad3a8256bfa87563dc83a0a54b43c9b3acd4fd834173d83a1b1e376cd
```

源码内核SHA256 2355044d9a67e95f1659c64002997bc8ca02ff0f44fc7ec4ca88314c295b2e91；
预链接SHA256 c9d0efe287718ca4579d15723166d0d43b2ef14f2c666efa0d45aecc19186e45。
沿用Run92同版根盘fd43ee7035ce185ce4215ac93fdc006fd784a54b3b7442e21457c226cbe03093，无需重刷unixnu。

```sh
fastboot boot artifacts/current/run106/UniXNU-fairlady-run106-ram-keystore-boot.img
```

先确认RUN106、4096/4096M、Data4/0、init208。记录密码页是否变为其他系统画面，以及完整AKS行。
无变化时启动约90秒后拍一张完整屏幕即可；panic/退出优先拍全屏，不必录长时间分页栈。
本轮没有触控驱动或Setup跳过，仍停留某个界面不等于已证明所有状态请求失败；空操作也不构成真实keybag实现。
换回Run105并重启即可完全撤销本轮RAM状态适配，无需重刷根盘。

## 实机反馈补记（2026-10-31）

用户报告“现在显示了hello”，随后描述触控/按键似乎无响应、Hello刷新很卡。
文本证据见`patches/run106/hardware-20261031-hello-feedback.json`，本轮没有新增录像或HUD计数。
记录Hello里程碑，但不把反馈升级为Setup完成、输入、GPU或稳定刷新验收。
原发布物、离线报告、源码快照及预链接五项资格保持；上文“待测”保留发布时语境。
后继[Run107](run107-hid-buttons.md)补齐此前遗漏的原生HID及15T实体键，并停止旧等待栈/空间采样worker；触控/GPU仍未启用。
