# Run158：不写 SQE 的前置对照

Run157暂停值3仍进入900e，无写后返回/读回标记，不能据此认定写指令就是故障点。
本轮保留全部前置，只读取原SQE控制，完全不请求HALT/启用，不提交首CP包。

- phase34，仅AO/SMMU观察1000ms；正常结束为112/NotReady，不是GPU成功。
- 不写SQE或非0 WPTR，不执行CP_INIT/ZAP，保留OOB/底票/backing。
- 软件pending只隔离GX访问，不表示硬件忙；原控制值如实显示，不伪造写回执。
- 六行HUD末行：`GPUQ PRE 34/112 wr=0 pre=... wp=0 B=2 n=... fs=0`。
- CPU继续后观察约20秒alive；若仍900e，证明本次复现无需本机SQE写入。

镜像：`artifacts/current/run158/UniXNU-fairlady-run158-pre-sqe-boot.img`
90,533,888字节；SHA256：
`8f83c39fb9fa882b7ade4dc0b2776e290dcb579abec51d2deef359aefe456465`。

只换boot，Run36 UEFI链、21H461根盘和CPU显示/触控/panic不变，物理写入OFF。
本地测试/构建通过，实机待测；未操作手机，未提升GPU执行/渲染资格。
完整说明见`docs/history/run158-pre-sqe.md`。
