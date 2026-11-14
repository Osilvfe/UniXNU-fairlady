# 组件源码目录与未来发布

更新：2026-10-31。用户要求按`NativeUfs-fairlady`、`NativeAdreno-fairlady`整理，方便以后发布，
并在此期间自行测试Run109。本次不操作手机，不重建Run109，不移动冻结构建输入，不提交或推送。
两个兄弟目录是**独立仓库的源码准备**，没有擅自初始化Git、指定用户远端或创建分支。

## 工作区分工

| 目录 | 职责 | 当前资格 |
| --- | --- | --- |
| `../UniXNU-fairlady/` | 板级集成、boot/root配对、历史补丁与实机证据 | Run110实机确认绑定/坏包计数；Run111阶段诊断＋A8xx只读预检待测 |
| `../NativeUfs-fairlady/` | 当前冻结UFS源码、辅助头、只读探针、上游测试和源码差异 | 六组宿主测试通过；不是独立可加载kext |
| `../NativeAdreno-fairlady/` | 固定A8xx公共GPU层、测试及15T硬件事实/适配计划 | 四组模型与预检通过；预检已编入Run111内核，仍无MMIO/加速 |

路径相对于`UEFI/`工作区下的项目布局。根目录README、各组件`SOURCE-MANIFEST.json`给出文件来源和资格，
不因目录名字有fairlady便宣称驱动已完成。触控暂留`patches/run111/`，只做阶段/重绑定诊断；
GPU预检只读芯片/profile与固件清单，不读寄存器、不上传固件，不为分仓改动硬件状态。

## UFS提取与安全边界

从`out/current/run92/build/fairlady/ufs-source/`读取并校验原source-build摘要，
提取实际编入当前内核、至Run109未变的生产源码，而不是拿最新上游替换工作中的UFS。
上游测试、原license、README/personality来源于记录过摘要的controller工作树；
生产源码差异另存`patches/fairlady-current.patch`。
组件根目录保留源字节，原sheng注释/personality不擅自改成“15T已验收”。

Linux首跑发现继承测试`{0ULL,UINT64_MAX}`在LP64下推导冲突，
仅改为`{uint64_t(0),UINT64_MAX}`，保存`patches/linux-tests.patch`与原/导出SHA256，不改生产实现。
初次失败日志另存Run109 analysis；修正后TransferPoll、RootLayout、RootWindowRead、RootCommands、RootPublication、RootDiagnostics六组ASan/UBSan通过。
显式`--legacy-smmu`的继承fixture仍有断言冲突，不修改旧断言或改记为通过。

实际内核仍需XNU/IOKit、VerifiedRoot、VerifiedBlockPolicy与外部板级/根认证输入。
`XNU_FAIRLADY_STORE_PROBE=1`及其他三项验证宏必须保留；否则不能声称维持当前写入拒绝策略。
当前`sheng-data-persist=0`，不把Run90旧写入配置混入该组件，不提供自动flash/boot/reset脚本。

上游LICENSE为BSD-2-Clause，但部分源码SPDX为BSD-2-Clause-Patent；原文本均保留。
**公开发布前须核实该许可不一致**，不擅自改许可、删除原作者声明或把组件标为无条件可发布。

## GPU参考与已确认的适配工作

用户提供的`zg7681/NativeAdreno-myron`默认main不是完整判断依据。
已固定**a8xx**分支`5bbeb3b8d049a637a595090319835a49e58a8b56`，真实包含A840 ring/CP/IRQ/CP-timer及BR/BOTH continuation策略。
保留原MIT代码和测试，单独带入PM4 helper及其license；四组软件寄存器模型ASan/UBSan通过。
完整submit/GMU/SMMU/hostsim和Metal用户态尚不属于本轮验证范围，不能把源码包含当作内核可运行。

新增`fairlady/hardware.json`仅存选择性的公开板级事实，不含完整DTB或个人身份属性；
`scripts/audit-fairlady-gpu-profile.py`逐项对实际DTB核对：

- GPU为Adreno840v2/Gen8.2.1、chipid0x44050a01；GMU0x03d37000、cx_misc0x03d9e000。
- 独立GPU SMMU0x03da0000，user/LPAC/secure/GMU stream0/1/2/5；与apps SMMU不是同一phandle，不能套用触控/UFS bank。
- GPU的SPI index300/80、GMU304/305均为DT编码，不是已加32的GIC中断号；窗口、clock-names与实际资源对应。
- gen80200 SQE/AQE/GMU/ZAP四项固件名从vendor配置核对；Gen8 CP_ME_INIT结构与参考helper一致。

仍需Gen8.2.1供电/时钟、GMU/HFI/AQE及secure/ZAP依赖、真实固件校验、独立SMMU/fence和native17用户态/合成呈现。
不能直接启用保留的A740默认service或GMU timer常量。
**没有GPU MMIO、固件上传、内核链接或硬件资格提升；Run109继续CPU显示。**

## 重放、验证与归档

从`UniXNU-fairlady/`执行：

```sh
python scripts/export-component-sources.py
python ../NativeUfs-fairlady/scripts/test-host.py
python ../NativeAdreno-fairlady/scripts/test-host.py
python scripts/audit-fairlady-gpu-profile.py
```

导出器拒绝覆盖已变的源码；生成manifest可刷新，逐文件记录输入和导出摘要。
不要在独立目录改完源码后以为主项目已自动采用：当前没有切换构建路径。
待组件适配验收后再明确迁移依赖和固定revision，避免破坏历史发布物。

`python scripts/export-component-sources.py --snapshot`生成`out/current/run109/analysis/component-sources.tar.gz`，
仅收manifest覆盖的源码/文档/许可证，拒绝覆盖旧快照，生成后逐字节回读验证。
私钥、Apple二进制、内核对象、镜像、固件、完整设备DTB、Git凭据和宿主测试输出不入包。
Run109主源码快照另保留组件归档及摘要报告，不覆盖Run106/107/108旧快照。
