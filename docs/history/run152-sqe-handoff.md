# Run152：首个 SQE/WPTR 交接与安全顺序

## 实机补记（12:42）

最新照片为RUN152、alive4、s26/W=3d02054/v1。用户报告崩溃，但本条未再次明确900e。
没有NOTIFY或CP完成证明；不能把最后绘制点当故障PC，也不能由s25变s26宣称硬件推进。
只可从源码推断首CP命令已发布到ring。见patches/run152/hardware-20261105-1242.json。
原发布镜像和快照不改，下一候选见run153-gpu-context.md；不建议原样重复启动。

2026-11-05。Run151照片`IMG_20261105_121625.jpg`，用户明确报告“900e前最后一屏”。
可读RUN151/21H461、alive4、4096/4096M及`GPUX live s=25 W=3d02054 v=1`。
原照片hash和观察在`patches/run151/hardware-20261105-1216.json`。

## 这张照片能说明什么

按Run151源码，真实CB0、两级halt清零、64槽保护与ring映像检查已经返回成功；
这是控制流推断，不是屏幕直接提供的逐项回读证据。不能说这些改动已经解决900e。
W是写前记录，而同phase的R通常不重绘：最后W既可能对应SQE启动，
也可能掩盖紧随的SQE回读或CP/RBBM健康检查。没有故障PC、首WPTR或CP完成证明。
本轮不操作手机，不再收集密文dump，不把最后绘制点当成崩溃指令。

## 对照13T成功旧链

仍使用d414fff设备和c61a603 GPU版本，不把新standalone的编译通过当成实机加速证据。
本轮把原始`NativeAdrenoA830HwInit.cpp`、`NativeAdrenoGpu.cpp`固定在reference并校验hash。
成功链的HwInit配置明确跳过GMEM保护，finish在签名ZAP及unsecure fence之后才写它。
通用GPU启动也在CP fence完成之后才安装/编程IRQ；不是刚配寄存器就开启IRQ投递。
本地此前把整个Gen8非上下文表提前照搬，又开启RBBM IRQ但没有对应GPU中断处理器。
这是具体的合同差异，不足以单独证明哪一项造成了本板900e。

## 合并的源码修复

1. `gpuApPrepare`只准备/回读ring和微码基址，不再提前放行SQE。
   NativeAdrenoRing先校验并发布CP_INIT及真实timestamp，首次doorbell才启动SQE。
   写前先设置pending，然后连续写SQE=1、barrier、WPTR；两次store间无GX读取和HUD绘制。
   因而移除了“SQE刚启动、尚未提交首命令就读取SQE/健康/RPTR”的窗口。
   这是本地冷启动调整，不冒称13T逐指令同序；厂商路径也没有在SQE启动后立即回读诊断。
2. pending期仍只访问AO/SMMU和未缓存completion页；真实timestamp完成后才回读SQE=1、CP/RBBM。
   SQE写丢失、超时或完成值损坏均不能报成功；不重试、不释放不确定DMA资源。
3. RBBM IRQ投递置0并回读，后续profile保持0；CP/RBBM/SMMU故障状态继续轮询，
   不清除错误冒充成功。将来真正接入GPU中断处理器后才能启用投递。
4. GMEM保护从初始表移出，在签名PAS13/ZAP及unsecure fence之后保留既有写入/回读。
   仍用SM8850的0x12000000，不套A830值；初始profile从207行变为206行。
5. 现有末行保留，s25–26的SQE/CP/RBBM关键R立即重绘，不增加HUD行或高频日志。

未改native32 TSB安全窗口、实际SID0/CB0、SID5、gen80200固件、真实内存权限，
不连接LPAC SID1，不使用TRUST_CNTL绕过，不伪造secure分配，不重启HWSCHED RAW。
AP PERF/BW/CORE/START四ACK及CP→签名ZAP→unsecure→独立GPU写回的成功标准不变。

## 本地验证及边界

- 实际NativeAdrenoRing和生产doorbell在ASan/UBSan中执行，确认首次command/fence已经发布才启动。
- SQE/WPTR之间的任何GX读或checkpoint会使夹具失败；只启动一次，后续只提交WPTR。
- 无效命令不启动SQE；模拟启动写丢失、超时/掉电/错误completion与完成后的错误SQE回读均拒绝。
- 实际configureGpu覆盖206项profile、IRQ屏蔽回读失败、64保护槽及后续GMEM写入；
  独立源审计验证GMEM在签名ZAP/unsecure之后，以及TSB和其余配置不变。
- 完整内核源码编译/预链接、主机回归、源内核/预链接early-alignment、Run36 UEFI/FAT回读
  和源码归档验证均作为发布检查；报告位于`out/current/run152/analysis`。

以上不证明900e根因，不证明CP/ZAP已在实机完成，也不代表Metal/Turnip或Hello已GPU加速。
若仍在首次启动处900e，普通CP取指/DMA的VMID/XPU权限及实际故障PC仍是未排除项；
ECATS翻译成功不能排除它们。不为省迭代而放宽签名、安全路由或虚构成功。

## 镜像及屏幕观察

`artifacts/current/run152/UniXNU-fairlady-run152-sqe-handoff-boot.img`

90,533,888字节；SHA256 `bd36938b17018602450fdab1a27f5bda4132600077a7a367da18bf7eb552321a`。
只换boot，同一21H461根盘、正确Run36 UEFI/shim/DTB、4GiB/1GiB RAM Data、cpus=1、
208项var、物理盘写入OFF、CPU显示/触控/panic、六行HUD和五项资格false均不变。

- s25现在只配置ring；SQE启动记录移至s26。
- `s26 W=3d02054 v=1`：首次SQE/WPTR连续写入前的记录，仍不是故障PC。
- `s26 NOTIFY=3d0201c`：两次store已经返回，不等于CP完成。
- `BUSY/IDLE`：实际timestamp等待/完成；之后R显示SQE/CP/RBBM读取边界。
- 成功仍须`GPUX s30/0 cb=0 cp=1 zap=1 fence=47505538`；不把Hello的CPU画面当GPU验收。
- 如果再次900e，保存最后完整六行即可，无需再测试Run150/151或重新收集密文dump。
