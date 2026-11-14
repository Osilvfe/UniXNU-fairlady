# Run144：900e dump核查、GX访问租约与AHB超时保护

发布后：用户提供CP入口s26的最后照片并报告随后崩溃；未证明CP完成。
原镜像和发布快照不改，新候选为Run145；见 `docs/history/run145-cp-start.md`。

Run143用户实测进入900e。67/67个区段已完整保存在
`out/crash/run143-20261104-1857/recovered/`，共16,034,188字节，全部大小/SHA256回读和fsync通过。
关键TZ/HYP/UEFI等段有加密侧车，尚未获得明文崩溃PC；不能宣称dump已经证明某条GPU指令是根因。

本轮修复源码确认的风险，而不是从密文猜地址：
- 未持有成功OOB租约时，旧失败抓取仍可能因GX状态显示ON而读取CP/RBBM寄存器。
- GX所有实际访问现在要求本次OOB ACK、电源/时钟ON、AHB fence ALLOW且CM3未复位；
  包括位于较高字偏移的SECVID寄存器。异常/掉电/CM3已复位时不再触碰GX诊断寄存器。
- 按匹配厂商Gen8.2.1的HUB150MHz/NOC3410us配置五项AHB超时，值1b11；
  在secure CX setup后、timer/固件/GX访问前完成并回读，缺失或不匹配拒绝继续。
- 安全切换后的GMEM保护及aperture改为回读验收，不因CPU执行过write就宣称成功。
- 实际危险写入/SMC前同步刷新现有最后一行GPUX，只绘制变化字形，不新增行或整屏刷日志。
  仍保留完整MMU→vote→OOB→配置→SQE→CP→ZAP→GPU写回候选，不关闭验证或伪造哨兵。

镜像：
`artifacts/current/run144/UniXNU-fairlady-run144-gx-guard-boot.img`
90,521,600字节；SHA256：
`42d60e97e0a709f2f86787cd4b5246c907f5f6b7fff265a5e5c2e798d7ac535a`。

只换boot；21H461根盘、正确Run36 UEFI/shim/DTB、4GiB/1GiB RAM Data、cpus=1、
208项initial-var、物理盘写入OFF、原CPU显示/触控/panic保留。旧发布物不覆盖。

成功仍须 `GPUX s=30/0 ... cp=1 zap=1 fence=47505538`。
中途最后一行 `GPUX live s=<阶段> W=<实际PA> v=<写值>` 或 `SMC=<函数> v=<参数>`；
1上电、2rails、3时钟、4secure CX/AHB、5微码、6GMU MMU、7GMU启动，20–29为GPU执行各阶段。
s23/d5表示AHB fence/租约未获准，未强制打开fence；s3/28表示AHB保护未完整建立。
这不是绘制帧或Hello/Metal加速资格。900e是否完全解决仍须实机确认。

工作线程返回时清除live行，避免遮住真实失败原因。完整证据与验证入口见
`docs/history/run144-gx-guard.md`；原始dump不纳入源码快照。
