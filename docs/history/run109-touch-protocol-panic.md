# Run109：协商TouchComm v1读长，先显示panic原始原因

更新：2026-10-31。源内核重链接、离线模型与容器验收通过，实机待测；未操作手机。
本轮接续Run108，不重做按键、显示、RAM Data或根盘，不启用未适配的GPU。

## Run108实机证据与不确定性

照片`/home/osilvfe/Downloads/2026-10-31-17-38-45-348.jpg`逆时针90度后读到：

```text
HUD copy=5/0 retire=5 sample=S:69266 n=5
TOUCH reply r=fffffffb v=fe n=1 b=1f h=1c10a5
RUN108 RAM=4096/4096M DATA=4/0 init=208 W=OFF
AKS RAM on=1 o=82 q7/17/35=83/490/18 last=8 rc=e00002c7
```

结构化证据在`patches/run108/hardware-20261031-1738.json`，照片SHA256
`06b1c80ee713c6015efade144a6e8c31d9da55fc0cfa6c001dd1a8bda73b4de8`。

- 首头`a5 10 1c 00`为v1 identify、payload28；已经越过初始化和原生触屏绑定，运行轮询收到0xfe。
- vendor枚举明确0xfe是STATUS_PACKET_CORRUPTED，r=-5不是正常idle。
- Run108每次轮询失败都提交空释放报告，因此n=1不能证明有效触点，更不能证明UI收到输入。
- 用户另反馈“最底下显示panic **，上面的没有打印出来，冻屏了”。没有panic照片、正文或caller；原因未知，不能据此归因于触控、GPU或FE。
- AKS selector8仍Unsupported，不因与panic同轮出现就认定为新根因。

## 已确认源码缺陷与上游依据

Run108的v1续读固定为`payload_length+7`。实际OnePlus vendor在identify探测后，
按CRC和extra RC协商决定后续长度；固定+7可能读越当前消息边界。
严格模型实际复现：无CRC/extra RC应读+3，旧源码请求+7，被模型拒绝为-90。
**源码缺陷已确认；实机FE和panic的唯一因果尚未确认。**

