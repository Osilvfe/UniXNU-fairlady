# Run156：空 ring 的 SQE 启用隔离

Run155 实测 B=2，两组 AP 总线请求完成后仍进入900e；没有首次 CP 完成证据。
本轮保持同一前置配置，只把 SQE 启用与首包/WPTR 提交分开，避免继续盲改寄存器。

- 仍使用本板AP底票、原HFI四ACK/BW1、页表/IOVA、固件、OOB、寄存器和安全配置。
- 在原AP ring准备完成且RPTR/WPTR与完成页均为0后，只写SQE_CNTL=1。
- SQE store及barrier返回后才记SQE-RET；不发布CP包、不写非0 WPTR、不进入ZAP。
- 只通过AO/SMMU观察200ms，完成后受控HOLD；持有OOB/底票/backing，不假报GPU成功。
- 保留六行HUD：GPUQ HOLD/FAIL、ret、wp、B、mon、fs、cp、rst；未知wp为ffffffff。

镜像：`artifacts/current/run156/UniXNU-fairlady-run156-sqe-isolate-boot.img`
90,533,888字节；SHA256：
`b7d3deab59fb17fa74818f79d68c8ed5074d490f41114ccab5167eb7092473eb`。

这是一版区分故障范围的诊断镜像，不会进行GPU渲染，也不应期待s30或cp1。
HOLD稳定只证明该空ring条件下未复现；ret1不是取指完成或故障PC。
旧CP完整路径保留为主机回归代码，但不在本版生产路径执行。
只换boot，Run36 UEFI/21H461根盘及CPU显示/触控/panic不变。见`docs/history/run156-sqe-isolate.md`。
