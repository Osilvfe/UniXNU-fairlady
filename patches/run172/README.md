# Run172：NSH路由与SID1首取指前置

Run171仍900e。新增参考Shad0w23333/UniXNU-OnePlus13T，固定8c1829588f75490093c74d42143305d292c26114。
其Adreno830/docs/ARCHITECTURE.md 4.5.5记载：即使不开LPAC队列，漏SID1会卡SQE THREAD_SYNC，早期轮次甚至整机复位。
这是A830经验，不是SM8850根因证明。本板DT和原厂同样存在gfx3d_lpac/SID1，并总是初始化该context。

按SM8850而非A830的上下文分配：SID0/CB0、SID1/CB1，后者独立ASID、共享不可变普通GPU页表及空TTBR0。
所有页数据/微码指令ECATS完成后才允许CP；拒绝已有SID1匹配、占用CB1或ASID冲突，不强占、不接SID4/7。
LPAC队列、AQE1执行和微码仍不启用，不开启按进程页表切换或改变保护CSW归属。

另按固定厂商arm-smmu_write_s2cr的SHCFG_NSH=3，修正SID0/1/2/5自有路由为0x300|bank，阻断为0x20300。
旧实现只写bank，实际SHCFG=0；不能因为ECATS通过就忽略真实总线属性差异。
所有writer、retained-route和SecureReady/probe读回合同一起修改；恢复仍保留原始foreign路由字节。

原六行HUD末行新增L=1（SID1验收完成）；GPUL显示SID1前置失败。保留C/S和不可变首错，故障观察扩至四个SID。
无硬件根因或GPU执行证明。正确Run36/21H461、4GiB/1GiB RAM Data、cpus1/init208、物理写入OFF不变。
