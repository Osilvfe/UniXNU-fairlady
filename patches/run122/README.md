# Run122：QTB500 专用 ECATS

Run121 已实机选中 bank20 并完成 context 配置/使能/清理，停在旧 ARM TBU 预检。
本板 DTB 明确含 `qcom,qtb500`；匹配 SM8850 厂商驱动为它选择另一组寄存器。
本轮改用 0x410/0x418 fence、0x430..0x440 输入、0x448 trigger、0x450 DONE、0x458 输出；
所有访问为64位，禁止旧 ARM TBU 0x0..0x30 访问。没有放宽旧接口的忙闲检查来绕过错误。

镜像：`artifacts/current/run122/UniXNU-fairlady-run122-gmu-qtb500-boot.img`
90,497,024 bytes；SHA256 `cd4fc09a878da0430ed61cd9b7641a9d8990d1e90efd1ff932f2e46db31afa6a`。

成功：`GPU A840 gmu-qtb500 fw=4/4` 与 `GMUM E=3 n=7 pg=142 cb=<bank> hw=142/142 off=1`。
E=3 专指 QTB500。失败拍完整 GMUM 行，`f=请求/应答`、`t=触发值`、`st=状态`、`p=原始输出`；
这些是错误现场，off=1 才表示后续清理确认成功。保持六行 HUD。

```sh
python3 patches/run122/build.py
python3 patches/run122/test.py
python3 patches/run122/hardware-audit.py
python3 patches/run122/gpu-reference.py
python3 drivers/BootProgress/Test/early-alignment.py out/current/run122/build/fairlady/kernel/kernel.macho --report out/current/run122/analysis/early-source-alignment.json
python3 drivers/BootProgress/Test/early-alignment.py out/current/run122/prelink/kernel.prelinked.macho --report out/current/run122/analysis/early-prelink-alignment.json
python3 patches/run122/verify.py
python3 patches/run122/snapshot.py
```

来源与固定提交/哈希见 `qtb500-source.json`，厂商原文只读参考、不编译。
回归覆盖旧接口误拒绝的模型复现、64位fence、DONE置1完成、完整PA比较、忙闲保护、超时/故障与恢复；
原 bank 保护、触控、UFS、六行 HUD 和 panic 回归继续执行。
仅更换 boot，无需重刷根盘。Run36固件链、21H461根盘、4GiB RAM/1GiB RAM Data均不变。
离线通过、实机待测；未操作手机，未启动 GMU/HFI，未启用 GPU 加速，五项运行资格仍为 false。
完整记录：`docs/history/run122-gmu-qtb500.md`。

实机补记：`hardware-20261102-2346.json` 确认fence/临时SID5路由/一次非fault转换及清理通过，
停在 `s=4/9 st=1 p=8cc967000000 off=1`。遗漏了上游FIELD_GET的右移12位，宿主模型也误用未编码PA。
后继Run123修正解码与模型；照片未打印实际expected PA，不能提前宣称142页已通过。
