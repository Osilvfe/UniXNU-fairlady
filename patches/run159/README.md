# Run159：HALT bit1 单独对照

Run158无SQE写入已实测PRE、原值0，用户确认后续仍计时。
Run156写1、Run157写3均900e，本轮只置HALT位2，不置两者共有bit0；
这是受控位隔离，不是厂商正常启动配方，也不假定bit0名称或确切语义。

- 保留Run158全部前置、空ring及安全边界，只写2一次。
- store+barrier返回才记ret1，许可复核后仅读同一控制，低两位必须为2。
- 然后1秒AO/SMMU观察；不请求启用1，不提交CP_INIT/非0 WPTR，不进入ZAP。
- 正常末行：`GPUQ HALT2 35/112 ret=1 ctl=前/2 wp=0 B=2 n=... fs=0`。
- HALT2不是GPU成功或quiescence；仍保留资源、六行HUD和CPU显示/触控/panic。

镜像：`artifacts/current/run159/UniXNU-fairlady-run159-sqe-halt-only-boot.img`
90,533,888字节；SHA256：
`bb2f7e25c4e80e0db8971b12311e9f09c5c4399ef01ea25b8281fae9d11bc129`。

只换boot，不动正确Run36链与21H461根盘，物理写入OFF。
本地验证通过，实机待测；未操作手机，未提升GPU执行/渲染资格。
完整比较和观察门槛见`docs/history/run159-sqe-halt-only.md`。
