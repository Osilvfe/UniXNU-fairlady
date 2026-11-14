# Run149：AQE显式关闭，保留微码基址的SQE/CP验证

22:48实测补记：已越过START，s26/W=3d7e650/v1之后用户报告再次崩溃，无CP/ZAP完成证明。
此版不再作为待测建议。新增security-reference-review.json及docs/history/run149-security-review.md，
本次无新boot，原镜像/发布归档不覆盖；以下保留发布时说明。

新增13T成功源码核查见pagani-reference.py及docs/history/run149-pagani-reference.md。
已实测旧链使用AP ring而非本地HWSCHED RAW，并保留签名ZAP认证；
新standalone集成与A840v2 AP路线仍未实测。本次仅核查与文档，不改运行时代码或旧镜像。

Run148的非安全kind4已通过；实机停 `s11/90 ack6 mem7 k5 fl1007 sz13f000 rst1`。
现在是明确的secure CSW请求，不再是普通RAM白名单遗漏。
完整AQE路径需要真实protected memory/secure domain，当前尚未实现；不得去掉secure标志或假回成功。

本轮是受控的SQE/CP-only隔离候选，不是厂商完整AQE模式：
- CORE后显式发送HFI feature29 enable0/data0，必须真实ACK。
- 区分“已配置”和“已开启”，生产要求配置成功、关闭状态与七ACK全部匹配；拒绝则不进入START/CP。
- SQE及AQE0硬件微码基址、四个回读和197项管线配置全部保留。这与Run146缺AQE基址不同。
- secure kind5/flag12仍失败即停，不造句柄/地址，不加保护内存降级或固件二进制补丁。
- 固件原字节已核对：安全记录分配返回空后会报错退出；不能按counter的可选失败处理。

显式关闭是否被当前固件接受、是否不再要求secure内存，仍待实机；如仍请求，会继续安全停90。
此前CP/900e未被证明解决；即使成功执行fence，也不代表系统GPU渲染。
回归保留AQE-on模型与全部安全拒绝，并覆盖off ACK/七ACK/全256队列起点及配置不匹配门控。

镜像：`artifacts/current/run149/UniXNU-fairlady-run149-aqe-off-boot.img`
90,525,696字节；SHA256：
`3340f8f10fbe2307c646d52e9fb52273f1917a360a9658645adac88fd2134da2`。

只换boot；21H461根盘、正确Run36链、4GiB/1GiB RAM Data、cpus=1、
208项var、物理盘写入OFF、CPU显示/触控/panic不变。仍六行HUD，未操作手机，不再采集900e。
成功仍需 `s=30/0 cp=1 zap=1 fence=47505538`。
来源：`firmware-secure-audit.py`、`docs/history/run149-aqe-off.md`；原发布物不覆盖。
