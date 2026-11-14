# Run168

Run167仍900e，不再将全局高区修正称为待证实的唯一根因。
本版修正RAW通知/等待/失败处理：uncached HFI与doorbell使用DMB有序发布，不在通知后立即全局DSB；
RAW阶段的寄存器/发布/NOTIFY/ACK/BUSY检查点只更新状态，延后同步绘屏；阶段边界、IDLE和最终失败仍可显示。
其他设备控制/页表发布/SCM屏障不变。
等待RAW前、等待期间与idle入口只读采样实际SID0/2/5上下文，锁存第一份FSR/FAR/FSYNR/SID。
pending RAW失败不读GX、不复位CM3、不清fault、不写RESUME或重试，避免未排空DMA时贸然复位。

不改变stall/terminate策略、权限、TTBR1布局、secure归属、固件或签名流程。
不是已证实900e根因或GPU渲染版；GPUF仅在读取真实故障/不可读结果后显示，并区分FORMAT-only、READ、GLOBAL和实际SS。
顺序：test.py、build.py、verify.py、文档/catalog、snapshot.py；不覆盖旧产物，保持正确Run36和六行HUD。
