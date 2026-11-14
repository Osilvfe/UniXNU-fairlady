# Run197：整帧驻留与单次提交

真实显示源map/pin/PA与GPU绑定缓存，GOP常驻，11个COPY主体组成单583词IB与整帧私有设备fence。稳定源零图变更，换源2次，图变更审计/双context TLB/源RO/失败保留不放宽；不提前退休、不扩权公开用户ABI、不改GMU安全或UFS期限。

`python patches/run197/build.py`执行实际源码编译、ASan/UBSan生产API/worker/原回归、重链、Run36封装和独立拆包验证；`python patches/run197/audit.py`核对冻结/复用源与MMIO屏障；`python patches/run197/snapshot.py`生成可回读源码归档。释放后禁止覆盖编译源码/boot/归档。

产物`artifacts/current/run197/UniXNU-fairlady-run197-gpu-scanout-boot.img`，只换boot。观察GPUD的n/ms/t/r/h；性能硬件待测，仍不是Metal系统层合成或60fps证明。详见`docs/history/run197-resident-scanout.md`。
