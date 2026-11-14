# Run169：异步故障与有界RAW等待

Run168已确认900e；TX=83/1300b83仅是提交前检查点，没有RAW ACK或CP执行证明。

本版修复两项已复现的软件遗漏：RAW等待未检查GMU2HOST bit15的CM3故障，
持续有服务消息时内层循环绕过observer/超时并饿死debug队列。
按固定SM8850原厂HFI定义采样CX/AO状态，每条消息检查健康和期限，每队列每批最多32条。
首个CM3/AO/FW/不可读或SMMU故障立即在原HUD末行显示，并阻止后续TX/阶段标记覆盖。
pending失败不复位、不访问GX、不清fault、不重试或回收内存。

不改stall/terminate策略、SID、TTBR、secure归属、频率、固件、PAS或签名。
旧代码在有限的模拟消息源中可重复绕过1秒期限、CM3位和debug错误；这是软件反例，
不证明Run168实际发生了消息洪泛或CM3异常，也不证明900e根因已解决。

顺序：`test.py`、`build.py`、`verify.py`、更新文档/catalog、`snapshot.py`。
构建器拒绝覆盖已发布boot；保持正确Run36链、21H461根盘、4GiB/1GiB RAM Data和六行HUD。
观察`GMUC CM3/AO/FW/READ`或`GPUF`完整末行，以及是否继续计时/900e；不是GPU渲染版本。
