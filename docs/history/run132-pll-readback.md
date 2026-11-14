# Run132：修正通用PLL全字回读假设

更新：2026-11-03。Run132在23:08实机已通过时钟阶段，见末节；未操作手机。

## 实机输入与确定的拒绝点

21:23照片：GMUCK s4/57、gp600/e0000005/0/200040b/11、at3d90010/v440031、reset1，GMUM仍162/162/SID5。
证据为`patches/run131/hardware-20261103-2123.json`。USER25确认投票模式，AP vote11、共享lock与GPU export已通过。
本地冷配置第一项L_VAL写44440031，回读00440031，旧全字相等条件拒绝，后续alpha/analog和PLL enable未执行。
若是已初始化分支的low16更新，此读值会满足L31，故照片地址/值定位于cold全字比较，不是那个独立的warm guard。
lock0是本地PLL尚未尝试，不能说它已启动却失锁。

## 根因修复与保留校验

匹配厂商Lucid EVO configure对common写值不做全字回显比较，已有L低16非零时直接保留配置。
prepare先判断PCAL_NOT_DONE，只有需要校准时才从L_VAL23:16取值；31:24不参与该prepare计算。
旧适配器把通用高字节当作实际Taycan必须回显/非零，宿主模型又假设所有32位全可写，导致实机误拒绝。

Run132保持vendor冷写常量，L核验mask00ffffff、alpha核验ffff、USER核验输出/even/vote字段。
opaque analog/user_hi/test没有可靠逐位读回定义，继续写vendor值和拒绝不可读全1，但不虚构all-bit equality。
实际calibration/lock、RCG UPDATE/ROOT、分支与最终父稳定检查仍必须通过，不将写入成功替代功能验收。
warm配置保留analog/高位，只在PCAL_NOT_DONE时要求23:16校准值1..104，受当前0x180 rail floor和2GHz范围约束；
已校准则不强求未使用校准字段。未知所有权/live错误频率仍拒绝，共享投票路径和失败不撤票策略不变。

## A840仓库复核

联网ls-remote确认NativeAdreno-myron a8xx仍是5bbeb3b8d049a637a595090319835a49e58a8b56，与固定输入一致。
其A8xx ring/CP/IRQ/timer继续复用并做宿主回归；未找到匹配Canoe/Taycan PLL的实现，不能用A740 GMU/Pwrup启动替代。
新增审计归档NativeAdrenoPwrup.h/.cpp/Regs.h以说明该边界。本次PLL依据仍是实际Canoe clk-alpha-pll/gpucc源码，
相关哈希、readback masks与review记录在`patches/run132/clock-source.json`。

## 产物与验收

```text
artifacts/current/run132/UniXNU-fairlady-run132-pll-readback-boot.img
90,501,120 bytes
SHA256 a09971585c0de720680627357ef6687f4f3091d8f87562d0ed6f8862689bdd0e

GPU A840 pll-readback-ok fw=4/4
GMUCK s=8/0 lock=1 gv=1 MHz=475/150 g=100201 h=100603 rst=1
```

成功须s8/0、lock1、rst1；gv0/1均可，MHz是标称配置推导而非测量。保留其他CFG位时g/h可有额外位。
失败拍完整GMUCK/TOUCH，gp依次为MHz/MODE/OPMODE/USER/AP_VOTE，后四项hex，at/v保留最后物理地址/读值。
仍六行HUD，没有新增滚屏或只读轮次。

新ASan/UBSan真实mask模型用Run131旧源码精确复现照片s4/57/3d90010/440031；还验证缺少高字节的warm guard，
top byte0/44/ff保留、校准字段按需和电压档范围、L低位损坏/不可读拒绝、opaque回读差异与强制lock。
原共享vote、ARC、162页/SID5/HFI、触控、panic、UFS和counter机器码回归保持，镜像/early alignment/快照校验通过。
Run113–131快照、Run124–131镜像不覆盖，文档和补丁目录记录实测结论，不改原发布字节。

只换boot；正确Run36 shim/UEFI/DTB、21H461、4GiB/1GiB RAM Data、cpus=1、208项var与物理盘写入关闭保持。
无真实SEP/数据加密，运行资格仍false；没有GMU固件执行、HFI握手或GPU加速。当前只推进时钟阶段。

## 23:08 实机通过

照片SHA256 `652a647840d87850abbc62ee3e0875cb9f04e0a581d7a57e6a533c71a6f3f738`，详见
`patches/run132/hardware-20261103-2308.json`。GMUCK s8/0、lock1、gv1、g100201/h100603、reset1；
GPU为pll-readback-ok，GMUM仍162/162、bank20、SID5常驻。实际时钟配置/锁定/RCG/分支及父稳定检查通过。
475/150MHz为配置推导的标称频率，非频率计测量；CM3仍复位，未执行GMU固件或HFI。
仅alive7秒且copy0，不能据此断定显示交接退步；触控n/f/c0也不证明新的真实触点或持续输入能力。

下一步应保留已通过PLL/RCG，按匹配Gen8 first_boot补齐register_config、power/GBIF及DDR带宽前置，
再进入CM3释放/FW_INIT_RESULT和HFI握手。核对发现Gen8 cold first_boot并未调用warm RSCC wake，
不能直接套A740 RSC/PDC启动流程。此为源码核查，不宣称这些后续步骤已实现或实机通过。
原镜像、构建元数据与发布快照不重写，本次只补实测证据和当前文档状态。