来源为[OnePlus vendor 5ab2a689](https://github.com/OnePlusOSS/android_kernel_modules_and_devicetree_oneplus_sm8850/tree/5ab2a689ff87d7d28c511f1762cf41c1b90d965a)
中的`vendor/oplus/kernel/tp/hbp/hbp/chips/synaptics/s3910/tcm/`：
`synaptics_touchcom_core_dev.h`与`synaptics_touchcom_core_v1.c`，缓存于本轮`analysis/upstream/`。
前者确认0xfe枚举，后者continued_read/detect确认尾部协商。
本次取得的[Pagani输入源码](https://github.com/IssacL04/UniXNU-Pagani-Drivers)
内容SHA256为`08f077408f77d12a46a4a1f55cf23fc80f796a87be054dbf64f7d5b99d6242b8`，
与Run108固定输入相同，没有取得可直接替换的新版修复；这里按vendor协议在源码中修正。

## 修改范围

### 续读与错误处理

首个identify仍读取完整探测尾部，记录CRC、extra RC。
其余v1包读取`payload+3+2*crc+extra_rc+(crc||extra_rc)`，即+3/+5/+6/+7；HBP原始帧最后一段同样调整。
存在附加尾部时验证最终EOM；保留长度、header、坐标检查及v2 CRC/重试。
本轮没有新增v1 payload CRC校验，不能称为“完整v1 CRC验证”。

仅运行态v1轮询允许单独0xfe后继续，不提交坏触点，累计e增加。
连续三次损坏后停止设备并返回-74；只有成功解码触点帧才清零连续计数，累计e不清零。
不是忽略所有错误；坏header、非法长度/坐标、重启或其他致命状态仍真实失败。
错误/stop路径仅在确实持有触点时发释放，不再把空释放算作触摸进展。

### 四行HUD

正常HUD仍为copy、TOUCH、RUN/RAM/Data/init208、AKS四行，保留fault/panic优先级。
TOUCH变为`T版本/最后命令 阶段 r/v/n/f/b/e`，不恢复旧分页栈或重复屏幕打印。

| 字段 | 含义与限制 |
| --- | --- |
| T1/05 | TouchComm版本1、最后wire command0x05；不表示轮询正在执行命令5 |
| r/v | 最近结果与阶段现场，十六进制；corrupt时r=-74/v=fe，可能仍在有界恢复 |
| n | 成功提交内核HID报告数，包含必要释放，不等于实际手指或UI已消费 |
| f | 成功解码contact frame数，可包含零触点帧，不等于实际手指数 |
| b | 原生usage13/4及Built-In/DisplayIntegrated/collectionDispatch；1f只表示绑定齐全 |
| e | 累计损坏包；连续三次后停止设备，不因普通空闲帧重置连续计数 |

### panic原因优先

既有XNU hook位于`panic_trap_to_debugger()`前部，实际debug.o也引用`boot_progress_panic`。
没有盲改debug核心对象；仅调整冻结的BootProgress源码：

1. 不先清整个framebuffer，避开顶部开孔从row4直接显示标题与caller。
2. 调用vsnprintf前直接绘原始`FORMAT (before printf)`并执行barrier。
3. 再绘格式化MESSAGE及既有完整诊断/footer，保留冻结和嵌套panic处理。

宿主测试在formatter刚进入时读取并解码真实framebuffer，确认caller/FORMAT已可见，
底部原像素未被提前整屏清除；正常返回后MESSAGE可见。
这是降低“格式化前冻屏导致原因全丢失”的风险，不是已确认的panic修复，也不能覆盖所有硬件死锁。

## 验收与归档

执行命令见`patches/run109/README.md`，报告位于`out/current/run109/analysis/`。

- ASan/UBSan覆盖实际平台helper、读适配器、GENI PIO/SE DMA与协议路径；四种协商尾部组合、旧固定读长失败重现、有界损坏和空报告计数均通过。
- 四行HUD/fault优先、formatter前实际framebuffer、最终MESSAGE通过。
- 原生207槽HID ABI、源码与最终预链接MMU-off对齐、五份源码diff正反向检查通过。
- 正确Run36 Shim/UEFI/DTB、Android/FAT回读、启动参数/ADT/trust/seed完全不变；29个原版组件与codeless事件驱动不变。
- 原按键、显示、keystore归档逐字节保持；旧Run106/107/108快照不覆盖，Run108旧成品回归另存日志。

沿用Run108真实SMMU前置拒绝测试；旧通用fixture已有断言冲突不改记为通过。
本轮源码/配方/依据另存快照，不包括完整原DTB、私钥，不是独立从零构建包。
五项预链接运行资格仍false，`hardware_tested=false`，触控可用和Setup完成均未验收。

## 镜像、保持项与下一次观察

```text
artifacts/current/run109/UniXNU-fairlady-run109-touch-start-boot.img
90,329,088 bytes
SHA256 5a5886575a2a3aa606391c49b19365f431ca8be63f860e89490e2f9491317932
```

源码内核SHA256 `35781394e9ed50393948d7cff1793faccab462b9d623dc8630566209481990c8`；
预链接SHA256 `fe92b6fc7e79045f83173ee566b074e457a303ccd8686a9eb98c0ab0404a133c`。
**无需重刷unixnu**：仍用Run92的`unixnu-root-21H461.img`，SHA256
`fd43ee7035ce185ce4215ac93fdc006fd784a54b3b7442e21457c226cbe03093`。

Run36 FD `a3d0dc3512330a134948cc1d69ad0fa30bc1acbdd804c0994901f03b31e1047b`；
Shim `d5f4fee511a81b3c69c232734119ad3484651dcdda94b224f337dbb3bd7505e8`；
DTB `253694054ecc829efbf918552f3264f5da06fa991e41572ff0f5b8464400870b`。
仍是iPadOS17.7.11/21H461、iPad7,1/J120/pad、cpus=1、4 GiB owned RAM、1 GiB RAM Data、init208。
无SEP、密码或数据加密保护，RAM Data重启丢失，物理写入关闭。

GPU仍是Adreno840v2/Gen8.2.1目标，无GPU MMIO或加速；GPI、边缘0x800和触控睡眠唤醒仍未实现。
固件需求和只读采集入口保留在Run108记录，不要求为GPU采集打断本轮。

```sh
fastboot boot artifacts/current/run109/UniXNU-fairlady-run109-touch-start-boot.img
```

先确认RUN109/init208，轻点和上滑看f/n/v及真实界面响应，拍完整四行即可；不只看n。
若再次自然panic，优先拍caller、FORMAT和MESSAGE，不需要专门强制复现。
电源页只尝试取消，不执行关机；换回Run107可撤销触控启用，根盘不改。

## 同轮补充：用户提供NativeAdreno-myron

用户随后给出`https://github.com/zg7681/NativeAdreno-myron`，并要求研究GPU、整理未来发布目录；用户同步测试Run109。
默认main仍介绍A740，但发现并固定了**a8xx**分支`5bbeb3b8d049a637a595090319835a49e58a8b56`，
包含真实A840寄存器profile、ring/fence、CP init、IRQ、CP timer，以及split Turnip continuation的BR/BOTH策略。
因此“现成参考仅有A740”的先前判断需要更新；不能据此改写Run108发布时的历史报告。

`gpu-reference.py`直接编译未修改的上游ring/cpinit/irq/timer测试，ASan/UBSan四组通过，
源码/许可证及PM4依赖摘要保存在`analysis/upstream/nativeadreno-myron-a8xx/`，报告为`gpu-reference-audit.json`。
提交策略仅源码审阅，未运行完整submit/Metal/Turnip链，未把新参考链接到Run109。

实际DTB和vendor进一步核对：GMU0x03d37000、cx_misc0x03d9e000，不是旧示例地址；
GPU专用SMMU0x03da0000，user/LPAC/secure/GMU stream0/1/2/5与同一GPU SMMU phandle关联，不能路由到apps SMMU。
主GPU节点没有直接iommus，需要从相关子节点取；SPI index和GIC中断号也不能混淆。
Gen8 vendor的CP_ME_INIT结构与helper吻合，但power-up列表、GMU/AQE、ZAP/secure依赖和native17呈现仍需适配。
`gpu-profile-audit.json`记录选择性板级JSON的实际回读验证，没有导出完整设备DTB。

兄弟目录`NativeUfs-fairlady/`提取当前冻结UFS，`NativeAdreno-fairlady/`保存a8xx固定源和15T选择性硬件事实。
UFS六组宿主测试通过，旧SMMU fixture冲突仍真实保留；新增测试的Linux uint64_t类型推导修正单独存patch，生产UFS字节不变。
组件来源、许可证不一致、发布阻塞项、快照及未推送边界见[组件整理记录](../component-repositories.md)。
Run109镜像和已有源码内核未因组件整理或GPU研究而重建，不改变本轮实机测试变量。

## 发布后18:34/18:39实机补记

用户确认实际单点可用，后续失效；两图TOUCH均为T1/05、corrupt/-74/vfe、n=f=2736、b1f、e41。
期间copy/retire从533/532增至828/828，用户确认再次触摸n/f/e不增长。
这证明已越过真实单点输入，但持续触控未通过；符合本轮连续三次损坏后永久停止timer的过强策略。
SB X1/E1及随后CM X1/E1的原因未捕获，不把它们或这次FE归为旧panic的确定根因。
证据保存为`patches/run109/hardware-20261031-touch-feedback.json`；原发布快照、报告资格不回写。
后继[Run110](run110-touch-recovery.md)仅调整为限速恢复并补SB首个退出原始原因，GPU保持未接入。
