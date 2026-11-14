# Run 81：native 服务的最小衔接

记录与产物见 `docs/run81-native-services.md`。

- watchdog 服务设置上游定向 grant，仅 `watchdogd`；管理员/type/selector/属性检查不变。
- AppleKeyStoreState 只适配匹配/发布部分；所有用户客户端拒绝，不包含 keystore 状态替身。
- `zzzn-fairlady-keystore-events.patch`：独立 catalog personality，默认关闭、设备显式开启。
- `build-source.py`：重编两服务/catalog/控制台，复用其余准确对象，全链接。
- `build-image.py`：沿用 Run 80 真实 Sandbox 预链接集及固件打包。
- `verify-container.py`、`verify-services.py`：回读、原策略、catalog/符号与服务边界核对。
- `test-native-grant.py`：执行实际已有上游 resolver；驱动实际代码测试在相应 Test 目录。

准备独立 catalog：复制 Run 69 的 `iokit/KernelConfigTables.cpp` 到
`out/run81-build/fairlady/xnu-source/iokit/KernelConfigTables.cpp`，然后
`git apply --directory=out/run81-build/fairlady/xnu-source patches/run81/zzzn-fairlady-keystore-events.patch`。
不要重复打 patch 或覆盖旧轮。完整构建现场仍依赖前轮，不承诺全新 checkout 无输入复现。
原 Apple 用户态、Sandbox/AMFI 指令、签名/根验证、退出策略和手机分区均不修改。
