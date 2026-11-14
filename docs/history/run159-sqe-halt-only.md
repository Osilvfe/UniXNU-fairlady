# Run159：只置 HALT 位，不置共有 bit0

2026-11-05。Run158是第一项已实测存活的完整SQE前置对照：
照片alive9，`GPUQ PRE 34/112 wr=0 pre=0 wp=0 B=2 n=574 fs=0`。
用户报告未崩溃，并在“过20秒是否继续计时”的后续问题中确认仍在计时；
没有后续alive照片，不虚构精确时长或计数。
证据为`patches/run158/hardware-20261105-1832.json`。

## 已知与未证实

| 版本 | 本机SQE请求 | 本机CP_INIT/非0 WPTR | 实测 |
| --- | --- | --- | --- |
| Run156 | 1 | 无 | 900e，无SQE-RET |
| Run157 | 3 | 无 | 900e，无SQE-RET/读回 |
| Run158 | 完全不写，只读原值0 | 无 | PRE受控停止，用户确认后续仍计时 |
| Run159 | 2，仅bit1 | 无 | 本地通过，实机待测 |

这使控制写入或其触发动作成为较强的排查方向，但还没有明文故障PC，
不能从有限对照直接认定某条store、微码取指、XPU权限或某个bit是唯一根因。

固定厂商`reference/adreno_gen8.c`的gen8_rb_start把写1描述为“Clear the SQE_HALT”，
固定主线A8xx的a8xx_recover写3暂停；差异位是bit1。
因此本轮保持bit1而不置两次失败共有bit0，使用2做位隔离，不是尝试随机控制值。
厂商和13T都没有提供“以2正常启动GPU”的证据，本轮也不把2当启动配方。
此前Run157文档把bit0称为invalidate；本次核对的固定寄存器头及Linux a6xx.xml
没有给出该位的字段定义，不能把该名称或自清推测当成已证实的硬件语义。
本轮只讨论数值上的共有bit0，不依赖该名字。
XML仅联网核对了A8XX偏移0x815，没有编译或引入额外寄存器/安全修改；
首次a8xx.xml请求404、GitHub目录API403均不是获取成功。

## 受限源码路径

除GpuSqeObserve.h及GpuStart.cpp外，生产运行源码与Run158相同。

1. 保留全部总线/固件/HFI/OOB/GX/页表和空ring前置；要求WPTR、RPTR、memptrs均0。
2. phase35先读真实原控制值；不可读/访问拒绝则116，不发写入。
3. 只写SQE_CNTL=2；记录pending/started仅用于隔离和跟踪，不代表CP已经运行。
4. store和barrier返回后才记录ret=1；重新核验实时OOB/电源/时钟许可，
   然后仅直接读回同一控制寄存器；要求低两位为2，拒绝0/1/3/全1。
   其他保留位如实显示，不把其变化擅自判成已知语义。
5. 之后1000ms只走AO/SMMU健康路径，正常停止为112/NotReady；
   不再读GX，不写非0 WPTR，不执行CP_INIT、ZAP、安全切换或sentinel。
   时钟停顿、健康失败均有界拒绝，不自动恢复、不回收backing/OOB/底票。

HALT2不是GPU成功、流水线排空或quiescence证明。
若读回2且持续存活，只能说明这项HALT-only访问/短观察闭环，
再结合1/3失败审查共有位相关动作、平台合同和实际事务；不能独自证明bit0根因。
若2仍900e，回查控制访问和平台权限/状态；仍不能把最后屏幕当故障指令。
不去绕过TRUST_CNTL、伪造secure kind5分配或移植13T的SID1/ZAP物理区。

## 验证与发布

- ASan/UBSan实际生产回调、序列及HUD：只允许一次直接store2及受许可的同地址读回；
  禁止启用1/暂停3、首CP包、非0 WPTR、ZAP；覆盖原值0/1/2/3、
  低位错误/全1、保留位、store后失去电源、17/900ms健康故障和冻结时钟。
- 完整主机回归、源码编译/预链接、early-alignment、硬件/参考合同审查、
  正确Run36 UEFI/shim/DTB及FAT/ADT/21H461根盘配对、catalog和源码归档校验。
- GPU执行/渲染/ABI等硬件资格仍未通过；本地通过不等于修复900e。

`artifacts/current/run159/UniXNU-fairlady-run159-sqe-halt-only-boot.img`

90,533,888字节；SHA256：
`bb2f7e25c4e80e0db8971b12311e9f09c5c4399ef01ea25b8281fae9d11bc129`。

只换boot；正确Run36链、21H461根盘、4GiB内存/1GiB RAM Data、cpus=1、init208、
物理写入OFF及CPU显示/触控/panic不变，仍六行HUD。
未操作手机、不采集密文dump；旧镜像与源码归档不覆盖。

预期末行`GPUQ HALT2 35/112 ret=1 ctl=0/2 wp=0 B=2 n=... fs=0`，
ctl前值不强求0，ret/前后值都来自实际路径。
若稳定，约20秒后看alive；若失败或900e，只补最后完整六行和现象即可。
无需等待GPU帧或Hello。
报告和源码归档位于`out/current/run159/analysis/`。

## 后续实测：116是本地提前拒绝，不是900e

2026-11-05 19:53照片alive8，末行`GPUQ FAIL 35/116 ret=1 ctl=0/0 wp=0 B=2 n=0 fs=400`。
用户确认后续继续计时；证据为`patches/run159/hardware-20261105-1953.json`。
store/barrier及读回已返回，但2未获相应HALT读回；本地低两位检查触发116，观察未进入。
失败路径随后复位GMU，故后续计时不证明GMU仍运行；fs400仅FORMAT，不是翻译/权限fault。
不得把零读回当已暂停或唯一根因。后续[Run160](run160-sqe-readback.md)保留为未确认117，
只读观察后快照真实FSR、不复位正常停止，仍不请求启用或首CP包。
以上原发布说明及原镜像/源码归档保留。
