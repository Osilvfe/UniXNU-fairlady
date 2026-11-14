# Run136：FW ready超时的厂商顺序核对与复位前现场

## 14:16实测补记

六行HUD完整记录 `GMUB s=4/75 fw=0 b=1141516 fs=408/0 va=4000 sy=70063 ao=0 rst=1`。
b按01/14/15/16顺序推进，已证明CM3实际执行并完成bootstrap缓存操作；FSR.PF和FSYNR.PNU/IND表明
在IOVA4000发生level3特权指令读权限故障。167页数据翻译通过不等于指令翻译通过。
时钟先行本身未消除超时。旧PTE虽已清PXN/UXN，但缺ArmSmmu4KPrivileged、AP01，
而厂商内核块使用IOMMU_READ|WRITE|PRIV；[Run137](run137-gmu-privileged.md)修该差异，保留数据区NX，
并在释放前要求167个数据/138个特权指令ECATS都通过。硬件是否接受新权限仍待实测，不用模型结果冒充。
原始证据 `patches/run136/hardware-20261104-1416.json`；原镜像/快照不覆盖。下文保留发布时分析。

更新：2026-11-04。实机超时根因尚未确认，本轮对齐已知顺序并保留缺失证据。

Run135实机已越过AO/冷配置并完成CM3释放写入/回读0，但FW ready等待100ms超时；
最后rst1是失败后的重新复位，不代表从未释放。尚未开始HFI，超时根因仍未确认。

## 合并推进的改动

1. 对照同版 `gen8_gmu_first_boot`：CX上电 → ARC floor → 原Run132完整时钟配置 →
   安全CX/init9和timer → TCM装载 → DDR/SID5/HFI内存 → 完整冷配置/释放/等待/HFI。
   旧版完整时钟配置在安全初始化和固件装载之后；现在对齐厂商先后关系。
   ARC前置用于满足时钟电压要求，仍保留floor、不降票；PLL/RCG算法源码不变。
   **这项顺序差异还不能认定为FW超时根因，不把一次重新排序当作已修复实机启动。**
2. 装载后逐字回读全部143个TCM payload word，不再只核对首字和版本。
   内部任一字损坏/不可读均返回装载错误4，拒绝进入启动。
3. 任何释放后失败，重新assert CM3之前先保存固件原生滚动标记、AO状态、
   当前SMMU context FSR/FAR/FSYNR和global FSR。只读、不清fault、不resume、不改GIC；
   保存后才复位，避免失败原因随复位丢失。无新线程、无自动重试、不延长超时。
4. 仍六行HUD。FW阶段失败时用标记/翻译现场替代尚无意义的HFI字段；
   成功及后续HFI错误保留原ACK/data/error格式。已完成的时钟摘要不再遮住后续CX/装载失败。

## A840参考核对

2026-11-04联网确认用户指定的 `zg7681/NativeAdreno-myron` 的 `a8xx` 仍为
`5bbeb3b8d049a637a595090319835a49e58a8b56`；也查看了main的26220f1。
该分支提供A840 ring/CP/IRQ/timer适配，但完整GMU启动仍为A740路线。
本轮继续复用这些A8xx组件回归，不移植不匹配的A740 RSC/PDC常量；
冷启动顺序以本机Gen8.2.1同版厂商提交d447f713为准。来源与边界见 `patches/run136/boot-source.json`。

## 镜像与观察

```text
artifacts/current/run136/UniXNU-fairlady-run136-gmu-vendor-order-boot.img
90,505,216 bytes
SHA256 e064db48556e345d35d00757e1515c45ca00e030b40f605d0632872e7ce72dee
```

成功仍要求：
```text
GMUM E=3 n=11 pg=167 cb=<bank> hw=167/167 sid=5 on=1
GMUB s=7/0 fw=100 h=1 ack=1 d=<raw> e=0 rst=0 at=<address> v=<raw>
```

如果FW阶段仍失败，**拍完整GMUB这一行，连同GMUM即可**，无需视频或长等：
```text
GMUB s=4/75 fw=0 b=<raw> fs=<CB>/<global> va=<IOVA> sy=<raw> ao=<raw> rst=1
```

- b为固件自身DTCM10007fdc的滚动标记，旧值左移8位再加阶段；最末字节最新。
  原始复位入口01；bootstrap缓存操作14/15、完成16；NMI03、HardFault04（均十六进制）。
  通过真实未修改固件指令/常量验证；不是主机填的成功标记。ffffffff可能未更新或不可读，不当执行证明。
- fs为context/global故障原值，va是64位故障地址，sy是FSYNR，ao是AO状态，全部在复位前保存。
  有值才据此判断翻译/权限/总线等故障，不能预先断言DDR或缓存就是根因。
- rst1仍是失败后隔离；HFI阶段失败保留原ack/d/e，错误70–85见 `patches/run133/README.md`。

ASan/UBSan覆盖全143字/内部损坏、先快照后复位（模型模拟复位销毁现场）、零释放不快照、
64位FAR、失败HUD及后续HFI错误字段保留。NC ARM64 Mach-O/实际IR、全冷启动/ACK、
AO逐位拒绝、触控/UFS/panic/PLL回归保持。构建为完整源码relink/prelink，正确Run36链已核验。

```sh
python3 patches/run136/build.py
python3 patches/run136/test.py
python3 patches/run136/hardware-audit.py
python3 patches/run136/gpu-reference.py
python3 drivers/BootProgress/Test/early-alignment.py out/current/run136/build/fairlady/kernel/kernel.macho --report out/current/run136/analysis/early-source-alignment.json
python3 drivers/BootProgress/Test/early-alignment.py out/current/run136/prelink/kernel.prelinked.macho --report out/current/run136/analysis/early-prelink-alignment.json
python3 patches/run136/verify.py
python3 patches/run136/snapshot.py
```

只换boot，不重刷21H461根盘；4GiB/1GiB RAM Data、cpus=1、208项var及物理盘写入关闭保持。
仍缺完整HFI perf/bw/feature/core-start、新AP DDR floor、secure SQE/AQE/CP提交及GPU加速；
无真实SEP/数据加密，运行资格false。本地通过、实机待测，未操作手机。
Run135证据在 `patches/run135/hardware-20261104-1347.json`，原镜像/快照不覆盖。
源码入口：`patches/run136/README.md`。
