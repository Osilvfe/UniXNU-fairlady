# Run 79：原始 XPC 失效原因取证

详细证据、源码边界与产物哈希见 `docs/run79-xpc-reason.md`。

- `drivers/BootProgress/ContainerXpcTrace.h`：版本门控、活动调用帧与原连接原因的有界读取。
- `ContainerCallTrace.h`：保留原错误采集，错误先到时仍在原预算内尝试原因取证。
- `BootProgress.c`：RUN79 标记，原 C1/C2 六行替换为 XPC，不增加屏幕行数。
- `drivers/BootProgress/Test/container-xpc.c`：新增实际代码回归；旧 container-call/panic-layout 测试同步更新。
- 本目录 `build-source.py` 只重编控制台后全链接，`build-image.py` 预链接和打包，
  `verify-container.py` 比较 Run 78 与正确 Run 36 固件；依赖已保留现场输入。
- `check-cache-abi.py` 核对同版 cache 中原调用指令、保存槽及公开错误 export；
  Apple cache、符号、原始程序与镜像不加入源码。

沿用 Run 74 的源码 SVC hook，没有新增 XNU 核心源码接线 patch。
不导入其他设备的用户态改写、权限放宽或服务禁用。
尚未证明解除错误 51；只能用户手动 `fastboot boot`，不能 flash。
