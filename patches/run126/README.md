# Run126：真实计数器指令与成对PMIC身份

Run125实机确认安全CX query/init9成功；错误26来自Mach-O把 `isb; mrs` 的分号之后当作注释，
实际对象没有CNTPCT MRS，不能据此认定硬件counter倒退。
Run126使用换行分隔，保留真实timer/单调检查，并验证实际对象及正/负目标编译探针。

触控v1001/v0115不一致，之前据前者认定物理legacy subtype1不充分。
本轮按匹配厂商SPMI协议，一次读取TYPE/SUBTYPE两字节，连续两次一致才按原白名单配置，最多四次。
无效/不稳定身份仍拒绝写配置；不宣称底层SPMI不一致或持续触控已经修复。

镜像：`artifacts/current/run126/UniXNU-fairlady-run126-counter-identity-boot.img`
90,501,120 bytes；SHA256 `c05142142a85fbfeb8f87cd7072064f4529dcd4842777a5828c311296ab52df3`。

```text
GMUM E=3 n=9 pg=162 cb=<bank> hw=162/162 sid=5 on=1
GMUCX s=4/0 q=0/1 r=0/<reply> t=1 hz=<frequency> clk=<gmu>/<hub> reset=1
```

成功看s=4/0、t1/reset1及全162页，失败拍完整GMUCX和TOUCH。
AVDD r=fffffff5为身份不稳定，ffffffed为稳定无效身份；越过后再看真实触点c/x/y。
HUD仍六行，无新增刷屏。**仍未设置GMU/HUB频率/corner/DDR带宽，不释放CM3、不执行固件/HFI，无GPU加速。**

```sh
python3 patches/run126/build.py
python3 patches/run126/test.py
python3 patches/run126/hardware-audit.py
python3 patches/run126/gpu-reference.py
python3 drivers/BootProgress/Test/early-alignment.py out/current/run126/build/fairlady/kernel/kernel.macho --report out/current/run126/analysis/early-source-alignment.json
python3 drivers/BootProgress/Test/early-alignment.py out/current/run126/prelink/kernel.prelinked.macho --report out/current/run126/analysis/early-prelink-alignment.json
python3 patches/run126/verify.py
python3 patches/run126/snapshot.py
```

build和snapshot拒绝覆盖旧产物。host test自动执行 `counter-assembly.py`，检查真实对象中的MRS，
ASan/UBSan覆盖成对身份稳定/拒绝/超时、原GPIO布局和触控/UFS/162页/HFI/HUD/panic。
来源/hash见 `identity-source.json`、`cx-source.json` 及原HFI/QTB记录。
只换boot，无需重刷根盘。正确Run36固件链、21H461、4GiB RAM/1GiB RAM Data、cpus=1和208项var不变。
物理盘写入关闭，无真实SEP/数据加密；运行资格仍false。离线通过、实机待测，未操作手机。
完整记录：`docs/history/run126-counter-identity.md`。

## 2026-11-03 14:56 实机回报

触控 `T1/05 ATTN r=0 v=1 ... b=1f`，已越过AVDD、初始化并绑定；尚无真实触点报告。
GPU `s=3/27 q=0/1 r=0/0 calls=2 irq=0 reset=1`：CPU单调检查及播种已过，推进检查失败。
厂商gen8_read_alwayson读取GMUCX_AO_COUNTER words0x1f840/1，旧代码误读播种的GPU_CX_MISC words0x27880/1。
Run127只改读回地址，保留播种/真实推进检查；模型也区分两接口，并复现旧版假失败。
证据见 `hardware-20261103-1456.json`，原镜像和原源码快照不变，触控源码不再改动。
