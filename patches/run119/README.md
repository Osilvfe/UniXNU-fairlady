# Run119：GMU DDR 与硬件地址转换

实机更新：SMMU ID=4c017e18/40000015/5511，cl=1，s=4/1，停在 ATOSNS 能力检查。
未编程 context；off=0 为初始值。证据见 `hardware-20261102-2237.json`，后续为 Run120 ECATS。

Run118 实机 TCM 写入/回读通过（`m=3`）。本轮为固件预分配 7 段 DDR、142 个 4K 页，
复制 113288 字节代码载荷，用上游 ArmSmmu4K 建表，并在 GPU 专用 SMMU 的空闲 bank
逐页执行硬件 ATS/PAR 校验；完成后关闭 bank。CM3 保持复位，SID 5 路由尚未接入。

镜像：`artifacts/current/run119/UniXNU-fairlady-run119-gmu-ddr-test-boot.img`

90,492,928 bytes；SHA256 `86376d71a2665225ec59306433fd191a5bd0c4a91839a4262fef17d4014dc753`。

预期第五行：`GMUM n=7 pg=142 cp=113288 cb=<bank> at=142/142 off=1`。
HUD 保持六行；完整阶段/错误码见 `docs/history/run119-gmu-ddr.md`。

```sh
python patches/run119/build.py
python patches/run119/test.py
python patches/run119/hardware-audit.py
python patches/run119/gpu-reference.py
python drivers/BootProgress/Test/early-alignment.py out/current/run119/build/fairlady/kernel/kernel.macho --report out/current/run119/analysis/early-source-alignment.json
python drivers/BootProgress/Test/early-alignment.py out/current/run119/prelink/kernel.prelinked.macho --report out/current/run119/analysis/early-prelink-alignment.json
python patches/run119/verify.py
python patches/run119/snapshot.py
```

离线通过、实机待测；本轮未操作手机，五项运行资格仍为 false。
