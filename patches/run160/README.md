# Run160：未确认零读回＋真实只读快照

Run159实际ret1、ctl0/0、n0、fs400，用户确认继续计时；
116由本地未经证实的“必须读回2”检查触发，并随后复位GMU，不是900e证据。

- 仍仅写SQE控制2一次；不启用CP、不发首包、不进入ZAP。
- 读回0单独标为未确认117/OBS2，绝不当HALT或执行成功。
- 保留真实故障/不可读/失去许可拒绝，1秒观察后只读GPU CB0 FSR及GMU reset。
- 正常OBS2不复位GMU，末行显示实际fs；0x400仅FORMAT，不是fault。
- ASan/UBSan对照旧观察器复现116，新版同输入117且不复位；完整主机回归通过。

镜像：`artifacts/current/run160/UniXNU-fairlady-run160-sqe-readback-boot.img`
90,533,888字节；SHA256：
`c382b942359cfbccd8680eab3a4e373c2971f718b78bf3860cb457ecb56e6ca0`。

预期`GPUQ OBS2 36/117 ret=1 ctl=0/0 wp=0 B=2 n=... fs=400`，观察后续约20秒alive。
只换boot，根盘和正确Run36链不动；六行HUD/物理写入OFF/CPU显示等保持。
这是纠正提前拒绝和采样，不是SQE启用900e修复；实机待测，未操作手机。
说明：`docs/history/run160-sqe-readback.md`。
