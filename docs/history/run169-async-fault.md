# Run169：CM3异步故障与有界RAW等待

实测更新：16:40照片alive4、s26/TX后用户确认仍进入900e，没有GMUC/GPUF或RAW ACK。
证据见`patches/run169/hardware-20261106-1640.json`；[全链路复盘](run169-full-chain-review.md)未定位根因，
不要求重测本版，不覆盖原boot/源码归档；以下保留原发布说明，不代表新的测试推荐。

## 实测输入和结论边界

Run168的15:49照片为alive4、`GPUX live s=26 TX=83 v=1300b83 B=2`。
用户明确确认随后进入900e；图片重开和SHA256见`patches/run168/hardware-20261106-1549.json`。
TX只是提交前同步绘制点，Run168刻意延后其他RAW检查点绘屏，不是进度退回或故障PC。
没有可见GPUF不证明SMMU干净；尚无RAW ACK、CP idle、PAS或fence证据。

本轮没有找到已证实的900e硬件根因，不再猜测或改变页表/频率/安全常数。
发现并以旧生产代码复现两项软件漏洞，修复后构建本版；它是故障处理候选，**不是GPU渲染版**。

## 两项可复现遗漏

### 1. RAW等待没有检查CM3故障通道

固定原厂graphics版本`d447f713d6403f707a2910383495f4ada98cfa4d`：
`adreno_hfi.h`定义`HFI_IRQ_CM3_FAULT_MASK=BIT(15)`，
`adreno_gen8_hwsched_hfi.c::gen8_hwsched_hfi_handler`独立处理GMU2HOST的这个位。
它不是AO错误位，也不保证同步出现在FW_INIT_RESULT；此前只检查后两者，可能完全漏掉CM3异常。

本版RAW提交前、等待中和idle入口，先只读GMU2HOST/AO/FW三个CX寄存器，
再进入已有SMMU采样。CM3位优先于后续SMMU/GX访问；全1读回单列READ，
rd逐位标记哪些采样有效，不能把未读字段当实际零。
首错锁存后不再采样、不清中断、不再通知；pending失败仍不读GX、不写CM3 reset、不回收资源。

### 2. 持续来消息会绕过期限与故障采样

旧`gmuBootTransfer`的observer与期限都在外层；内层把MSGQ读空才去DBGQ。
START完成后固件仍可请求服务，持续有效请求可使内层一直不退出：
1秒期限、CM3/SMMU检查及debug错误均可能被饿死。
厂商自己将debug处理限为单条以避免阻塞消息队列，不要求无限排空。

本版每条消息前检查observer、AO/FW状态与原期限，每队列每批最多32条，
有积压时轮转另一队列；只有本批确认排空才能返回ACK成功。
保留原1秒RAW/5秒START期限、包格式/ACK匹配与错误语义，不扩大分配策略或接受未知服务。

有限软件peer在2000条时主动停止以免测试挂死：
- 旧Run168实际transfer持续处理到peer保护上限，绕过1秒期限、第三条后出现的CM3位及DBGQ错误。
- 新transfer在1000条/1秒返回80；CM3在第三条后返回120；DBGQ错误至多等一个32条批次。
- 正常RAW ACK以及512组START/secure回复仍通过。

这证明软件控制流缺陷，**不证明Run168实际发生过消息洪泛或CM3异常**。
硬件XPU/TZ fatal或短于CPU采样窗口的失败仍可能直接900e。

## 首错立即可见

此前GPUF只在worker返回后由周期HUD显示，硬件若抢先fatal可能看不到。
本版首次得到真实异常即在原第六行画一次，发布不可变行；后续TX/ACK/阶段检查点不覆盖。
不是加滚屏，也不在健康RAW关键路径高频重绘；不读取GX寄存器作为打印前置。

- `GMUC CM3 s=26 hi=8000 ao=... fw=... rd=7 pend=1`：实际采到bit15；rd=7表示三个寄存器都可读。
- `GMUC AO/FW`：相应状态位异常，不是固件PC；`GMUC READ`：监测读回不可用，不冒充CM3或页表fault。
- `GPUF FAULT/HOLD/READ/GLOBAL ...`：沿用Run168字段；只有fv=1表示稳定FAR，HOLD只来自实际FSR.SS。

即使本版仍只留下TX，也不能推导故障就在doorbell或SMMU无错。

## 保持与验证

保持Run168的SID0/2/5、TTBR1全局地址、真实空TTBR0、39位GPU/secure、32位GMU，
以及全部权限、ACTLR、stall/terminate策略、CSW/TSB、频率、微码、签名ZAP/PAS流程。
不接管SID1、不绕签名、不主动给PAS元数据注册bridge、不伪造secure内存。

- ASan/UBSan执行实际异步采样器、RAW transfer、生产适配器与首错formatter/publisher/checkpoint。
- 32个host位、不可读掩码、首错保留/零额外MMIO、旧超时/observer/debug饥饿反例通过。
- 保留206项配置/租约负例，重编512组START、CP/PM4十阶段；冻结内存、安全/ZAP回归另列，不冒称为实机证据。
- 报告仅尾部追加，全部旧字段偏移验证；重编BootProgress/GmuMemory/GmuBoot/GpuStart并完整重链。
  secure和ZAP对象逐字节不变。
- 正确Run36 UEFI/shim/DTB/signature、21H461根盘/配置、4GiB RAM/1GiB RAM Data、
  init208/cpus1、六行HUD、物理写入OFF以及CPU显示/触控/panic保持。

本轮经7890代理重新核对myron/a8xx仍为`5bbeb3b8d049a637a595090319835a49e58a8b56`，
13T仍为`09dccc8a3b120516e0f5e9a374b9e1c85931b459`，没有新的A840v2直接修复。
未操作手机/ADB、刷写、重启、原始MMIO或密文dump；旧Run168 boot和1737文件归档不改。

## 镜像

`artifacts/current/run169/UniXNU-fairlady-run169-async-fault-boot.img`

90,546,176字节；SHA256：
`79e3334976b057d1d54fa2170555be2c4dac360f46a1f5d6afba1b5378758b64`。

只换boot，21H461根盘/unixnu分区不动，先确认RUN169。
若出错，只需最后完整末行及继续计时/900e；不需要密集拍照、重测旧版或采密文dump。
若继续推进，目标仍为`s=30/0 cp=1 zap=1 fence=47505538`及alive增长，尚未实机验证。
