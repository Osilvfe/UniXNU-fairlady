# Run151：AP SQE 前置修复

Run150实机最后为s25/W=3d02054/v1，用户报告900e；最后绘制点不是故障PC。
继续对照13T成功旧链c61a603和匹配SM8850源码，补齐启动合同，而不是只加探针。

- AP配置前清零并回读GBIF_HALT/RBBM_GBIF_HALT，不保留GMU冷启动的值8。
- GPU要求真实空闲CB0；已有SID0/别名、CB0路由/启用/stage2占用均写前拒绝，不接管。
- 原Gen8.2.1的54个保护span不变，全部64槽初始化，补10个零槽并严格回读；profile共207行。
- SQE启动前校验原RPTR/WPTR为0，并回读ring base/control、BR/BV地址与指针。
- AP四ACK、gen80200、SID0/5、TSB、签名ZAP/PAS13及pending失败隔离不变，不启用HWSCHED RAW。

镜像：`artifacts/current/run151/UniXNU-fairlady-run151-pre-sqe-boot.img`
90,529,792字节；SHA256：
`bec3f70024ab79b87581f4e6d6a67cc218ab8efa965cecc1695bd6395ab9c046`。

已完成源码内核/预链接/封装；实际生产适配器和NativeAdrenoRing专项、完整主机回归覆盖。
对照旧函数复现halt未清、通用bank19选择、未初始化保护槽与旧指针风险。
本地验证不是900e根因或GPU执行已通过的证明，实机仍待测；不操作手机，不再采集dump。

只换boot，正确Run36链、21H461、4GiB/1GiB RAM Data、cpus=1、208项var、
物理盘写入OFF、CPU显示/触控/panic和六行HUD不变。
观察s21/101的m字段（3=CB0不可用，19=SID0已有路由），s24/105的at/v，
以及s25/106；成功目标仍为s30/0、cb0、cp1、zap1、fence47505538。
完整说明：`docs/history/run151-pre-sqe.md`。
