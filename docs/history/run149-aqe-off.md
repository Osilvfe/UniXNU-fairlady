# Run149：受控AQE-off的SQE/CP执行隔离

22:48实测更新：已越过START，s26/W后报告再次崩溃，无CP/ZAP完成证明。
后续安全参考核查见run149-security-review.md；不再标待测候选，不覆盖原发布物，以下保留原说明。

2026-11-04。Run148 22:25照片：
`s11/90 ack6 mem7 k5 fl1007 sz13f000 d=d00b14 rst1`。
此前非安全kind4已通过，分配数6增至7。
kind5为CSW_PRIV_SECURE，flags1007明确包含GFX_SECURE bit12，无GMU_ACC位。
不是第二个普通RAM白名单遗漏，未进入CP，也不证明旧900e是否解决。

## 正确边界

匹配KGSL通过真正的secure global memory、VMID_CP_PIXEL所有权及secure GPU domain实现这类请求。
当前移植只有非安全自有arena和SID0/5；protected ownership/secure domain尚未实现。
不能仅放宽3ff flags mask/允许kind5，不能把普通RAM地址伪装成secure成功。
将来完整AQE模式需要真实后端；本轮不猜SMC、VMID数字、secure bank或修改共享保护策略。

原始gen80200固件SHA256为259c6a9f3b59333da4d99a966dc313853b571989b35022464ceb38e9aaef4e8c。
只读核对Thumb：
- 9458调用950c并检查返回值。
- 9558设置flags1007，kind5，956c调用分配器；9574检查空结果。
- 空结果走95b6错误分支，95ce返回2；不是counter那种可选失败路径。
- 8a4 ROM分配器未在该image块内，不冒称已反汇编ROM或证明某种零句柄回复效果。

以上原字节由firmware-secure-audit.py重复检查，未修改固件。
没有尝试用零句柄/假地址成功回复去骗过START。

## 本轮隔离策略

当前只是验证固定CP包和自有fence，尚未发布renderer。
因此暂时关闭GMU AQE调度功能，保留先前漏配的AQE0硬件微码基址：
1. CORE后显式HFI feature29 enable0/data0，不仅省略enable消息。
2. 必须收到相关真实ACK后才设置aqeConfigured；aqeEnabled为0，START是第七命令。
3. 区分configured和enabled；生产输入为off/explicit，七ACK及状态匹配才允许执行CP。
4. SQE/AQE0四个基址、回读、197项管线配置、微码RO/EXEC与非特权指令ECATS均保留。
5. secure kind5/flag12继续失败即停，不改SMMU安全属性，不伪造资源或降级请求。
6. CP aperture、OOB/GX租约、RAW忙时GX隔离、签名ZAP及真实device-written fence要求不变。

这与Run146“无AQE功能且漏AQE硬件基址”不同。
这是受控SQE/CP-only profile，**不是厂商正常完整AQE启动模式**。
公共FEATURE_CTRL结构支持enable0，但KGSL通常只对有能力芯片发送AQE enable1；
当前固件是否ACK关闭、关闭后是否不再要求secure记录，必须由下一次实机验证。
如果拒绝配置，停phase14；若仍要求secure，仍停11/90，没有绕过或自动回退。
即使START成功，先前CP/900e仍可能存在，不能提前宣告修复。

## 本地验证

- 显式AQE-off ACK、START七ACK和服务在全部256个ring起点通过模型测试。
- 拒绝关闭ACK时不进入START；配置未记录、开启状态不符或ACK数缺失均禁止CP。
- off模式如果仍收到照片kind5/1007/13f000，保持零分配、停90、CM3复位，不进入CP。
- FEATURE29仅允许enable0/1与data0；HWSCHED/KPROF仍只允许enable1，任意data/未知feature拒绝。
- 保留AQE-on/历史六命令模型、319页CSW权限、全部MMU/NC/UFS/触控/panic/SCM回归。
- 编译链接、完整ASan/UBSan、hardware/reference/full-start审核、source/prelink早期对齐、
  正确Run36链/21H461根盘封装校验与源码快照回读通过。主机模型不替代实机。

## 交付

`artifacts/current/run149/UniXNU-fairlady-run149-aqe-off-boot.img`
90,525,696字节；SHA256：
`3340f8f10fbe2307c646d52e9fb52273f1917a360a9658645adac88fd2134da2`。

只换boot，21H461根盘、正确Run36 UEFI/shim/DTB、4GiB/1GiB RAM Data、cpus=1、
208项var、物理盘写入OFF及CPU显示/触控/panic不变；仍六行HUD。
未操作手机，不再采集900e；历史发布物不覆盖。
新源码归档out/current/run149/analysis/source-snapshot.tar.gz及同目录回读报告保留完整证据。
成功仍需 `GPUX s=30/0 ... cp=1 zap=1 fence=47505538`，不是仅看ACK7或Hello显示。
