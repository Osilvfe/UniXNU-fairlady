# Run125：安全CX/timer前置与触控legacy GPIO

更新：2026-11-03。发布时离线通过、实机待测；实测更新见下文，构建端未操作手机。

## 14:41实机结果与结论修正

`GMUCX FAIL s=3/26 q=0/1 r=0/0 calls=2 irq=0 reset=1`：SCM服务可用，init9已成功，无需恢复调用。
错误26来自timer校准的单调检查；本轮在上传固件之前停止，不能据此判定旧TCM/DDR链退步。
复查实际GmuCx.o发现**没有CNTPCT_EL0读取指令**：Apple Mach-O AArch64汇编中分号是注释分隔，
`isb; mrs` 只生成ISB，asm声明的输出寄存器却未被赋值。因而本轮不证明物理counter倒退。
后继[Run126](run126-counter-identity.md)改为换行，增加实际对象指令检查及正/负目标工具链探针，补上宿主模型未覆盖的缺口。
触控v0115与Run124 v1001不一致；旧式GPIO源码布局本身成立，但**实机确为subtype1的推断不成立**。
Run126先用同一事务成对读取TYPE/SUBTYPE并要求连续两次一致；仍保持身份/owner/回读拒绝，不把不一致当作可绕过错误。
底层身份读数为何不一致仍待验证，不宣称本轮已恢复触控。证据：`patches/run125/hardware-20261103-1441.json`。
以下保留发布时设计与离线结论；旧镜像与旧快照不改，构建端未操作手机。

## Run124实机结论

`patches/run124/hardware-20261103-1356.json`：全162页匹配、bank20/SID5常驻，HFI/log指针回读通过，CM3 reset1。
这完成了内存准备，不证明GMU执行或HFI通信。照片同时显示触控 `AVDD r=ffffffed v=1001`。

## 源码依据

参考原文及SHA256固定在 `patches/run125/cx-source.json` 和 `reference/`，仅参考、不编译进内核。
图形源码为15T分支 `d447f713d6403f707a2910383495f4ada98cfa4d`；
SCM和PMIC GPIO为同机型内核 `fc30e54174d254ff7f33622a9278e4435f6718d2`。
重新取得的adreno_gen8.c/adreno_gen8_gmu.c与NativeAdreno-fairlady保存的Gen8厂商副本逐字节一致。
上游AdrenoFirmware仍不支持此Gen8启动契约，不调用A6xx/A7xx启动器。

## 触控根因修复

旧代码只接受modern subtype0x10..0x15，拒绝照片中type0x10/subtype1，返回-19（ffffffed）。
厂商pinctrl-spmi-gpio.c说明subtype1/9分别为legacy4/8通道GPIO，不能只放宽过滤后沿用现代布局：

- legacy MODE_CTL +0x40：方向在bit4，输出值在bit0，mask0x7f/value0x11。
- legacy DIG_IN_CTL +0x43只更新低四位，保留无关位；不写modern DIG_OUT_SOURCE_CTL +0x44。
- modern路径不变；GPIOC subtype5/13仍拒绝，不能把其缓冲能力当普通GPIO。
- 保留GPIO9/SID3/peripheral0x90、唯一APID、owner、供电电压和写后回读约束；不刷触控固件。

这是AVDD初始化修复，尚不证明持续触控已经恢复。

## GPU前置实现

在CX域/分支上电之后、TCM上传和DDR/HFI准备之前执行：

1. 确认CM3 reset=1，再通过SCM INFO查询GPU初始化服务。
2. 使用SMCCC **standard64 SiP**，非fastcall。query fn=0x42000601，arg=0x02002801；
   init fn=0x42002801，arginfo=1、arg=9，仅ALWAYS bit0和TSENSE bit3，不启用BCL/CLX/ACD。
3. Qualcomm interrupted返回r0=1时用x0=1恢复，每次还原原参数并保留返回x6；每个请求最多32次。
   unsupported/error/busy/waitqueue均停止，不伪造成功。保留r0/r1原值供HUD核对。
4. 再次确认reset1，按Gen8的16样本延迟校准，使用CNTPCT_EL0写CX timer。
   仅采样/写timer时临时关闭中断，并恢复原状态；拒绝无效频率、倒退CPU计数和不推进的CX timer。
5. 再次确认reset1，仅读取GPUCC的GMU/HUB RCG配置，供下一步频率/电源投票移植。

GMU映射0x03d37000/0x68000；timer相对偏移0x67200/0x67204，reset偏移0x47000。
GPUCC映射0x03d90000/0x9800；GMU/HUB RCG配置偏移0x931c/0x93f4。
失败只停止GPU准备线程；显示、触控继续独立启动。本轮不释放CM3、不启动HFI、不发送命令。
尚未编程GMU/HUB频率、电压角或DDR带宽，仅读配置不等于频率达标。

## HUD验收

```text
GMUM E=3 n=9 pg=162 cb=<bank> hw=162/162 sid=5 on=1
GMUCX s=4/0 q=0/1 r=0/<reply> t=1 hz=<frequency> clk=<gmu>/<hub> reset=1
```

保留六行；GMUCX替换已完成的GMUH摘要。HFI准备失败仍显示GMUH，CX失败显示完整GMUCX FAIL。
成功要求s=4/0、t=1、reset=1以及全部162页匹配。reply记录原始返回，不凭非零数据返回臆断transport失败。
CX错误21=reset不为1，22=服务查询失败/未完成，23=服务不可用，24=init失败/未完成，
25=频率无效，26=CPU计数不单调，27=CX timer不推进/不可读。HUD以十进制显示此result。
失败行irq是SCM恢复次数，不是CPU中断状态。请保留完整GMUCX及TOUCH行；触控应先越过AVDD，再核对c/x/y。

## 离线验证与边界

ASan/UBSan覆盖准确SCM函数/参数、x6恢复、32次上限、拒绝/等待返回、失败不写timer、
计数推进/冻结/倒退、原中断状态恢复、不释放CM3，以及legacy GPIO1/9布局/保留位、拒绝GPIOC和写后回读。
原162页/HFI/SID5、触控协议/UFS/HUD/panic回归继续通过，另执行硬件来源审计、A8xx组件回归、
源码/最终预链接early-alignment和镜像验证；最后生成不覆盖旧版的源码/证据快照。
source-build.json仅更新MMIO访问范围描述，不改已编译代码、镜像或其哈希。

保留正确Run36 shim/UEFI/DTB、21H461根盘、ADT/trust/208项var、显示/按键/密钥库archive，
4GiB RAM/1GiB RAM Data、cpus=1和物理盘写入关闭不变；RAM Data重启丢失，无真实SEP/数据加密。
五项运行资格仍false，离线通过不代表硬件通过，旧镜像及快照不改。

## 下一步

实机通过安全CX/timer后，移植匹配Gen8.2.1的GMU/HUB频率和电压角、DDR带宽投票与完整boot/GBIF配置，
再释放CM3、验证FW_INIT_RESULT并启动HFI。之后才有性能/带宽表、CP/渲染和用户态呈现接入；本轮不声称GPU加速。

## 产物

```text
artifacts/current/run125/UniXNU-fairlady-run125-gmu-cx-prereq-boot.img
90,501,120 bytes
SHA256 83469dba5a9522bef0602f915ddd8aadfb1b85e0c6aaab99bf4293a29e1bf2ba
```

只换boot，无需重刷根盘。构建/回归入口见 `patches/run125/README.md`。
