# Run153：GPU 页表几何与故障策略

Run152最后为s26/W=3d02054/v1；用户报告崩溃，但本条未再次明确900e。
该点证明首CP命令已发布到ring，不证明SQE/WPTR store或NOTIFY完成，更不是故障PC。

- GPU页表从真实IDR2.UBS选择IAS，提交/最终重建/CB0配置共用；GMU仍32位。
- 生产IOVA仍0x80000000起、PA输出36位，不多映射页面或复制13T的SID1路由。
- GPU启用HUPCF、关闭stall；保留CFRE错误记录、CFIE中断关闭和原错误轮询。
- 保留DT指定ACTLR=0x32b，不把通用实现的0x303误套本板。
- 首SQE/WPTR连续提交、签名ZAP后GMEM保护、RBBM IRQ关闭及TSB均继承Run152。

镜像：`artifacts/current/run153/UniXNU-fairlady-run153-gpu-context-boot.img`
90,533,888字节；SHA256：
`483872accd7c171a5b0a3ab1d9d2b34f4635a97f19ce72a68e3576c48a3728cc`。

源码构建；六种UBS宽度、真实CB0/指令ECATS模型、>4GiB VA与HUPCF丢失拒绝经ASan/UBSan测试，
结合完整主机回归、13T/原厂源审计及最终容器校验。本地通过不是崩溃根因或实机GPU执行证明。
HUPCF采用13T成功策略及KGSL非GPUHALT分支，不声称所有Android默认配置都如此。

只换boot，正确Run36 UEFI、同一21H461根盘、4GiB/1GiB RAM Data、cpus=1、208项var、
物理写入OFF、CPU显示/触控/panic及六行HUD不变。
关注s26的NOTIFY/BUSY/IDLE或具体s21/101失败；目标仍是s30/0、cp1、zap1、fence47505538，
尚未接入系统GPU合成。详见`docs/history/run153-gpu-context.md`。
