# Run107：Hello之后的原生HID与实体键

更新：2026-10-31。构建与离线验收通过，实机待测；未操作手机。
前驱Run106收到用户文本反馈“现在显示了hello”，随后补充输入似乎无响应、Hello刷新很卡。
证据保存在`patches/run106/hardware-20261031-hello-feedback.json`，没有新视频或HUD可逐帧核对。
这确认用户报告的Hello里程碑，不代表Setup完成、触控、GPU加速或全面运行资格通过。

## 本轮选择

核对发现Run106原28个可执行组件中没有IOHIDFamily，也没有事件驱动personalities。
本轮加入同版原版`com.apple.iokit.IOHIDFamily`及codeless `com.apple.iokit.IOHIDEventDriver`，
补真实电源/音量键，保留已工作的呈现路径；触控和GPU均未启用。
显示仍受单核CPU路径限制，清理诊断只能减少无关工作，不能保证动画流畅。

## 上游、ABI和硬件依据

- [Pagani设备记录](https://github.com/IssacL04/UniXNU-Pagani_SM8750/tree/cdd273d72a1e3a08f118e1fb69b39ed18c3bc929)，固定设备revision。
- [Pagani输入源码](https://github.com/IssacL04/UniXNU-Pagani-Drivers/tree/14f50fce9778a8bb19ec6b0b7dc199863526c996)，复用keyboard-first/consumer report2描述符、Buttons/Reports及许可证。
- [OnePlus SM8850 vendor kernel](https://github.com/OnePlusOSS/android_kernel_oneplus_sm8850/tree/fc30e54174d254ff7f33622a9278e4435f6718d2)，核对SPMI v8而非旧v7格式，驱动独立实现。
- 原生ABI检查工具固定SHA256 `764d5a61e936c290af43765f34aa9cb32a082f1404a426535d38a01a6f345ea6`，存于`patches/run107/upstream/`。
- 实际硬件事实由`board-facts.py`通过fdtget核对`../files/fairlady/fairlady.dtb`；DTB摘要为`253694054ecc829efbf918552f3264f5da06fa991e41572ff0f5b8464400870b`。

同版HID原可执行SHA256 `7e4c5104814f2e773d5be13d092dec53ee44ba5a61a81264b229780406e86b72`，
加入后保持原始字节。实际原生IOHIDDevice为207槽、实例0xd0；核对构造/析构、handleReport和descriptor指令边界、IOService绑定，
编译后及最终预链接重新核对207槽和全部继承槽位。
自有驱动移除自动mod-init节、由worker按preModLoad/postModLoad晚注册，驱动指令未因此改写；不修改Apple用户态指令。

15T实际配置为SPMI v8：core `0x0c400000/0x3000`，channel map `0x0c403000/0x8000`，
observer `0x0c4c0000/0x400000`，bus0 owner `0x0c42a000/0x8000`，EE0。
总channel数来自FEATURES低13位，版本限v8；PPID取映射低13位，owner取独立表低3位，重复或非EE0映射拒绝。
PON SID0 peripheral0x13（PPID0x013）bit7为电源、bit6为音量上；
音量下为SID1 PMH0101 GPIO6 peripheral0x8d（PPID0x18d），active-low bit0。
核对PON subtype9、GPIO身份、输入模式和使能；不匹配不放行。
不写PMIC配置/供电/复位/PDC/GIC寄存器，只向observer提交读命令，错误/超时不提交假数据。

触控是S3910，但15T为QUP4 SE0/SPI19、GPIO158/159及不同供电；不能原样移植13T。
SM8850参考实现的TLMM偏移、GPI DMA/SMMU和电源配置仍需按15T vendor核对，不属于本轮启用项。
原DTB含设备相关bootargs，不把完整DTB/DTS复制到补丁目录或源码归档；只保留筛选事实和摘要。

## 启动与四行HUD

只新增`fairlady-input=1`，RAM Data stage4/status0后由独立worker加载HID、注册并启动设备，不卡显示线程。
16ms轮询、32ms按下/释放防抖，读取失败释放所有键。
沿用上游电源mask2、音量上4、音量下8，不注入虚拟按键或Home。
只有发现下游事件驱动才交付报告，handleReport成功才增加n；初始全释放报告可能使n=1。

常驻仍为四行：copy/retire/sample、KEYS、RUN107/RAM/Data/init208、AKS。
旧SW5行、UI等待栈及lsd空间worker停止常驻/启动，console不再调用旧snapshot；实际fault优先及完整panic保留。
显示archive仅替换UiProcessProbe.o，GOP/copy/native17等其他成员逐字节不变。

```text
KEYS s=%u r=%x p/g=%d/%d v=%x m=%x n=%u b=%u
```

| 字段 | 含义 |
| --- | --- |
| s | 1加载HID、2映射/版本、3 channel/PMIC身份、4 HID start、5 timer运行 |
| r | 最近原始错误，十六进制；需结合s定位 |
| p/g | PON/GPIO的APID，十进制 |
| v | 最近PON raw左移8位与GPIO raw合并，十六进制 |
| m | 已提交的按键mask，十六进制 |
| n | 成功报告数；不等于物理按键次数 |
| b | 是否找到下游事件驱动；不等于UI已接收 |

## 验收与冻结产物

ASan/UBSan测试实际SPMI header、owner/重复映射、边界/错误/超时、防抖/失败释放、四行renderer/故障优先及旧worker不启动。
实际DTB事实、编译和最终原生ABI、早期源码/预链接对齐、源码/复用输入摘要、Android/FAT/root回读均通过。
Run106旧成品回归通过，原发布源码快照不覆盖。
原28个可执行组件保持，新增HID成为29个，另有codeless事件驱动；208项var、RAM keystore、ADT/trust/seed和安全初始化不变。
五项预链接运行资格仍false，不把离线验收当成实体键或触控实测。
源码/配方/依据及报告保存为`out/current/run107/analysis/source-snapshot.tar.gz`并逐文件回读验证；
不含私钥，也不是脱离本机SDK/对象/原始Apple输入即可从零构建的发行包。

```text
artifacts/current/run107/UniXNU-fairlady-run107-hid-buttons-boot.img
90,312,704 bytes
SHA256 b2087ab929bcb078146dd19132406941dec4f346d6e14192eaa77fc779bd0c78
```

源码内核SHA256 `da3b55705a514a34f3e40b2cfddd2f2f45764c6f0b8ef59fb7a17c25538c709f`；
预链接SHA256 `ba03879323977db58f8d94144b1c9cf3334b08cb4a63e5288a83b10abd6c1874`。
仍从固定Run36提取正确固件，FD `a3d0dc3512330a134948cc1d69ad0fa30bc1acbdd804c0994901f03b31e1047b`、
Shim `d5f4fee511a81b3c69c232734119ad3484651dcdda94b224f337dbb3bd7505e8`、DTB与上文一致。
沿用`artifacts/current/run92/unixnu-root-21H461.img`，SHA256 `fd43ee7035ce185ce4215ac93fdc006fd784a54b3b7442e21457c226cbe03093`，无需重刷。
4 GiB owned RAM、1 GiB稀疏RAM Data、cpus=1、iPad7,1/J120/pad均保持；物理写入关闭，RAM Data重启丢失，无SEP/密码/数据加密保护。

## 实机观察与下一步

在仓库根目录执行：

```sh
fastboot boot artifacts/current/run107/UniXNU-fairlady-run107-hid-buttons-boot.img
```

先确认RUN107、init208及KEYS；只短按电源、音量键，记录是否实际亮灭屏或出现音量UI，并拍完整四行。
若卡住/出错，完整KEYS的s/r/p/g/v比密集录Hello动画更有价值；出现panic拍完整画面。
不要长按电源来测试，也不要求为采样反复强制重启。
s5/b1/n增长只证明某一段输入链，实际系统响应才构成端到端成功。
触控尚未启用，不能用上滑无反应否定本轮实体键实验；下一阶段适配15T S3910/GPI/供电，再推进Setup交互。
切回Run106 boot并重启可撤销本轮输入驱动，根盘不用改。

## 实机反馈补记（2026-10-31，16:57照片及后续文字）

`hardware-20261031-keys-feedback.json`保存照片摘要、原字段和三次用户反馈。
照片为RUN107、alive=17（十六进制），KEYS s5/r0、p/g489/529、v1001、m0/n3/b1，Data4/0/init208。
此时copy/retire/sample均0、AKS尚无查询，是Hello之前的样本，不能据此判断后来的显示/AKS失败。
用户确认一次按键使n增加2；Hello出现后n仍增长，因此不是只在早期工作的timer或停止轮询。
随后用户补充“可以触发电源界面，显示了一部分关机页面”，说明电源键已有到用户态可见响应的实机反馈。
按键报告与界面反馈是不同层证据；这次后者已报告出现，但尚没有关机页照片/录像可核对布局。

不再把本轮归为SPMI读不到、所有实体键无效或缺少基本接线信息。
音量键是否产生可见UI、短按亮灭屏、部分关机页的具体原因仍未验收；不能把局部呈现直接归因于GPU或按键驱动。
触控从未启用，上滑/点按无效不属于本轮输入链回退的证据。
下一主线转向15T S3910的SPI/GPI/供电适配；只有实际遇到缺少运行态信息时再做针对性Android只读采集。
本次只补证据/文档，不重建镜像，不修改已发布快照和五项运行资格，不操作手机，也不测试实际关机。
