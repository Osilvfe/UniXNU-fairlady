# Run171：SMMU MMIO 避免 r31 源寄存器

Run170 实测 C=4328/S=319 后仍进入900e；这些转换通过不是CP执行证明。
固定厂商 arm-smmu.c 明确记录 Qualcomm hypervisor 的 XZR/WZR store 勘误。
旧生产 Mach-O 的普通与安全 SMMU TLBIALL、TBU trigger 清除实际使用 r31。

新增 GpuMmio.h 以读写通用寄存器约束执行原宽度 STR 和原 DSB SY，
普通 SMMU/TBU 与安全平台写入口统一使用；不把有语义的零改成非零，
不改路由、CB/ASID、权限、布局、TLB 操作、固件、频点或签名。
这是有来源且可复现的编译兼容隐患修复，不是已确认的本机900e根因。

test.py 验证旧指令反例及优化编译后的32/64位实际指令、模拟MMIO值/宽度/地址；
另重跑冻结回归。build.py 重编五个对象，完整重链；verify.py 独立拆包、
审核实际两个内存对象的有序store和依赖。最后维护文档/catalog并运行snapshot.py。
原Run170发布物保持；只换boot，21H461根盘和正确Run36链不动。
