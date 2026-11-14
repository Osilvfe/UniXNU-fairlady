# Run195：系统Surface映射与pin/cache合同修正

Run194实机接收到首个真实系统帧，但首band完成前参数无效并回退CPU；不是GPU扫描输出成功。证据`../run194/hardware-20261108-1351.json`。

本轮把系统私有descriptor规范化为实际只读kernel map上的标准任务descriptor，保留原map/pin至设备fence；正确处理源页内bias、WB/WT与NC/WCOMB缓存合同、只读重复PA和真实RO GPU PTE。失败保留原阶段/细因/页/属性，不增加HUD行。

构建`python patches/run195/build.py`，审计`audit.py`，归档`snapshot.py`。镜像`artifacts/current/run195/UniXNU-fairlady-run195-gpu-scanout-boot.img`，只换boot。

成功看`GPUD n>0 v=n s=9/0/0 h=0`；失败拍完整GPUD。仍试跑最多64帧后回CPU，未接入Metal层合成，硬件待测。完整边界和错误字段见`docs/history/run195-system-surface.md`。
