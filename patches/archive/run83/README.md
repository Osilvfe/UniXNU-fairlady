# Run 83：SwapEnd 时间戳源码映射

依据、边界与镜像见 `docs/run83-display-timestamps.md`。

- `ios16-timestamps.patch`：Run 82 header 增量，仅将七个已核对的 64 位时间戳原位复制。
- 其他未知非零字段继续拒绝，特别是 offset 0x38 的未知指针不放开。
- `build-source.py`、`build-image.py`：重编 bridge/控制台，复用准确 Run 82 IOUserClient，完整链接并打包。
- `test-timestamps.py`：真实旧 setter/ingest、实际 header、实际新内核原时间戳存储串联；clock/mutex 为替身。
- `verify-abi.py`：复用 Run 82 原指令/字段审核，报告正确反映本轮时间戳已映射。
- `verify-container.py`、`verify-services.py`：原固件、输入、Sandbox、服务及源码核对。

保留实际历史对象、工具链和旧镜像。只允许用户手动 `fastboot boot`，不写手机分区。
