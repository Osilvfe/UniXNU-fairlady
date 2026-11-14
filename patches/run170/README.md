# Run170：实际CPU映射与SID2转换门控

继承Run169实测900e后的全链审查，不宣称找到唯一硬件根因。

在CM3启动前逐页读取arena的CPU AT/PAR：检查实际物理同一性和Device/Normal NC属性；
GPU内存图冻结前再次检查arena以及GMU/GPU/空TTBR0页表的物理同一性。
遵循XNU的IRQ/FIQ屏蔽方式并保存/恢复PAR；不改PTE、缓存属性或物理归属。
安全页表/CSW移交及SID2附着后，在CM3 reset/GX collapsed下验收319页的特权非安全总线数据读转换，
保留原SMR/CB，不重编程stream/context、不读CPU不可访问的安全数据页；归还TBU调试输入和fence。
转换通过仍不是实际secure DMA/XPU许可或CP执行证明。

失败停在CP之前，原末行显示GPUC HOST或GPUS AT；通过后原CP链继续，检查点附C/S真实计数。
不新增HUD行，不修改频点、签名、TSB、普通/安全页表、SQE/RAW/ZAP及pending故障隔离。
正确Run36链、21H461、4GiB/1GiB RAM Data、cpus1/init208/物理写入OFF保持。

顺序：test.py、build.py、verify.py、文档/catalog、snapshot.py。
旧Run169发布物不覆盖；新增生产源码、测试和构建脚本在构建前冻结。
