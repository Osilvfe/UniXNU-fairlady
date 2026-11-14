# Run108：S3910触控启动，GPU转向真实A840目标

更新：2026-10-31。源内核、封装与离线验收通过，实机待测；未操作手机。
用户要求主线转向触控和GPU。Run107的SPMI/按键报告已实测，用户反馈可以触发部分关机页；
本轮不重写已工作的按键路径，也不把Hello里的音量UI缺失当作接线错误。

## 硬件核查和选用路径

实际DTB SHA256仍为`253694054ecc829efbf918552f3264f5da06fa991e41572ff0f5b8464400870b`。
`patches/run108/hardware-audit.py`使用fdtget核对实际phandle/接线和vendor定义，报告在`out/current/run108/analysis/hardware-audit.json`。

| 项目 | 15T实际输入 |
| --- | --- |
| 触控 | Synaptics S3910，QUP4 SE0/SPI19，0x01a80000 |
| SPI | GPIO48/49/50/51，mux1，4mA、无上下拉，mode0 |
| TLMM | DT base0x0f000000，但Canoe GPIO寄存器再加0x100000，即0x0f100000起 |
| RESET/ATTN | GPIO159/158；8mA，RESET高、ATTN输入上拉 |
| VDDI | L4B_E0，PMH0101 L4，固定1.8V，经apps RSC DRV2的空闲ACTIVE TCS |
| AVDD | PMH0110_D GPIO9，SID3 peripheral0x90/PPID0x390，VIN1、normal、输出高 |
| DMA SID | QUP0x523，GPI0x536；本轮只试QUP的SE DMA，未实现GPI |
| GPU | Adreno840v2，chipid0x44050a01，qcom,adreno-gpu-gen8-2-1 |

AVDD必须沿`/soc/synaptics@0/pinctrl-3`的实际phandle定位，不能因为VDDI和音量下在PMH0101便推测AVDD也在SID1。
首个未验收草稿在独立实际DTB审计时发现该错误，已在发布前纠正为SID3；草稿没有交付或实机运行。
同样核对了SPI delay实际偏移0x278和20位字段，避免误用0x274的其他时序寄存器。

### 固定来源

