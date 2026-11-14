# Run 82：严格的 iOS 16 显示 wire 适配

完整依据、限制与产物见 `docs/run82-display-wire.md`。

- `zzzo-fairlady-ios16-display-wire.patch`：默认关闭、设备显式开启的源码衔接，保留 IPC/MAC/filter。
- `drivers/Display/Ios16DisplayBridge.cpp`、`Ios16DisplayWire.h`：仅自有 display，selector 5 基础字段转换和 74 输出数量适配。
- 时间戳及其他未知非零字段一律拒绝；这不是完整 SwapEnd ABI，也不将 Unsupported 当成功。
- `build-source.py`、`build-image.py`：精确历史输入上的增量编译、完整链接与原固件打包。
- `audit-wire.py`：准确 cache UUID、用户态调用指令、原 family 字段读取核对。
- `test-original-dispatch.py`：实际最终原 userclient/源通用 dispatch 指令，四个对照；provider 回调为替身。
- `verify-container.py`、`verify-services.py`：独立容器、原 Sandbox/组件、复用对象与源文件验证。

实际 bridge 单测：

```sh
clang++ -std=c++17 -Wall -Wextra -Werror -g -fsanitize=address,undefined \
  -I drivers/Display/Test/WireIOKit drivers/Display/Test/ios16-wire.cpp \
  -o out/run82-analysis/test-ios16-wire
out/run82-analysis/test-ios16-wire
```

保留旧轮，不覆盖内核/镜像，不安装系统目录，不操作手机或分区。
