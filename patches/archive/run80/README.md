# Run 80：真实 Sandbox 策略与源码注册校验

证据与产物见 `docs/run80-sandbox-policy.md`；起因是 Run 79 实机 lookup 159，
而准确预链接没有 Sandbox。不是再猜 Data 目录。

- `build-image.py` 补选原版 `com.apple.security.sandbox`，自动带入 AppleMatch；不修改策略指令/返回值。
- `zzzm-fairlady-require-sandbox.patch` 在原 MAC early loader 返回后检查真实注册，默认关闭、设备显式开启。
- `build-source.py` 重编独立 `security/mac_base.c` 和控制台，其余对象复用，全内核链接。
- `verify-container.py` 回读 Android/FAT，核对 Run 36 固件链与 Run 79 不变输入。
- `verify-sandbox.py` 核对新组件原始执行字节、kmod callback、policy/syscall、MAC 注册目标与 128 MiB 限制。
- `scripts/test-fairlady-sandbox-policy.py` 测试实际 MAC-init 函数，包含关闭/默认与拒绝缺失路径。

依赖现场的独立源码、原始输入、工具链、前轮对象和编译命令。
准备独立源码时，从 Run 69 构建树复制 `security/mac_base.c` 到 Run 80 源码路径后，
用 `git apply --directory=out/run80-build/fairlady/xnu-source patches/run80/zzzm-fairlady-require-sandbox.patch` 应用。
不要对已打过 patch 的源码再应用，不覆盖旧轮内核，不导入 Pong 全放行替代策略。
Apple 源外组件、cache、符号和生成镜像不加入源码；无手机写入。
