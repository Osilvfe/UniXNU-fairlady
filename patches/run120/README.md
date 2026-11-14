# Run120：Qcom TBU ECATS

Run119 的实机 ID0=4c017e18（ATOSNS=1）不能执行通用 ATS1PR。
本轮接入上游 Qcom TBU ECATS，用临时的精确 SID5 路由逐页验证 142 页 DDR 转换，
测试结束恢复原 SMR/S2CR、TBU，并关闭 context。CM3 保持复位。

镜像：`artifacts/current/run120/UniXNU-fairlady-run120-gmu-ecats-boot.img`

90,497,024 bytes；SHA256 `0375836c9210e056491642d1d6fe89e6a19ff73445aef9ab882587e8034a1d52`。

预期第五行：`GMUM E=2 n=7 pg=142 cb=<bank> hw=142/142 off=1`。
失败时保留完整 `s/sc/cb/e/st/p/off`；错误码见 `docs/history/run120-gmu-ecats.md`。

```sh
python patches/run120/build.py
python patches/run120/test.py
python patches/run120/hardware-audit.py
python patches/run120/gpu-reference.py
python drivers/BootProgress/Test/early-alignment.py out/current/run120/build/fairlady/kernel/kernel.macho --report out/current/run120/analysis/early-source-alignment.json
python drivers/BootProgress/Test/early-alignment.py out/current/run120/prelink/kernel.prelinked.macho --report out/current/run120/analysis/early-prelink-alignment.json
python patches/run120/verify.py
python patches/run120/snapshot.py
```

离线通过；2026-11-02 实机停在 `s=4/3 cb=ffffffff`，尚未编程 context 或执行 ECATS。
证据见 `hardware-20261102-2310.json`；后继 Run121 修正过严的 SCTLR 全零筛选，
该照片尚不能证明所有 bank 被拒绝的具体原因。源码参考保存在 reference/，只读参考，不编译进内核。
本轮没有操作手机，五项运行资格仍为 false。
