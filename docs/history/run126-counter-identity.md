# Run126：真实计数器指令与PMIC成对身份

更新：2026-11-03。离线通过、实机待测；未操作手机。

## 14:56 实机结果

`TOUCH T1/05 ATTN r=0 v=1 n=0 f=0 c=0 b=1f e=0 x=0 y=0`：AVDD、初始化和HID绑定通过，
目前仅证明等ATTN，没有真实触点或持续触控验收。后继触控源码保持不变。
`GMUCX FAIL s=3/27 q=0/1 r=0/0 calls=2 irq=0 reset=1`：CPU计数单调检查与播种完成。
复核厂商gen8_read_alwayson和gen8_reg.h：实时AO为GMUCX words0x1f840/1，不是播种words0x27880/1。
本轮推进检查读错接口，旧宿主模型也把seed/live混为一组；不能据错误27确认真实AO停摆。
[Run127](run127-timer-readback.md)只修读回地址、分离模型并复现旧版假失败，保留真正冻结时的拒绝。
证据见 `patches/run126/hardware-20261103-1456.json`；以下保留发布时设计，原镜像/快照不改。

## 实机输入

`patches/run125/hardware-20261103-1441.json`：

```text
TOUCH T0/00 AVDD r=ffffffed v=115 n=0 f=0 c=0 b=0 e=0 x=0 y=0
GMUCX FAIL s=3/26 q=0/1 r=0/0 calls=2 irq=0 reset=1
```

安全CX服务查询和init9均成功，无SCM interrupted恢复。timer校准检查失败发生在固件上传之前，
因而没有再次运行DDR/HFI准备，不是Run124已验证的162页链路退步。

## 确认的GPU根因

对**实际Run125 GmuCx.o**反汇编，发现只有ISB，没有CNTPCT_EL0 MRS。
Mach-O AArch64汇编把分号当作行内注释：`isb; mrs %0, cntpct_el0` 后半句没有进入机器码，
而C++仍认为asm已写输出寄存器，产生未赋值counter。错误26不证明硬件倒退，不能通过放宽单调检查处理。

Run126仅把分隔改为换行/tab，保留CPU计数单调检查、16样本校准、真实CX timer推进验证和原中断状态恢复。
`counter-assembly.py` 用同一目标工具链编译独立反例/正例：分号版本0条MRS，换行版本1条MRS。
同时要求原Run125对象0条、实际Run126对象至少4条MRS，并固定二者对象哈希。
它进入host test与最终verify，补齐宿主MMIO模型不执行ARM64汇编的验证缺口。

## 触控身份：修正过早结论

Run124的v1001和Run125的v0115不一致。厂商legacy1/9布局正确，但两次单字节split读取不能证明硬件确为subtype1。
本轮不继续放宽白名单，也不宣称已确定底层不一致原因。

匹配15T内核 `fc30e54174d254ff7f33622a9278e4435f6718d2` 的spmi-pmic-arb.c支持EXT_READL多字节事务：
offset4、byte-count-minus-one1，一次RDATA0低字节为TYPE、次字节为SUBTYPE。原文/hash见 `identity-source.json`。
对同一唯一/owner匹配的GPIO9 APID，要求连续两次成对身份一致，最多四次事务；
不一致返回-11，稳定但无效type/subtype仍返回-19，denied/failure/dropped/timeout保留原错误。
身份失败前不执行PMIC配置写；观察器CMD写是必要读请求，不算GPIO配置写。
legacy/modern布局、唯一APID、owner、写后回读、1.8V供电和GPIOC拒绝不变。

这是成对读取与稳定性防护，**不是已证明修复了底层SPMI故障**；若仍停在AVDD，保留完整r/v继续分析。
ASan/UBSan覆盖首次不一致后稳定、四次交替拒绝、稳定无效拒绝、错误/超时不写配置及原GPIO布局。

## 保持与验收

HUD仍六行，无新增热路径输出。预期：

```text
GMUM E=3 n=9 pg=162 cb=<bank> hw=162/162 sid=5 on=1
GMUCX s=4/0 q=0/1 r=0/<reply> t=1 hz=<frequency> clk=<gmu>/<hub> reset=1
```

成功要求s=4/0、t1/reset1以及全162页。失败拍完整GMUCX和TOUCH行；irq仍指SCM恢复次数。
AVDD r=fffffff5为身份不稳定，r=ffffffed为稳定无效身份；越过AVDD后继续看c/x/y，n/f不等于有效触点。
真实timer仍不推进会保留错误27，不伪造成功。未编程GMU/HUB频率/corner/DDR带宽，CM3保持复位，不执行固件/HFI。

运行完整host tests、真实对象汇编回归、硬件来源审计、A8xx参考回归、源码/预链接early-alignment和镜像verify。
正确Run36 shim/UEFI/DTB、21H461根盘、ADT/trust/208项var、显示/实体键/密钥库archive保持。
4GiB RAM/1GiB RAM Data、cpus=1和物理盘写入关闭不变，RAM Data重启丢失，无真实SEP/数据加密。
运行资格仍false，旧Run113–125快照及Run124/125镜像哈希核验，不覆盖旧发布物。

## 产物

```text
artifacts/current/run126/UniXNU-fairlady-run126-counter-identity-boot.img
90,501,120 bytes
SHA256 c05142142a85fbfeb8f87cd7072064f4529dcd4842777a5828c311296ab52df3
```

只换boot，无需重刷根盘。后续仍需频率/电压角、带宽及完整Gen8 boot前置，再释放CM3、验证固件启动和HFI。
