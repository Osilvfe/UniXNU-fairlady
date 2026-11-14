# Run128：共享CX/MX ARC前置

更新：2026-11-03。离线通过、实机待测；构建端未操作手机。

## 17:17 实机结果

证据：`patches/run128/hardware-20261103-1717.json`。
`GMUV s=4/37 cx=30000/8 mx=30010/8 v=180/180 a=3 tcs=0 rst=1`。
资源/AUX查找成功，实际硬件index是8（不是宿主示例9），双命令STATUS已有ISSUED/COMPL；
但ready/fresh组合条件超时，图片缺少两项原值，不能单凭a3判定完整成功或唯一定位缺项。
源码存在“屏蔽所选TCS通知后，又等待其IRQ_STATUS”的矛盾，上游wait_for_compl路径会使能TCS门控。
宿主模型也应模拟门控后的completion view，而非始终返回raw状态。
[Run129](run129-arc-completion.md)修正门控并只读要求GIC SPI37关闭，保留完整完成条件，新增h=ready/IRQ。
以下保留发布时设计；原镜像/快照不改，构建端未操作手机。

## 实机基础与匹配源码

Run127确认安全CX/live AO/162页/SID5/HFI指针准备共同通过；TOUCH初始化/绑定通过，实际触点尚未证实。
RCG配置100000/100000选择XO源，不能当作所需频率达标。
这次取得匹配DT的 **gpucc-canoe.c**，而非仅依赖近似的kaanapali/glymur参考：
OnePlusOSS/android_kernel_oneplus_sm8850@fc30e54174d254ff7f33622a9278e4435f6718d2。
GMU475MHz依赖PLL0 even及CX/MX VDD_LOWER_D1；板上GMU表对应common level0x38，hub最低150MHz。
当前尚未移植PLL/RCG频率配置；先建立可验证的corner请求，不在电压前置缺失时升频。
厂商cmd-db、rpmh-regulator、rpmh-rsc及clock原文/hash见 `patches/run128/arc-source.json`，参考文件不编译。

## 本轮实现与范围

- 仅在CX/timer、TCM、全162页/SID5/HFI准备成功后请求cx.lvl和mx.lvl；CM3始终保持reset1。
- 这两条是**共享AP CX/MX资源**，不是独占GPU电源。按板级DT的init-voltage-level=0x180选择档位，
  不把GPU最低0x38直接当共享系统降压策略；本轮没有动态DVFS、实测毫伏或完整旧AP软件投票历史。
- 唯一查询command DB中两项ARC资源，核对slave3/address类型/对齐与范围，解析最多32项LE u16 AUX。
  保留合法尾部零填充，拒绝坏表、重复、倒序、不支持档位；选择首个common level>=0x180并发送其**硬件index**。
  common level不是index，也不是毫伏；不能向ARC直接发送384。
- 只使用AP DRV2中空闲的ACTIVE_ONLY TCS0..2，保留其他slot、sleep/wake和其他DRV。
  掩蔽本slot IRQ、不启用新IRQ，清除旧completion后才触发两个带响应的write请求。
- 成功必须同时有两个ISSUED/COMPL、TCS ready和本次fresh completion；不能只看旧ACK或只看某个mask。
  成功清理本slot/control/mask并恢复原IRQ mask；电源请求保留，不做zero/低corner回滚。
  超时上限100ms，未知在途slot保留并停止GPU推进，不清除仍可能执行的请求，不宣称成功。
- 触控VDDI和GPU ARC访问同一RSC，新增共享有界锁并以RAII覆盖所有退出；等锁最多1000次/1ms。
  触控引脚/PMIC协议/TouchComm/HID不变，唯一触控增量是setupPower加此锁。

这建立的是板级默认ARC请求/ACK，不承诺已经保留所有未知旧AP投票或测得物理电压。
频率、PLL、电压动态管理及DDR带宽仍未完成，不能据本轮电压请求直接声称GMU运行或GPU加速。

## HUD与验收

```text
GMUM E=3 n=9 pg=162 cb=<bank> hw=162/162 sid=5 on=1
GMUV s=5/0 cx=<address>/<index> mx=<address>/<index> v=180/180 a=3 tcs=<0..2> rst=1
```

仍六行，第六行替换已完成的GMUCX摘要；此前失败仍显示原诊断。
成功要求s5/0、a3/rst1，地址/index由实际DB决定。v是common level，不是mV。
失败拍完整GMUV和TOUCH，不把a3单独当成功；s4/37表示未取得全部本次完成条件。
错误31=reset不为1、32=DB/aux/资源失败、33=RSC版本/geometry、34=无空闲active slot、
35=写后读回、36=旧completion未清、37=超时、38=完成后清理失败、39=锁等待超时、40=映射失败。

## 验证和保持

ASan/UBSan覆盖AUX/index而非common level、尾部填充/坏表/重复/相同地址拒绝，RSC v2/v3/v4、
busy slot保留、两个fresh ACK、无新completion时拒绝旧ACK、partial ACK、100ms超时/保留未知slot。
测试实际编译的锁函数（CAS、1000次界限、RAII正常/提前退出），实际GMUV格式化和六行布局。
原触控协议、目标counter机器码、162页/HFI/UFS/panic回归、来源审计、两次early-alignment及镜像verify继续通过。
正确Run36 shim/UEFI/DTB、21H461根盘、ADT/trust/208项var、显示/按键/密钥库、4GiB/1GiB RAM Data、cpus=1保持。
物理盘写入关闭，RAM Data重启丢失，无真实SEP/数据加密。旧Run113–127快照、Run124–127镜像不改，资格仍false。

## 产物与下一步

```text
artifacts/current/run128/UniXNU-fairlady-run128-arc-rails-boot.img
90,501,120 bytes
SHA256 12228ed52a4e2564e716e452c7b804f15ec0b15a925ae587aa307b5d804376b5
```

只换boot，无需重刷根盘。本轮通过后移植同版Taycan EKO-T PLL/RCG、设置GMU475MHz/HUB150MHz，
再补DDR带宽和Gen8启动寄存器，最后才释放CM3、验证FW_INIT_RESULT与HFI；不能跳过前置。
