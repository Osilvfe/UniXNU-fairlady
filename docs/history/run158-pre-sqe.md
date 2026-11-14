# Run158：SQE 写入之前的完整前置对照

2026-11-05。用户确认Run157也进入900e，最后为alive4、
`GPUX live s=33 W=3d02054 v=3 B=2`，无SQE-RET、HALT读回或受控停止。
证据：`patches/run157/hardware-20261105-1810.json`。
Run156启用1、Run157暂停3都没有提交本机CP_INIT/非0 WPTR，仍均900e。
这排除了“必须先提交本机首CP包”的解释，但没有证明SQE store完成、
没有故障PC，也没有证明SQE写入是必要条件；最后一屏可能早于真正故障。

## 本轮唯一运行变化

保留Run157的固件、总线底票、HFI四ACK/单档BW、OOB、GX配置、微码基址、
空AP ring、CB0/SID0及SID5、IOVA/PTE/TSB、保护表和签名PAS13。
到原SQE控制位置，只读取原值，**完全不写SQE控制**，也不写非0 WPTR、
不发送CP_INIT、不进入ZAP；不尝试另一个启用/暂停值。
原值0/1/2/3均如实显示，不把读取值当作本机写入或GPU处于暂停的证明；
全1或访问拒绝则受控失败116。

成功前置后，phase34只通过现有AO/SMMU健康路径观察1000ms，
不再读取GX控制或状态。最多10000次轮询；时钟不推进或故障有界失败。
正常结束为112/NotReady，不是GPU执行成功。
软件apPending仅保守封锁GX访问、保留OOB/总线底票/backing；
apStarted仍为false，sqeReturned为0，sqeAfter未知。
该pending标志不证明GPU实际繁忙，不尝试回收、自动重试或绕过安全机制。
工作线程结束后CPU/用户态可以继续，便于观察是否存在延迟故障。

固定参考仍是myron/a8xx 5bbeb3b、13T设备ba694e1及成功GPU源码c61a603；
Linux A8xx 05441d697f7f9a927264f4058cbbc6a03dfcac9d仅用于解释1/3控制合同。
本轮没有重新fetch，也没有把A830 AP模式认定为本板A840v2已验证路线。

## 本地验证

- ASan/UBSan执行实际生产序列、观察回调及真实HUD；直接MMIO访问、SQE写入、
  首CP包、非0 WPTR、ZAP均在fixture中禁止；覆盖0/1/2/3原值、不可读/前置拒绝、
  17ms及900ms故障、冻结时钟和真实1000ms窗口。
- 除GpuSqeObserve.h及GpuStart.cpp外，生产运行源码与Run157一致；报告结构不变。
- 完整主机回归、源码编译/预链接、early-alignment及参考/硬件合同审查。
  发布校验检查Run36 UEFI/shim/DTB、FAT、21H461根盘配对、ADT、catalog及源码归档；
  本地通过不代表实机GPU资格，渲染/加速标志保持false。

## 产物与观察

`artifacts/current/run158/UniXNU-fairlady-run158-pre-sqe-boot.img`

90,533,888字节；SHA256：
`8f83c39fb9fa882b7ade4dc0b2776e290dcb579abec51d2deef359aefe456465`。

只换boot，正确Run36链、21H461根盘、4GiB内存/1GiB RAM Data、
cpus=1、init208、物理写入OFF和CPU显示/触控/panic不变，仍六行HUD。
旧镜像/源码归档不覆盖，未操作手机，不采集900e密文dump。

| 观察 | 含义与下一步 |
| --- | --- |
| `GPUQ PRE 34/112 wr=0 pre=... wp=0 B=2 n=... fs=0`，约20秒后alive继续增长 | 完整前置在本次无写入条件下存活；与Run156/157形成对照，再审查控制访问/平台合同。不能单独定位具体故障或宣布已修复 |
| `GPUQ FAIL 34/114 ... fs=...` | 原SQE写入之前即可捕获健康故障，保留错误，不尝试首包 |
| `GPUQ FAIL 34/113/115/116 ...` | 前置、时钟或原控制可读性拒绝；报告具体错误与pre即可 |
| 任一阶段之后仍900e | 本次复现不需要本机SQE写入；回查更早配置/异步平台故障，不能凭最后屏幕锁定指令 |

过渡末行`PRE-WAIT`表示尚在无写入观察，`SQE-PRE`在原值读取前。
wr=0是本轮受限路径的源码合同，不是一次MMIO写回执。
pre=ffffffff表示尚无有效读数，不是写后值。
请只报告最后完整六行、是否900e；若PRE稳定，再补约20秒后的alive。
无需密集拍照、等待GPU帧或Hello。
报告及可复核源码归档位于`out/current/run158/analysis/`。

## 后续实测：前置对照存活

2026-11-05 18:32照片alive9，末行为`GPUQ PRE 34/112 wr=0 pre=0 wp=0 B=2 n=574 fs=0`。
用户报告未崩溃，并在“过20秒是否仍推进”的问题后确认仍然计时；不虚构后续精确alive或时长。
证据：`patches/run158/hardware-20261105-1832.json`。
这与Run156写1/Run157写3均900e形成对照，但未定位故障PC或唯一根因。
后续[Run159](run159-sqe-halt-only.md)仅置HALT位2、不置共有bit0；不提交首CP包，不改变安全边界。
原发布镜像与源码归档保留。
