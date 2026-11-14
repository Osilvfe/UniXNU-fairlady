# Run210：IB入口双线程与完整上下文初始化

## Run209实测

照片 `out/current/run210/analysis/run209-20261109-124010.jpg`，原路径与SHA256见 `patches/run210/hardware-run209-20261109-1240.json`：

```
GPU gpu-runtime-fail
GPUE RUN s=4 tx=0 ack=0 idle=4 f=0/1 x=0
GPUR M=38 E=0 b=0 op=5/e00002ca q=0/0 r=0 cm=5/5/0 kg=3
```

RAW传输和ACK成功，随后GPU idle等待预算用尽，完成fence仍为0而非预期1。不是BO cache检查或封套拒绝；ACK不等于shader已执行或完成。x0仅说明未报告SMMU/GMU异步故障，RAW期间原策略不读取受限GX核心寄存器，不能由此断言全部核心无故障。M38仍是非终态。

## 对照参考发现的缺口

myron A8xx参考版本 `5bbeb3b8d049a637a595090319835a49e58a8b56`，13T Adreno830参考版本 `8c1829588f75490093c74d42143305d292c26114`。本轮使用已有固定源码，不声称运行了远端最新版本。相关文件及Mesa XML共80项合并输入pin由测试校验，新增参考在 `patches/run210/reference/framing-inputs.json`。

13T的NativeAdrenoRing.cpp明确记录：A840上BR-only用户入口会阻塞Turnip首次提交，tu_init_hw要求BV也看到该buffer。参考将BOTH选择放在ring、用户IB之前。Run209虽已去掉额外IB层，但BOTH仍在私有IB内部选择，无法补救BV没有获取该IB的入口问题。

另一遗漏是Native owner第一次工作前没有原生上下文初始化：参考先同步、清on-chip时间戳/资源表/BV-BR计数，再初始化非切片与切片SRAM并等待完成。早期固定2D自检成功不能替代这一步。

## 本轮成组修复

### 31词KMD上下文RAW

每个新Native owner只执行一次、在第一份用户工作之前：
1. SYNC BR，等待新私有fence的零初值。
2. SYNC BOTH，CP_RESET_CONTEXT_STATE(0xf)，再次同步。
3. LRZ清理、SYNC BR。
4. 写A8xx非切片SRAM初始化0x449和切片初始化0x5e8，CACHE_INVALIDATE。
5. 用CP_WAIT_REG_MEM等待0x19f bit0完成。

该31词消息为固定KMD形状，只有内部contextPending状态能选择，并逐词比较、绑定当前owner/封闭私有根。普通用户包仍不能发CP_RESET_CONTEXT_STATE，也不能写这些低寄存器。它是空闲owner建立时的上下文状态初始化，不是崩溃恢复、GPU电源复位或失败重试。

仅完整ACK/idle/健康验证后置contextReady；上下文传输或idle失败均不发后续用户工作，保留未知DMA arena/BO/引用并poison。正常连续两次提交不重复初始化。

### 30词用户RAW

SYNC BR → UCHE flush/invalidate/WFI → BOTH → IFPC disable → 私有IB1 → 原清理/设备fence → BOTH/IFPC enable。

BOTH现在在进入IB之前选择，缓存入口从根流移到RAW层，不重复。原顶层拼合IB1/子IB2、不可变快照/完整校验、双线程DrawState/amble清理及实际私有fence保持。消息上限仍是32词，31词上下文和30词用户消息都不超限；不扩大公开ABI或任意映射权限，不通过延长超时掩盖挂起。

### 失败显示

原第五行压缩为：

```
GPUE RUN s4 t0 a0 i4 f0/1 x0 ao800000 c1
```

s1..5、cache的s7/8含义保留；s9是上下文RAW，s10是上下文idle。t是传输结果、a是ACK状态、i是idle原因、f是实读/预期fence、x是SMMU/异步种类；数值除s/i/c外按原十六进制输出。ao复用原idle已采样的GMU AO值，c表示上下文是否完成。CHK仍优先，GPUR保持原第六行。

不增加RAW期间的GX读取，不写调试选择器，不放宽原访问门控。失败原因不足时不能把屏幕最后一行当作精确挂起指令。

## 本地验证与局限

13个ARM64对象源码编译/重链，原Surface/VM/显示/触控/原panic/签名/根盘回归、83包正常样例与短形状ASan/UBSan、Run36封装/签名/指令/只读压缩策略审计通过。

本轮直接提取并编译执行固定myron A8xx的emitPrologue正文：
- 31词上下文正文与参考完整context-entry前30词逐词一致。
- 30词用户消息入口前11词与参考非reset prologue逐词一致。
- Mesa A8xx XML核对0x449/0x5e8/0x19f，避免套用A7xx的0x50e/0x50f。
- 模型表达IB入口线程可见性约束：BR-only入口即使IB内再选BOTH也失败；BOTH-before-IB通过。
- 覆盖每词KMD篡改拒绝、用户reset包拒绝、每owner一次初始化、上下文传输/idle失败不发用户工作且保留资源，以及原cache/RAW/idle/fence/poison边界和80列输出。

受限模型不执行shader或GMU固件，不能当作实机挂起PC证据，也不能凭本地通过宣称Metal/IOSurface渲染已经可用。

## 发布与观察

只换boot，继续原21H461根盘：

`artifacts/current/run210/UniXNU-fairlady-run210-turnip-metal-boot.img`

100,237,312字节，SHA256 `ea8ae0b603e5237e1b83f33a93a4e93c2b70839d7cff086f33457d765e2419ad`。预链接128,110,592字节，原128MiB UEFI读取上限余量6,107,136字节。源码归档 `out/current/run210/analysis/source-snapshot.tar.gz`。

失败拍完整GPUE/GPUR两行，保留s/t/a/i/f/ao/c和M/op/q；不必等待Hello。完整离屏通过仍要求M650f/E0/b0/q=N/N、N>0及实际像素检查，不是系统Metal合成或60fps验收。

真实Turnip/probe/签名/trust/addon逐字复用Run209。Run36 UEFI/shim/DTB/签名/FAT、4GiB/1GiB RAM Data/init208、WC/定向签名授权、UFS30秒/无重试、触控/原panic/六行HUD、物理写入OFF保持。原发布物与源码归档不改，硬件待测。
