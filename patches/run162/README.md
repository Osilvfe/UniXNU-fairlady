# Run162：真实安全内存与SID2验收

实现`IOBufferMemoryDescriptor`独立分配、真实SCM64/SHM bridge、
逐页HLOS RW＋CP_PIXEL RO页表共享、319页CSW独占移交，以及独立SID2 stage1上下文。
不是仅补模拟Port；生产源码已用真实XNU SDK编译。

本镜像在该阶段结束，不释放CM3、不写SQE、不启动CP，不发送HFI分配成功回复。
这是安全内存硬件验收，不是GPU加速版本；物理盘写入仍OFF。
CPU显示、触控、panic、六行HUD、21H461根盘和正确Run36 UEFI链保持。

镜像：`artifacts/current/run162/UniXNU-fairlady-run162-secure-memory-boot.img`，90,537,984字节。
SHA256：`1eedc1af2f89ab8d6bb3ae99c9d277c1cfb85b9692b0918aae9501ae28b4a278`。
已完成独立拆包与链接/源哈希校验，尚未实测。

预期末行：
`GPUS READY s=8/0 b=1 pt=T/T data=319 cb=C sid=2 on=1`。
T由实际页表几何决定；C必须是现场选到的空闲bank>=2，不要求恰为2。
失败显示`GPUS STOP s=阶段/错误 ... smc=transport/firmware q=隔离标志`。
只需完整末行及alive是否继续增长；不需要900e dump或密集拍摄。

入口：
- `test.py`：实际生产cpp的21组ASan/UBSan测试，只有IOKit/SMC/MMIO边界替身；使用mprotect禁止移交后CPU访问数据。
- `compile.py`：真实XNU SDK内核对象编译；不执行手机操作。
- `build.py`：从Run160冻结输入增量重编三个对象、完整内核重链接与新boot打包，拒绝覆盖发布镜像。
- `verify.py`：独立验证Run36拼接链、FAT/根盘配对、源文件和链接输入，并检查生产worker不引用GMU/CP启动。
- `snapshot.py`：继承原614文件归档并加入本轮准确源码与验证材料，重开逐字节核验，不覆盖旧归档。

```bash
TMPDIR="$PWD/out" python3 patches/run162/test.py
TMPDIR="$PWD/out" python3 patches/run162/build.py
TMPDIR="$PWD/out" python3 patches/run162/verify.py
```

源码依据复用`patches/run161/sources.json`的14份固定厂商文件；
SID2 ACTLR=0x32b另从实际fairlady DTB核对，不将VMID10填成CBAR VMID或固定CB2。
失败/未完成SMC不回收、不复用页及必要的元数据；本版全部资源有界常驻，不支持热重试。
完整变更与后续ZAP元数据注意事项见`docs/history/run162-secure-memory.md`。
