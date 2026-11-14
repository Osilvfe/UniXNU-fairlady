# Run121：空闲 context bank 筛选修正

Run120 实机停在 `s=4/3 cb=ffffffff`，尚未编程 context 或执行 ECATS。
本轮对照上游 ArmSmmu4K：按 SCTLR.M=0 而非整寄存器全零筛选，仍排除已有翻译路由的 bank；
编程前显式写 SCTLR=0 并验证回读，不能清零则停止。不得抢占启用中的 bank 或重置全局 SMMU。

镜像：`artifacts/current/run121/UniXNU-fairlady-run121-gmu-context-boot.img`

90,497,024 bytes；SHA256 `94b88b6b002056d45047aaffecbc0e18bf2f0dae599ecf99c4f5c214ac9de792`。

预期第五行：`GMUM E=2 n=7 pg=142 cb=<bank> hw=142/142 off=1`。
若仍无 bank，显示 `GMUM CB s=4/3 sc=... scan=检查数/已路由数/已启用数 ctl=最后SCTLR`。
其他失败保留 GMUM FAIL，细节 17 表示编程前清零回读失败，原错误码继续有效。
Run120 照片未记录各 bank SCTLR，不预先认定本轮已修复实机唯一根因。

```sh
python3 patches/run121/build.py
python3 patches/run121/test.py
python3 patches/run121/hardware-audit.py
python3 patches/run121/gpu-reference.py
python3 drivers/BootProgress/Test/early-alignment.py out/current/run121/build/fairlady/kernel/kernel.macho --report out/current/run121/analysis/early-source-alignment.json
python3 drivers/BootProgress/Test/early-alignment.py out/current/run121/prelink/kernel.prelinked.macho --report out/current/run121/analysis/early-prelink-alignment.json
python3 patches/run121/verify.py
python3 patches/run121/snapshot.py
```

上游原文与固定提交哈希见 `context-bank-source.json`、`reference/ArmSmmu4KProgram.c`，只读参考、不编译。
ASan/UBSan 覆盖旧筛选失败复现、非零但停用的 SCTLR、clear-first、已有路由/启用 bank 不受影响，
以及实机 ID 模型中非零停用 SCTLR 下完整 142 页 ECATS 和恢复。
沿用 21H461 根盘、Run36 固件链、4 GiB RAM/1 GiB RAM Data、六行 HUD、触控/显示/panic。
仅更新 boot，无需重刷根盘；离线通过、实机待测，未操作手机、未启动 GMU、未启用 GPU 加速。
五项运行资格仍为 false。完整记录见 `docs/history/run121-gmu-context.md`。

实机补记：`hardware-20261102-2328.json` 确认选中 bank20、context 编程/使能及清理通过，
停在旧 ARM TBU 预检 `s=4/14 e=1 off=1`，尚未改 SID5 路由或执行转换。
匹配厂商源码确认本板为独立 QTB500 接口，后继 Run122 更换寄存器序列，原发布物与快照不变。
