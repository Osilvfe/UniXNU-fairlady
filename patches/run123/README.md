# Run123：QTB500 PA 字段解码

Run122 实机已有fence应答、DONE=1、非fault输出及完整清理，停在软件地址比较。
根因是遗漏上游 `FIELD_GET(bits63:12)` 的右移12位；宿主模型同样误用未编码PA，掩盖了该缺陷。
本轮同时修正源码解码与模型编码，不修改真实页表、权限、IOVA、SID5路由和硬件序列。

镜像：`artifacts/current/run123/UniXNU-fairlady-run123-gmu-qtb500-pa-boot.img`
90,497,024 bytes；SHA256 `6242806fa6b9dea8923123c22f6528e2d32636a704ff03da5d0262ead7cbee25`。

成功仍为 `GMUM E=3 n=7 pg=142 cb=<bank> hw=142/142 off=1`。
若地址仍不符，单行显示 `GMUM PA ... va=... raw=... got=... want=... off=...`，不增加HUD行数。
raw为原始OUTFLD0，got为字段解码后的PA，want为真实分配PA；不假定照片解码结果必然等于want。

```sh
python3 patches/run123/build.py
python3 patches/run123/test.py
python3 patches/run123/hardware-audit.py
python3 patches/run123/gpu-reference.py
python3 drivers/BootProgress/Test/early-alignment.py out/current/run123/build/fairlady/kernel/kernel.macho --report out/current/run123/analysis/early-source-alignment.json
python3 drivers/BootProgress/Test/early-alignment.py out/current/run123/prelink/kernel.prelinked.macho --report out/current/run123/analysis/early-prelink-alignment.json
python3 patches/run123/verify.py
python3 patches/run123/snapshot.py
```

ASan/UBSan覆盖旧比较错误复现、照片原始值、正确编码的142页、错误PA/高位不符、恢复与原有回归。
上游固定文件哈希不变，字段提取语义见 `qtb500-source.json`；参考源码不编译。
只更换boot，无需重刷根盘；正确Run36固件链、21H461根盘、4GiB RAM/1GiB RAM Data均不变。
离线通过、实机待测；未操作手机，未启动GMU/HFI或GPU加速，运行资格仍为false。
完整记录：`docs/history/run123-qtb500-pa.md`。

2026-11-03实机：`hardware-20261103-1153.json`确认 `hw=142/142 off=1`，全部142页地址匹配与清理通过。
后继Run124准备Gen8日志/HFI及常驻SID5映射，仍不启动CM3；原镜像和快照不变。
