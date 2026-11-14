# Run176：动态 BO / 双上下文 VM

继承实测 Run175，不覆盖任何旧版源码、测试、boot 或原归档。

- 在激活前预留 64KiB NC BO 池与三页 cached 页表；0x40000000 的 2MiB 下半区只供受控内核资源使用。
- 复用上游 `ArmSmmu4KLivePrepare/LiveAudit` 与物理上半区审计，实际 GPU 页表写入后 PoC 发布。
- 更新时持有原 RAW 单飞锁，确认真实 idle，暂时 halt TBU；对 CB0/ASID0x100 与 CB1/ASID0x101 分别 TLBIALL/TLBSYNC。
- 不改 SID 路由成功路径、不碰 SID2 / trusted / PAS，不开启 LPAC 执行队列、AP ring 或任意用户 PM4。
- 两个独立 16KiB BO 分别映射到同一 IOVA；各四次真实 A2D 填充，验证 B 获得新结果、A 保持、设备 fence 与所有保护区。
- 完成后依次解除引用、撤映射、双上下文同步，再释放句柄；任何不确定失败保留整个池及资源，不重置 CM3 冒充完成。

HUD 仍六行，末行成功预期：`GPUVM s=10/0 n=8/8 A=... B=... ok=1 p=0`，A/B 必须不同。
这是动态资源基础的实机候选，不是用户态 Turnip/Metal、shader/3D 或系统 GPU 呈现已经可用。

构建：`PYTHONDONTWRITEBYTECODE=1 python patches/run176/test.py`，然后 `build.py`、`verify.py`、`snapshot.py`。
镜像：`artifacts/current/run176/UniXNU-fairlady-run176-live-vm-boot.img`。
源码、实测边界、错误码及完整验收见 `docs/history/run176-live-vm.md`。
