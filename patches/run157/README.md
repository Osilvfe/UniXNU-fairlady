# Run157：SQE HALT=3 同地址暂停对照

Run156在没有CP_INIT/非0 WPTR的情况下仍进入900e，最后为s32/W=3d02054/B2；未见SQE-RET。
本轮只把SQE请求由启用1改为主线A8xx的暂停3，并记录真实控制寄存器前后值。

- 固定Linux revision 05441d697f7f9a927264f4058cbbc6a03dfcac9d，A8xx恢复用3暂停、启动用1；0不是关闭。
- 要求空ring及原OOB/SMMU前置；写3/barrier返回后，再检查实时许可并只读回同一SQE_CNTL。
- 必须HALT位bit1仍置位，接受3→2的invalidate自清；全1或HALT清零受控失败116。
- 后续仍仅AO/SMMU观察200ms；不写1、不提交首包、不进ZAP、不假报GPU或quiescence成功。
- 保留所有前置、六行HUD，末行GPUQ HALT/FAIL、ret、ctl=前/后、wp、B、n、fs。

镜像：`artifacts/current/run157/UniXNU-fairlady-run157-sqe-halt-boot.img`
90,533,888字节；SHA256：
`feca22b3fdee54cbc21016411b5a3d511f418edb93d47c07c1ed179bae4b8a8f`。

这是地址访问与启用转变的对照，不是渲染版本；同地址读写返回也不是取指或故障PC证明。
只换boot，不动Run36链或21H461根盘；OOB/底票/backing保持隔离，不尝试回收或自动恢复。
完整说明及测试观察见`docs/history/run157-sqe-halt.md`。实机待测，未操作手机。
