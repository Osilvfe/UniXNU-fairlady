# Run194：真实系统帧GPU扫描输出试跑

实测Run193纹理/Alpha合成已通过；本轮接入实际显示后端的descriptor→GPU COPY→GOP→原swap退休，不再只增加测试色块。

`GpuScanout.cpp`异步线程保留真实系统Surface，`GpuScanoutPlan.h`按256行分band，复用原53词纹理IB/双CB映射/private guard与fence；前两帧全像素核对，之后分band采样，CPU不复制成功帧。最多64帧试跑后正常回原CPU路径，未接入Metal/Turnip层合成。

构建`python patches/run194/build.py`；审计`audit.py`；归档`snapshot.py`。完整合同、失败/保留语义与HUD含义见`docs/history/run194-gpu-scanout.md`。

只换`artifacts/current/run194/UniXNU-fairlady-run194-gpu-scanout-boot.img`，不刷根盘或操作分区。成功看`GPUD n>0 v=n s=9/0 hold=0`及真实系统画面；64帧后回CPU是预期。原UEFI/身份/RAM Data/触控/六行HUD/原panic排版/物理写入OFF和UFS期限保持。硬件待测。