- [13T设备记录](https://github.com/IssacL04/UniXNU-Pagani_SM8750/tree/cdd273d72a1e3a08f118e1fb69b39ed18c3bc929)及[输入实现](https://github.com/IssacL04/UniXNU-Pagani-Drivers/tree/14f50fce9778a8bb19ec6b0b7dc199863526c996)：复用S3910协议、触屏身份和HID描述符，不复制13T供电/引脚常量。
- [QcomGeniSpi eac47bae](https://github.com/UniXNU/QcomGeniSpi/tree/eac47baefe6a5d2368a70351e6ad1b6361bedbe2)：PIO/SE DMA，保留代码及许可证。
- [OnePlus SM8850 kernel fc30e541](https://github.com/OnePlusOSS/android_kernel_oneplus_sm8850/tree/fc30e54174d254ff7f33622a9278e4435f6718d2)：Canoe pinctrl/GCC、PMIC GPIO语义；前驱已固定的SPMI v8依据继续使用。
- [OnePlus vendor modules 5ab2a689](https://github.com/OnePlusOSS/android_kernel_modules_and_devicetree_oneplus_sm8850/tree/5ab2a689ff87d7d28c511f1762cf41c1b90d965a)：Gen8.2.1 GPU配置和Gen8启动源码，仅作依据，不链接Linux驱动。
- [同SM8850 Pandora参考](https://github.com/ShueiTsuki/data-a-live/blob/ba094818ed915cd3689937180a6f619c0e9c86ef/wsl/pandora_touch.c)：交叉核对QUP4/TLMM等寄存器事实；不照搬其小米GPIO66/117、L4I或共享UFS SMMU方案。

## 本轮实际启用

新增`fairlady-touch=1`；RAM Data初始化stage4/status0、原按键阶段5后，在独立worker注册原生IOHIDDevice子类。
不在显示回调中执行SPI或长时间初始化，不增加原组件、改写Apple可执行指令或绕过安全初始化。
接通受限时钟、VDDI与专用AVDD，配置实际15T引脚并复位触控，尝试TouchComm识别、应用信息、报告配置与触点上报。
协议v1/v2、CRC、重试、长度与触点释放沿固定上游，不上传/擦除/刷写控制器固件。
SPI使用保留的GENI微码，9.6MHz（低于DT19MHz上限）、CS/word delay50/0。

FIFO关闭时试用上游SE DMA；只有独立owned连续8192字节、可表示的物理地址和未被占用的目标stream/bank才配置SMMU。
**已有目标stream（包括mask覆盖）直接拒绝，不重映射共享/翻译bank，不复制UFS context。**
DMA暴露后保留内存至重启，失败不把可能仍被引擎使用的缓冲释放；不提供热插拔或系统睡眠唤醒。
PMIC写入仅限确认EE0所有权、GPIO身份和实际AVDD9的配置字节，带保留位/回读；RPMh仅按精确L4B_E0资源请求1.8V/使能。
不关闭共享电源；未知owner/身份、已有SMMU映射或超时即停止该触控设备，不为继续启动放宽检查。

原生触屏独立于键盘描述符，主usage13/4，Product=Fairlady S3910，SPI限定personality，核对Built-In/DisplayIntegrated/collectionDispatch。
绑定属性齐全才接受触点报告，报告成功才增加n；8ms轮询ATTN。
触控协议错误时释放已有触点并停止该设备；内核接受报告不等于backboardd/UI已消费。

### 仍未实现

- **GPI DMA**：SE DMA是本轮试验路径，不等价于SM8850的完整GPI传输；若固件要求GPI，仍可能超时。
- 物理坐标方向校准、边缘事件0x800适配、系统睡眠唤醒和HID热插拔。
- GPU加速；现有单核CPU显示路径、4 GiB owned RAM/1 GiB RAM Data保持，不能承诺动画变快。

## GPU：已取得具体目标，不伪启用A740

实际原机是Adreno840v2/Gen8.2.1，上游现成Adreno740/Metal路径验证对象为SM8550 A740，不能修改设备名便套用。
vendor的`adreno_gpu_core_gen8_2_1`明确要求：

```text
gen80200_sqe.fw
gen80200_aqe.fw
gen80200_gmu.bin
gen80200_zap.mbn
```

不是凭商品型号猜测a840_sqe等名字。本轮已保存该配置及Gen8启动代码，未做GPU MMIO、时钟/电源写入或固件上传。
下一阶段需要校验原机固件，适配Gen8.2 GMU/AQE/CP、GPU独立SMMU/fence，再核对Turnip及native17/Metal用户态，逐段验收命令/合成/呈现。
原生GPU内核、用户态前端和现有CPU呈现是不同层，不把取得固件或注册服务当作GPU渲染成功。

下次自然进入已开启ADB的Android时，可手动运行只读采集脚本（无需现在打断测试）：

```sh
python patches/run108/collect-android.py --output out/current/run108/analysis/android-capture
```

只采输入能力、KGSL身份和四个明确固件，尝试vendor/firmware、vendor/firmware_mnt/image、odm/firmware。
不重启、不刷写、不用su、不写sysfs/debugfs，不采IMEI/账号/全量getprop；权限/缺文件/超时如实记录。
脚本拒绝覆盖目录；带权限失败的采集不是完整GPU输入包，也不是GPU运行证明。

## 验收与失败草稿

实际平台helper、读适配器、原TouchComm v1/v2/CRC/长度/重试/释放、原GENI PIO/SE DMA模型和四行renderer由ASan/UBSan执行。
原生207槽子类编译和最终预链接、实际源码/预链接MMU-off对齐、输入摘要、正确Run36 Shim/UEFI/DTB及Android/FAT回读通过。
原29个可执行组件及codeless事件驱动、整个按键/显示/keystore归档、init208、ADT/trust/seed、根盘和安全初始化保持。
唯一新增启动参数为fairlady-touch=1；五项运行资格仍false，无实机触控/GPU资格。

首个未验收草稿的打包缺少共用policy/seed目录，日志/源码/内核留在analysis/draft1，不作为测试镜像。
另有旧通用SMMU fixture与冻结helper在“已有stream迁移”上的一项断言不符，失败日志独立保存，不宣称其通过；
本轮实际调用点在调用helper前已经拒绝任何已有目标stream。新测试直接提取该前置代码，验收拒绝共享/masked stream、
新建独立bank、高地址DMA与保留UFS映射；未修改旧断言来放宽验收。
旧Run106/107发布物及快照未覆盖；本轮配方/依据另存源码快照，仍依赖本机SDK/对象/原始Apple输入，不是独立从零发行包。

## 镜像与观察

```text
artifacts/current/run108/UniXNU-fairlady-run108-touch-start-boot.img
90,329,088 bytes
SHA256 286df607d96ee171bd8ebb228bf168f23daa657a31caeb36dff0963a9ced6841
```

源码内核SHA256 `e732fed9019e647cee18de08084300ee1c92002888e47bc09e18835aed83d0b9`；
预链接SHA256 `34decd8adbfecaf5295bc3fa03f7ff14167f8ae1478be6f2f2126920c6d33dbb`。
沿用Run92 `unixnu-root-21H461.img`，SHA256 `fd43ee7035ce185ce4215ac93fdc006fd784a54b3b7442e21457c226cbe03093`，**无需重刷unixnu**。
正确固件仍为固定Run36：FD `a3d0dc3512330a134948cc1d69ad0fa30bc1acbdd804c0994901f03b31e1047b`、Shim `d5f4fee511a81b3c69c232734119ad3484651dcdda94b224f337dbb3bd7505e8`。

```sh
fastboot boot artifacts/current/run108/UniXNU-fairlady-run108-touch-start-boot.img
```

仍只有四行HUD，TOUCH替代上一轮KEYS，保留copy、RUN108/RAM/Data/init208、AKS及fault/panic优先级，不恢复旧分页探针。
拍完整四行即可，重点`TOUCH phase r=... v=... n=... b=... h=...`。
phase为clock/GENI/DMA/SMMU/VDDI/AVDD/pins/reset、协议阶段或ATTN/report；r为十六进制原错误，v为该阶段现场，h为首个成功读取的头四字节。
r=ffffffff也可能只是初始值，需结合阶段是否稳定；b=1f只说明触屏usage/绑定属性齐全，n只说明内核接受报告。
尝试轻点和上滑；若已在电源页，只尝试取消，不滑动关机。必须看到实际界面响应才能称触控可用。
若无响应/停阶段，不必长时间等待或密集录像，保留完整TOUCH行；换回Run107可撤销本轮触控启用，根盘不改。

## 发布后实机补记：2026-10-31 17:38

照片`2026-10-31-17-38-45-348.jpg`显示copy/retire=5/5、S:69266/n5，
TOUCH为`reply r=fffffffb v=fe n=1 b=1f h=1c10a5`，RAM/Data/init208保持。
完整字段和照片摘要在`patches/run108/hardware-20261031-1738.json`。
0xfe为vendor的PACKET_CORRUPTED；首头是v1 identify，初始化和原生绑定已越过，但有效触点未证明。
Run108失败路径无条件提交空释放，因此n=1可能仅由错误释放产生，不能作为触控成功证据。
用户另反馈底部出现`panic **`后冻屏，原因正文和caller未捕获，没有panic照片；不据此归因触控/GPU。
后继[Run109](run109-touch-protocol-panic.md)修正已重现的v1协商尾部读长缺陷并改善panic原因优先出屏，
但不宣称已确认实机FE或panic的唯一根因。保留原发布物、资格报告及快照，不把后补反馈写成旧离线验收通过。
