# Run198：上游对照／三源驻留缓存

固定最新AdrenoMetal/Adreno740/GopFramebuffer参考，保留3个源＋GOP，准备64MiB GPU低VA/34页表；新descriptor必须经标准pin完整核对PA/属性/bias/几何才复用旧绑定，LRU仅淘汰已完成源，缓存维护按物理范围只做一次。不放宽图审计/双context同步，不套A740 coherent或early-retire，不扩公开用户资源权限。

`python patches/run198/build.py`执行10对象源码编译、ASan/UBSan生产VM/Frame API与28类worker/原回归、重链、Run36封装和独立拆包；`python patches/run198/audit.py`核对冻结/复用、MMIO屏障和大元数据非内核栈；`python patches/run198/snapshot.py`生成可回读源码归档。发布后禁止覆盖编译源/boot/归档。

产物`artifacts/current/run198/UniXNU-fairlady-run198-gpu-scanout-boot.img`，只换boot。GPUD的r为命中类型/源数（0/1/2与≤3），观察n/ms/t/r/h；性能待手机验证，尚非Metal层合成或60fps。详见`docs/history/run198-surface-cache.md`。
