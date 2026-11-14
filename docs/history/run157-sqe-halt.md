# Run157：SQE HALT 同地址对照

2026-11-05。Run156的空ring版本仍进入900e，最后为alive4、s32/W=3d02054/v1/B2。
这次没有本机CP_INIT、非0 WPTR或ZAP；它们不是本次复现的必要步骤。
仍没有SQE-RET，不能证明store完成，也没有故障PC，不能直接宣布取指/XPU/权限是哪一个原因。

## 新参考与实验选择

按用户更新使用 `127.0.0.1:7890`：myron/a8xx仍为5bbeb3b，13T设备仓库main仍为ba694e1。
Adreno740的再次fetch遇到TLS错误，保留此前成功链c61a603，不把失败请求当作刷新成功。

新增固定Linux revision `05441d697f7f9a927264f4058cbbc6a03dfcac9d` 的A8xx驱动参考：
`patches/run157/reference/linux-a8xx_gpu.c`，SHA256
`939e265b9cfb7bbf6afb821947d79c901c324ffb949f55ac5f2f2204aee09ff4`。
其中 `a8xx_hw_init` 写SQE_CNTL=1启动，`a8xx_recover` 明确写3暂停SQE。
因此不能把0当成“关闭”来做对照；1→3改变的是HALT位bit1。
这是A8xx寄存器合同参考，不是A840v2本板AP模式已被上游实测的证明。

本轮保留Run156全部前置，只对同一SQE寄存器做暂停写入和最小读回：

1. 仍要求空ring、真实OOB/GX许可、CB0/SID0和冻结页表，WPTR/memptrs均为0。
2. 记录SQE_CNTL原始值；不可读则116受控拒绝，不去猜字段。
3. 只写3，绝不写1或0。barrier返回后才记ret1，资源仍保持pending隔离。
4. 再检查实时OOB/电源/时钟许可，只直接读回同一SQE_CNTL；HALT位必须为1。
   允许invalidate位自清，故3→2可接受；全1或HALT清零均失败116。
5. 随后200ms仅观察AO/SMMU，完成则GPUQ HALT，不提交CP包或进入ZAP。

单寄存器读回是写暂停值后的显式诊断例外，不是放宽全局pending GX访问门控。
旧完整CP路径的“启用后不读GX”规则和回归模型仍保留，但该路径在本版不执行。
HALT位读回不是事务排空或GPU quiescence证明；仍持有OOB、AP底票及backing，不重试、不释放。
固件、IOVA/PTE、HFI四ACK/BW1、CB0/SID0/SID5、TSB、保护表和签名PAS13均不改，不提前认证ZAP。

## 本地验证

- ASan/UBSan执行生产回调/序列和真实HUD，确保仅SQE写3且没有启用1、首包、非0 WPTR或ZAP。
- 覆盖前置拒绝、不可读原值、3/2有效读回、0/1/全1拒绝、写后失去许可时不读GX、
  有界AO故障/时钟失败、未知值标记及80列内输出。生产运行源码除观察头、报告结构和HUD外与Run156相同。
- 完整主机回归、源码编译/预链接、early-alignment、正确Run36 UEFI/FAT/根盘/ADT、
  参考/安全审查、catalog和源码归档作为发布验证；这些均不等同于硬件GPU资格。

## 产物与判读

`artifacts/current/run157/UniXNU-fairlady-run157-sqe-halt-boot.img`

90,533,888字节；SHA256：
`feca22b3fdee54cbc21016411b5a3d511f418edb93d47c07c1ed179bae4b8a8f`。

只换boot；正确Run36 UEFI/shim/DTB、21H461根盘、4GiB/1GiB RAM Data、cpus=1、init208、
物理写入OFF及CPU显示/触控/panic不变，仍六行HUD。旧镜像/源码归档不覆盖，未操作手机。

| 观察 | 含义 |
| --- | --- |
| `GPUQ HALT 33/112 ret=1 ctl=前/2或3 wp=0 B=2 ...` 且alive继续增长 | 暂停请求、同寄存器访问及短观察闭环；结合Run156，优先审查启用转变、取指路径及AP模式前置，不是GPU成功 |
| `GPUQ FAIL 33/116 ...` | 控制寄存器不可读、失去许可或HALT位未保持；保留ctl字段，不归咎CP包 |
| `GPUX live s=33 ...` 后900e | 本轮也没有发启用1；需审查同地址访问/平台合同及更早异步故障，仍不能直接认定具体权限或故障PC |

ctl为真实前/后读数，ffffffff表示未获得读数。ret1只证明CPU store+barrier返回；
HALT稳定不排除SQE启用时的取指/权限问题，HALT也崩溃不单独证明寄存器访问被禁止。
不再无新依据重复启用1或修改安全范围。请只补最后完整六行、是否900e，以及HALT后约20秒alive是否推进。
无需等GPU帧/Hello或采集密文dump。报告与源归档位于 `out/current/run157/analysis/`。

## 后续实测：仍900e

2026-11-05 18:10照片最后为alive4、`GPUX live s=33 W=3d02054 v=3 B=2`；用户已确认进入900e。
证据为 `patches/run157/hardware-20261105-1810.json`；未见SQE-RET、HALT读回或受控停止。
本轮没有本机CP_INIT/非0 WPTR/ZAP，但仍不能证明SQE写入完成、是必要条件或定位故障PC。
后续[Run158](run158-pre-sqe.md)保留全部前置但完全不写SQE，先排查更早异步故障。
以上发布说明和原镜像/源码归档保留，不建议重复启动Run157。
