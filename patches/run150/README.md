# Run150：独立 AP ring/CP 候选

2026-11-05实测补记：用户报告900e，最后屏幕为s25/W=3d02054/v1（CP_SQE_CNTL写前点）。
无首WPTR、CP或ZAP完成证明；最后绘制点不是故障PC。此版不再建议无改动重复测试。
后续源码修复见../run151/及docs/history/run151-pre-sqe.md；原镜像及发布归档不覆盖。

参考13T已经成功的旧AP链，不将同日待测standalone集成当作成功基线。
生产配置不发送HWSCHED1、KPROF16、AQE29；PERF/BW/CORE/START四ACK及AP软件配置一致才进入GPU。
CP命令改由实际NativeAdrenoRing/A8xx提交，不经HFI RAW131；旧HWSCHED分支仅留作对照回归。

- 自有8KiB对齐ring与独立4KiB RPTR/timestamp页，RW/NX；最终sentinel另占原有页。
- 先绑定BR/BV RPTR、ring，设置SQE/AQE0微码及CP_SQE_CNTL，再发CP init。
- 每次等待真实GPU timestamp，不能用WPTR写成或HFI ACK代替完成。
- 保留CP aperture、OOB/GX/AHB租约、签名PAS13/ZAP、unsecure切换及GPU写回47505538。
- pending只查AO/SMMU和uncached完成页；失败不读GX、不重试、不释放不确定资源。
- 仍用本板SID0；SID1在15T DTS为LPAC，不能照抄13T的SID0+1接线。

镜像：`artifacts/current/run150/UniXNU-fairlady-run150-ap-ring-boot.img`
90,529,792字节，SHA256：
`61ef9995cc21d094f61648e33fe9855323242780b3e2d31f15098e38df657763`。

AP专项ASan/UBSan覆盖真实NativeAdrenoRing和生产doorbell、四ACK/256队列位置、
三次timestamp与独立sentinel、超时/错误完成/掉电/secure和混合配置拒绝；完整主机回归也通过。
冷Gen8.2.1固件是否接受此AP路线仍待实机，不能据主机测试认定900e已修复或GPU渲染已可用。

观察GMUB能否到s12/0、ack4、rst0；成功执行应为GPUX s30/0、cp1、zap1、fence47505538。
s25/106是ring/SQE准备失败，s26/107是CP/timestamp未通过；保留完整最后六行即可。
s26/W=3d0201c表示AP WPTR写前记录，不是原来的HFI doorbell，也不是故障PC。

只换boot；正确Run36 UEFI/shim/DTB、21H461根盘、4GiB/1GiB RAM Data、cpus=1、
208项var、物理盘写入OFF、CPU显示/触控/panic与资格false不变。不操作手机，不采集900e。
来源及验证详见`docs/history/run150-ap-ring.md`、`ap-ring-test.py`。
