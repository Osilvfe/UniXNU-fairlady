# Run152：SQE 首提交交接与安全顺序

Run151实机再次900e，最后s25/W=3d02054/v1；该点不是故障PC，
旧版同phase读检查点可能未重绘，无法确认停在写、回读还是紧随的GX健康读取。

- 首次CP_INIT及真实timestamp先发布到ring，再在同一个doorbell内连续启动SQE、提交WPTR。
- 启动前即置pending；两次store之间不读GX、不绘HUD，真实fence完成后才回读SQE/故障状态。
- 尚无GPU中断处理器，RBBM IRQ投递保持0并回读；仍轮询原CP/RBBM/SMMU错误，不吞错。
- 按13T成功旧链，GMEM保护移至签名ZAP与unsecure真实fence之后；保留本板值0x12000000。
- 真实CB0、两级halt、64槽保护表、四ACK、TSB、PAS13和失败内存隔离不变。

镜像：`artifacts/current/run152/UniXNU-fairlady-run152-sqe-handoff-boot.img`
90,533,888字节；SHA256：
`bd36938b17018602450fdab1a27f5bda4132600077a7a367da18bf7eb552321a`。

只换boot，同一21H461根盘及正确Run36链不变。4GiB/1GiB RAM Data、cpus=1、
208项var、物理写入OFF、CPU显示/触控/panic及六行HUD不变。源码构建，无二进制patch。

关注s26：W=3d02054是首次SQE启动前，NOTIFY=3d0201c是WPTR store已返回，
BUSY/IDLE只在真实timestamp等待/完成时出现。R=3d02054/3d022d4/3d001a8
为fence之后的SQE/CP/RBBM读取点，本轮会立即重绘，不再留下误导性的旧W。
成功目标仍是s30/0、cp1、zap1、fence47505538；不是GPU合成或加速已可用。
详见`docs/history/run152-sqe-handoff.md`；本地通过不等于900e根因已证实。
