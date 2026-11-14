# Run150：由 HWSCHED RAW 转向独立 AP ring

2026-11-05实测补记：用户报告900e；最后屏幕为alive4、s25/W=3d02054/v1。
这是CP_SQE_CNTL写前记录，不是故障PC，无CP/ZAP完成证明。Run150撤出待测建议。
后续补齐前置条件见[Run151](run151-pre-sqe.md)，原镜像与发布归档不覆盖。

2026-11-04，按用户新增的 SM8750/13T 成功参考制作源码候选，不再只围绕首 RAW 增加探针。
参考固定版本、实测与待测分界见 [参考核查](run149-pagani-reference.md)。
Run149 实测失败；本轮没有覆盖它的镜像、原发布报告或源码归档。

## 实际更改

生产输入设 hostRing=true，AQE enabled/configure 均 false。
只发送 PERF15、BW3、CORE14、START10 四个命令；不发送 HWSCHED1、KPROF16、AQE29。
CORE/START 的 sequence、ACK 计数及最终模式一致性门控相应改为3/4及四ACK。
旧 HWSCHED/AQE 分支保留回归，不作为 AP 路线的备用重试，拒绝混合配置。
这是本地 AP 配置；当前固件的非 HWSCHED 行为尚待实机确认。

在原2MiB服务池内分配真实16KiB backing，从中取8KiB对齐 ring；另分配4KiB RPTR/timestamp页。
这种子区间方式不依赖旧分配器对绝对GPU VA的大对齐保证，也不修改既有GMU服务分配合同。
两者都是非特权专有 RW/NX GPU 映射；SQE/AQE仍是RO/EXEC，pwrup和最终sentinel保持原权限。
所有映射在激活前建立并冻结，逐页ECATS；原SID5/GMU表不改。
核对本板DTS：gfx3d_user SID0、gfx3d_lpac SID1、gfx3d_secure SID2、GMU SID5。
本轮只接SID0，不照抄13T的SID0+1、bank2、ACTLR、固件或ZAP保留区。

生产使用现有 NativeAdrenoRing/A8xx，不是另写一个模拟提交器：
绑定 ring、BR RPTR 与 BV RPTR（memptrs+8），编程SQE/AQE0和CP_SQE_CNTL=1后再交付命令。
CP init、签名PAS13/ZAP后的unsecure，以及独立CP_MEM_WRITE分别等待真实timestamp。
RPTR/timestamp和最终47505538使用不同页，不能将指针影子或旧完成值误判为写回成功。
不通过 HFI RAW131 发送这三个包，也不以 HFI ACK 或寄存器写入成功冒充执行。

AP WPTR写前先置pending并更新原末行；pending期间禁GX MMIO，仅读AO/SMMU和uncached完成页。
每次等待200ms。超时、错误完成、掉电等不确定状态保留pending和所有资源，失败采集跳过GX，
仍复位CM3而不声称GPU已静止，不释放、不重试、不直接写TRUST_CNTL。
保持原OOB/GX/AHB租约、CP安全窗口、真实ZAP与GMEM保护顺序。

## 本地验证与边界

- 内核编译、预链接、boot封装成功；完整主机回归通过。
- AP专项ASan/UBSan执行实际NativeAdrenoRing及抽取的生产doorbell；覆盖三次timestamp、
  独立sentinel、pending期间无GX读、超时/错误完成/掉电保留资源及非法初始内存。
- HFI专项覆盖四ACK、全部256个队列起点、无HWSCHED/KPROF/AQE命令、负ACK/超时、
  secure请求及模式混用拒绝。保留旧HWSCHED/AQE模型回归，不把其成功称为当前固件实测。
- 继续执行硬件参数/参考审查、源内核及预链接early-alignment、最终Android/FAT回读、
  正确Run36 UEFI与根盘/Data/ADT比对，完成后归档所有源码及证据。
- 尚未完成实机CP执行、A840v2渲染、用户态提交服务/Metal/Turnip/presenter；不是Hello加速版。

## 交付与观察

`artifacts/current/run150/UniXNU-fairlady-run150-ap-ring-boot.img`

90,529,792字节；SHA256 `61ef9995cc21d094f61648e33fe9855323242780b3e2d31f15098e38df657763`。
只换boot，21H461根盘及正确Run36链不变；不操作手机，不再采集900e。

- GMUB：目标 `s=12/0 ack=4 rst=0`；若停 `s11/90`，仍是服务被安全拒绝，不能绕过。
- GPUX：目标 `s=30/0 cp=1 zap=1 fence=47505538`，这只证明命令执行，不证明GPU合成。
- `s25/106`：ring/SQE准备；`s26/107`：CP/timestamp；`s27/108`：签名ZAP；
  `s28/109`：unsecure；`s29/110`：独立GPU写回。
- `s26/W=3d0201c` 是AP WPTR写前记录，不是旧的HFI doorbell，更不是故障PC。
  若停住，只需保留最后完整六行；不要以最后一次绘制位置断定崩溃指令。

六行HUD、CPU显示/触控/panic、4GiB RAM/1GiB RAM Data、cpus=1、208项var、
物理盘写入OFF与预链接五项资格false全部保持。
