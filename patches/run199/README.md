# Run199：Turnip／Metal 真实离屏渲染候选

固定源码的 Turnip／IR3、metal2vulkan 与 AdrenoMetal selftest runtime 接入受信探针专用的 NativeAdreno ABI2 HWSCHED 后端；验证计算、绘制、host import 和真实 IOSurface 的 BGRA 像素。128 BO／独立 IOVA／CPU map lease／嵌套 IB 快照／私有设备 fence，保留双 CB 审计／同步与未知 DMA 隔离。不向任意应用开放 PM4，也不注册系统 Metal 空壳。

构建输入见 `reference/render-inputs.json`，上游原件见 `reference/upstream/`。依次运行 `build-renderers.py turnip`、`build-renderers.py metal`、`build.py`、`audit.py`、`snapshot.py`。外部源及 SDK 在本机 `out/build-support/run199/`，未写系统目录；自测版不携带未使用的完整系统 Metal 对象 ABI 模块，Rust 使用 size/LTO 构建，addon 只留一个真实可执行文件，放在代码后的只读段以满足原 UEFI 128MiB 读取及 ARM64 分支范围。

测试镜像：`artifacts/current/run199/UniXNU-fairlady-run199-turnip-metal-boot.img`，只换 boot。目标 `GPUR M=650f b=0 q=N/N`（N>0）；失败补完整 M/b/op/q。q 测试后停止增长正常。硬件待测，未完成系统 Metal 合成或 60fps 资格；详见 `docs/history/run199-turnip-metal.md`。原 Run198 发布物不覆盖。
