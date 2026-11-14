# Run106：上游无SEP RAM状态适配＋4行HUD

Run105用户反馈画面持续显示，支持闲置熄屏方向；未提供时长或刷新/输入验收。
本轮保留其防熄屏配置，转向密码页的状态接口，不同时跳过Setup或加入触控驱动。
旧事件服务的全部IOServiceOpen拒绝不是“未设置密码”的回答；上层密码页的完整原因仍未证实。

固定上游AppleKeyStoreState 42ff83e08b2265fe741d4adaf084bebe003452ba，源码、许可证及原测试在upstream/。
keystore-state.patch只加入严格RAM门控、type0限制、每次调用重验、明确无SEP属性及短写拒绝。
RamKeyStorePolicy.cpp沿用上游默认sls0，不提供任意状态切换参数；所有加密接口仍不实现。
这是合成的临时状态兼容层，不是Apple SEP、真实keybag或密码验证实现；部分上游记账接口为空操作成功。
仅显式sheng-aks=1、persist0、ADT ephemeral1、RAM Data初始化stage4/status0/readwrite时开放。
不适用于真实密码/持久Data，不连接旧overlay；重启回Run105可撤销。

console.patch相对Run105冻结BootProgress.c，14行改4行，移除常驻LS/IO/SB/CH/LA轮播；
保留copy、SW5、RAM/Data和AKS，退出/实际fault优先，panic完整输出保持。
整个显示archive、208项initial-var、Run36固件及21H461根盘不变，无需重刷unixnu。

```sh
python patches/run106/build.py
python patches/run106/test.py
python patches/run106/qualify-abi.py
python drivers/BootProgress/Test/early-alignment.py out/current/run106/build/fairlady/kernel/kernel.macho --report out/current/run106/analysis/early-source-alignment.json
python drivers/BootProgress/Test/early-alignment.py out/current/run106/prelink/kernel.prelinked.macho --report out/current/run106/analysis/early-prelink-alignment.json
python patches/run106/verify.py
```

qualify-abi.py需从同版原始SystemOS提取dyld_shared_cache_arm64.05/.11，路径见本轮报告；
重新校验原始代码页，并执行7/17/35原始ARM64查询包装器，不修改用户态。
构建拒绝覆盖发布物；源码/配方/依据另存归档，详细边界和观察项见[本轮记录](../../docs/history/run106-ram-keystore.md)。

## 实机反馈补记（2026-10-31）

用户反馈“现在显示了hello”，随后补充触控/实体键似乎没有响应、Hello动画刷新很卡。
仅有文本，见`hardware-20261031-hello-feedback.json`；不据此宣称Setup、输入或GPU已通过。
原发布镜像、验收报告及源码快照不改写；后继[Run107](../run107/README.md)补原生HID与15T实体键，停用旧采样worker。
