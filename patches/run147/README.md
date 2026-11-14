# Run147：补齐AQE启动契约与固件错误解析

21:55实测补记：本次未900e；s11/90/ack6/mem6，kind4/33f/13f000非安全CSW RAM被旧白名单拒绝。
AQE协商已通过，但未进入CP，不证明旧CP崩溃已修复。改测Run148；原发布镜像/快照不变，以下保留发布时说明。

Run146末行 `GPUX live s=26 W=3d7e650 v=1`，之后用户报告崩溃。
W是doorbell写前记录，不是故障PC，不能认定该store导致900e。

对照匹配Gen8.2.1厂商及myron/a8xx，确认本地遗漏整套AQE前置：
- CORE后、START前发送feature29，必须成功ACK，生产要求七ACK。
- 编程并回读SQE与AQE0的四个微码基址寄存器，任何不符停s25/106，不发送RAW。
- 按厂商配置AQE0/1两组APRIV、SW/HW fault mask，共197项配置；不启用LPAC/AQE1微码。
- 解码CONTEXT_BAD150的Gen8九字头及packed sections；接收上限255字，有容量、环绕和截断检查。
- AO故障与消息同时到达时先保存固件错误，不读GX；现有末行显示GMUF，不增加滚屏。

这些是确认的源码缺口及诊断丢失修复，尚无明文PC证明其为本次崩溃根因。
完整审核、未排除的硬件风险见 `full-start-audit.py`、`aqe-source.json`、
`docs/history/run147-aqe-contract.md`。

镜像：`artifacts/current/run147/UniXNU-fairlady-run147-aqe-contract-boot.img`
90,525,696字节；SHA256：
`2e72d2e622aa50d3a3536d77dd747819544ceb01ea9e61c943418c27e8b9ab5d`。

只换boot，21H461根盘、Run36 UEFI/shim/DTB、4GiB/1GiB RAM Data、cpus=1、
208项var、物理盘写入OFF、CPU显示/触控/panic不变。未操作手机，不再采集900e。

成功仍需 `s=30/0 cp=1 zap=1 fence=47505538`，不是仅看ACK，尚非GPU系统渲染。
若失败，拍完整六行；GMUF的e/k/v是固件错误，live行仍只是最后记录点。
本地构建、ASan/UBSan、完整回归与封装验收均须通过；实机待测。
