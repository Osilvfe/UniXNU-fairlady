# Run144：900e之后的GX访问保护与AHB超时

发布后：20:18最后照片已进入CP初始化入口s26，用户报告随后崩溃。
这不证明CP完成或特定故障指令；原发布产物不改，新候选见 [Run145](run145-cp-start.md)。

2026-11-04。Run143已由用户确认进入900e，不建议继续重复启动。
67/67项dump已持久保存并逐项回读校验，共16,034,188字节；完成保存后才复位。
关键区段具有加密侧车和高熵内容，尚未获得明文崩溃PC或XNU调用栈。
本轮不能宣称dump已证明根因，也不把旧Run142照片当成本次末阶段。

## 源码修复

1. Run143失败采集只看GX power状态，尚未持有OOB租约也可能读取CP/RBBM。
   Run144从默认拒绝开始；真实OOB bit31、power/clock ON、AHB fence=0、CM3未复位才允许GX访问。
   读和写的实际适配器都检查，覆盖低寄存器和高位SECVID，不只是序列模型。
   初始化失败、丢电、fence拒绝或CM3已复位时不再用危险GX读取诊断错误；
   `rd=0`表示未取得有效CP/RBBM诊断，不把初始0称为真实硬件返回。
2. 匹配OnePlus Gen8.2.1源码明确在secure CX初始化后启用五项AHB超时。
   原路径遗漏此配置；现在按HUB150MHz、NOC3410us计算 `0x1b11`，
   五项word27810–27814逐项回读后才播种timer、装固件及进入GX。
   超时约1747.6us，介于厂商1ms最小限制与3.41ms NOC超时。
   缺写/不可读/字段不符返回28；AHB保护不能保证拦截所有TZ/XPU fatal。
3. ZAP安全切换后的BR aperture、GMEM protect与aperture恢复均回读验收；
   写被忽略时不宣告安全切换完成，也不继续提交写回哨兵。
4. 危险写/SMC之前同步更新已有末行 `GPUX live`。
   只重画变化字形，不新增HUD行，不整屏刷日志，尊重panic/scanout gate。
   工作线程早退会清除live状态，让具体错误重新显示，不把checkpoint永久挡在错误之前。

失败仍隔离并保留资源，CM3复位不是GPU完全静止的证明；不释放DMA、不自动重试。
保留原完整MMU→vote→OOB→Gen8.2配置→SQE→CP→ZAP→真实GPU写回候选，
不跳认证、不伪造成功哨兵，也不发布虚假Metal服务。

## 产物与观察

`artifacts/current/run144/UniXNU-fairlady-run144-gx-guard-boot.img`

90,521,600字节；SHA256：
`42d60e97e0a709f2f86787cd4b5246c907f5f6b7fff265a5e5c2e798d7ac535a`。

只换boot。21H461根盘、正确Run36 UEFI/shim/DTB、4GiB/1GiB RAM Data、cpus=1、
208项initial-var、物理盘写入OFF不变；CPU显示/触控/panic保留，原发布物不覆盖。
未操作手机，实机待测。

- 成功仍需 `GPUX s=30/0 ... cp=1 zap=1 fence=47505538` 四项同时满足。
- 失败请保留完整六行，尤其末行；`live s=...`是最后一次访问之前的checkpoint，不是已完成。
- live阶段1上电、2rails、3时钟、4secure CX/AHB、5微码、6GMU MMU、7GMU启动，20–29为GPU执行。
- `s23/d5`表示fence/租约拒绝；CX的 `s3/28`表示AHB保护未完整建立。
- 即使哨兵通过也只是GPU执行，不代表绘制帧、系统合成或Hello加速。

## 本地验证与证据

实际生产MMIO适配器的191项配置、OOB/fence/掉电/CM3复位拒绝矩阵；
GMEM保护/两次aperture写丢失；五项AHB超时丢写和不可读；
实际console单字形刷新、重复消息、panic/scanout gate；
所有工作线程返回清除live；CP/ZAP/PM4及原UFS/触控/panic回归。
ASan/UBSan主机模型不等于真实硬件GPU访问验证。

```sh
TMPDIR="$PWD/out" python3 patches/run144/test.py
TMPDIR="$PWD/out" python3 patches/run144/hardware-audit.py
TMPDIR="$PWD/out" python3 patches/run144/gpu-reference.py
TMPDIR="$PWD/out" python3 patches/run144/verify.py
python3 patches/run144/snapshot.py
```

dump核查报告为 `out/current/run144/analysis/run143-dump-audit.json`；
原始dump仅在本地crash目录，不纳入源码快照。首次未交付构建保存在
`out/build-attempts/run144-initial/`，最终构建不与草稿混淆。
高通ramparse工具的限制见[采集记录](run143-900e-dump.md)，实际工具包仍待提供路径。
