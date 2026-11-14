# Run129：TCS完成门控与GIC只读前置

更新：2026-11-03。发布时离线通过；19:15照片已确认电源完成/清理阶段实机通过，见末节。构建器未操作手机。

## 实机输入与明确边界

`patches/run128/hardware-20261103-1717.json`：

```text
GMUM E=3 n=9 pg=162 cb=20 hw=162/162 sid=5 on=1
GMUV s=4/37 cx=30000/8 mx=30010/8 v=180/180 a=3 tcs=0 rst=1
```

资源/AUX映射成功，真实index8，a3证明最后读取的两个STATUS均含ISSUED/COMPL。
不能由a3证明ready和fresh事件已同时满足；旧HUD没有这两项原值，不能唯一判断缺的是哪项。
TOUCH仍ATTN/r0/b1f，仅初始化/绑定通过。没有新panic或映射退步证据。

## 修正矛盾的完成接口

匹配内核提交fc30e54174d254ff7f33622a9278e4435f6718d2的rpmh_rsc_send_data，
wait_for_compl请求会调用enable_tcs_irq(..., true)。旧代码屏蔽TCS通知，却等待IRQ_STATUS，
宿主模型还把状态无条件当raw暴露；此逻辑必须先修正，而不是删掉fresh校验、仅凭a3放行。

- 新版仅在父GIC线关闭时，临时使能**自有TCS的控制器完成门控**，轮询本次事件。
- DT中RSC DRV2是SPI5，即INTID37。只读映射GICD0x17000000/0x10000，核对TYPER覆盖此INTID，
  ISENABLER1 bit5必须为0；否则错误41，且尚未发出RSC配置/投票写入。
- 不注册IRQ handler、不启用GIC SPI、不写GIC寄存器、不改变CPU IRQ状态；不把控制器通知门控等同于CPU中断使能。
- 门控开启后再次clear/核对旧事件，发布命令并触发。成功仍须两个ISSUED/COMPL、TCS ready和本次事件三项同时满足。
- 成功清理control/enable/wait后，**保持门控开启**clear并读回确认，随后恢复原TCS mask。
  不能在mask后读到0便声称clear成功；已增加clear卡住时拒绝的回归。
- 超时或发布/清理失败关闭自有门控；未知在途超时保留slot/control，不降票、不伪造完成。

此更改修正了源码/模型矛盾，不预先宣称它已解释并解决实机的全部超时。
若仍失败，新h字段会分开显示TCS ready与IRQ，避免再次盲猜。

## HUD和测试

```text
GMUV s=5/0 cx=<address>/<index> mx=<address>/<index> v=180/180 a=3 h=1/<IRQ> tcs=<0..2> rst=1
```

保留六行；h记录完成检查时的ready/IRQ快照，第二项须含选中TCS对应bit（TCS0为1，TCS1为2，TCS2为4）。
成功须s5/0、a3、ready1及rst1；不能只看a3。失败拍完整GMUV和TOUCH，s3/41禁止跳过GIC前置。

ASan/UBSan模型改为按IRQ_ENABLE门控状态，用原Run128代码复现“a3/ready1但超时37”。
新版验证正常/延后ready、partial/missing事件拒绝、真实GIC线已启用时零请求写入、超时掩蔽、
stuck clear拒绝，以及AUX/index、slot隔离、实际共享锁、实际GMUV格式和六行HUD。
原机器码/触控/162页/HFI/UFS/panic回归、来源审计、early-alignment和镜像verify继续通过。
轮询有100000次/每次1us延迟的迭代上限，实际墙钟还含MMIO开销，并非严格100ms deadline。

共享板级默认CX/MX请求不变，不是独占GPU电源、测得毫伏或完整旧AP投票/DVFS服务。
触控代码与Run128相同；正确Run36固件链、21H461根盘、ADT/trust/208项var、显示/按键/密钥库、
4GiB/1GiB RAM Data、cpus=1、物理盘写入关闭保持；无真实SEP/数据加密，资格仍false。
旧Run113–128快照、Run124–128镜像哈希核验，未覆盖任何已发布版本。

## 产物

```text
artifacts/current/run129/UniXNU-fairlady-run129-arc-completion-boot.img
90,501,120 bytes
SHA256 2f770359b3d81b77941643c33801f4a28fccbc878e255c7a63cf94a96c3fc928
```

只换boot，无需重刷根盘。仍不编程PLL/频率、DDR带宽、不释放CM3/启动HFI，尚无GPU加速。

## 2026-11-03 19:15 实机结果

照片SHA256 `e04e68d7ed3a9320429e6ca5bdda4824312467481e86cdac47bc3f8b73d5e382`，详见
`patches/run129/hardware-20261103-1915.json`。alive=e，gmu-rails-ok，GMUV s5/0、a3、h1/1、TCS0、reset1。
CX30000/MX30010、index8、common0x180；不是毫伏。双ACK、ready及本次事件组合和清理已通过，
父GIC只读禁用前置也通过。GMUM仍162/162、SID5常驻；TOUCH ATTN/r0/b1f仅证明初始化/绑定。
此前“待实测”描述属于发布时状态；原镜像和快照哈希保持，未重写旧发布归档。
下一步Run130直接按匹配厂商PLL/RCG接口配置475/150MHz，仍保持CM3复位，不称为GPU加速。
