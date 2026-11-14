# Run196：持续GPU扫描输出

Run195实机64帧/704band全部通过，达到试跑上限后正常回CPU；证据`../run195/hardware-20261108-1439.json`。本轮取消64帧限制，同时实现原厂/13T的HFI 12位合法回绕、64位主机计数、严格排空/ACK关联、独立32位显示fence与代数耗尽保护，加入有界的提交前Busy等待。

构建`python patches/run196/build.py`；审计`audit.py`；归档`snapshot.py`。镜像`artifacts/current/run196/UniXNU-fairlady-run196-gpu-scanout-boot.img`，只换boot。健康看`GPUD n>64 v=n s=9/0 h=0`，w为HFI回绕次数，ms为worker本次/峰值耗时；静止画面没有新帧时n可不变。

源码/实际生产路径及257连续模拟帧回归不等于硬件通过。原UEFI/ADT/配置/触控/原panic/六行HUD/物理写入OFF/UFS期限保持；尚非Metal层GPU合成。完整边界、参考与失败行见`docs/history/run196-continuous-scanout.md`。
