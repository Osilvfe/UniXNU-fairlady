# Run147：AQE启动契约与CP全链路审核

21:55实测更新：s11/90/ack6/mem6/k4/fl33f/sz13f000/rst1，AQE协商已通过，
START非安全CSW RAM被本地误拒绝，未进入CP。本次无900e不证明旧CP崩溃解决；后续见Run148。
证据patches/run147/hardware-20261104-2155.json；原镜像和发布归档不覆盖，以下为发布时说明。

2026-11-04。Run146末行 `GPUX live s=26 W=3d7e650 v=1`，alive4，用户报告随后崩溃。
该PA对应HOST2GMU_INTR_SET，W在写入前显示，并非崩溃PC。
同一doorbell已用于前面的成功HFI命令，新RAW触发的固件处理、取指或异步安全错误同样可能晚于它。
没有从密文dump取得明文PC；按用户要求不再采集900e，不要求为诊断重复启动旧版。

## 确认缺口及配套修复

匹配厂商graphics revision d447f713、平台fc30e541；myron/a8xx仍为5bbeb3b。
Gen8.2.1硬件能力包含ADRENO_AQE；本地虽然上传了AQE固件，却没有完成协商、微码基址和管线配置。

1. 按HWSCHED路径，在CORE_FW_START之后、START之前发送HFI_FEATURE_AQE=29。
   仅成功ACK后标记aqeEnabled；生产要求七ACK和匹配序号，不能套用旧第六命令header。
   AQE协商拒绝停phase14，不进入START或CP；未协商也拒绝直接START。
2. stage25编程并回读SQE 0x816/817、AQE0 0x818/819。
   AQE backing必须有效/页对齐；四个基址任何不符均停106，禁止RAW。
3. 按gen8_start的能力门控，为AQE0/1的pipe4/5都配置APRIV、SW/HW fault masks。
   厂商对这两组掩码以ADRENO_AQE门控，并不以LPAC运行状态门控，因此共197项，而非只补AQE0的194项。
   AQE1微码基址仅在LPAC运行时才编程，本轮不写0x81a/81b，不启用LPAC/AQE1执行。
4. CONTEXT_BAD150原先被当未知消息，且64字缓冲会拒绝完整fault。
   新接收器有显式capacity、最大255字、环绕/对齐/available检查；旧64字调用仍保持安全。
   匹配Gen8固定九字头，不拿实际core5.3.48或HFI2.7.1的版本号猜结构。
   section为单字type16/dwords16，FAULT_REGS键值成对校验，未知section安全跳过。
   保存error/context/ts及CP/AQE/AHB等首个已知key/value；畸形消息返回96，已解析fault返回95。
   AO故障并发时先有界读取MSG/DBG中的fault，不继续分配、不读GX；既有末行显示GMUF，不加滚屏。

这些是确认的源码差异及错误信息丢失修复；**尚未证明AQE遗漏就是本次崩溃因果根因**。

## 全链路核对

| 范围 | 本轮结论 |
| --- | --- |
| 固件与微码 | gen80200 SQE/AQE/GMU/ZAP匹配；去4字文件头、RO/EXEC与真实指令ECATS保留 |
| HFI/PM4 | cmd131/type0、11字CP_INIT、奇偶校验、四字对齐、队列布局与doorbell均与厂商/myron一致 |
| GPU MMU与安全窗口 | SID0自有表冻结、低32地址避开secure TSB、所选bank的CP aperture保留；不改GMU SID5 |
| 上电及GX访问 | ARC/clock/secureCX/GBIF/五AHB超时和OOB租约保留；RAW pending/busy及失败采集不碰GX |
| 可选启动分支 | 不盲目移植A740 ring、RSCC wake、V500不适用的HUM/DORA；LPAC/IFPC/preemption继续关闭 |
| 认证与实际执行 | CP后签名PAS13、unsecure、GMEM保护和只有GPU写出的fence仍为完整成功条件 |
| 失败资源 | 不自动重试或释放DMA backing；CM3复位不冒称GX/DMA已静止 |
| 尚未实测 | 实际GPU取指/XPU权限、AQE运行、CP ACK、ZAP和真实device-written fence仍未验证 |
| 尚未实现 | 通用提交、动态VM、图形用户ABI/Turnip/Metal、热管理、暖启动、恢复及正常GPU关机 |

ECATS通过不是实际DMA/XPU访问许可证明，AHB保护也不能保证兜住所有TZ fatal。
本轮不是“已排除一切后续故障”；完整机器可读清单为full-start-audit.json。

## 验证和交付

ASan/UBSan覆盖七命令START及服务、全部256个ring位置、AQE负ACK/缺协商、
四个基址回读拒绝、255字fault完整读取/环绕/截断/packed sections/未知键与并发AO故障。
原全量触控、UFS、panic、NC内存、MMU、权限、SCM/隔离回归均保留。
本地编译链接、hardware/reference/full-start审查、source/prelink早期对齐、
容器/Run36链/根盘身份校验及源码快照回读均通过；主机模型不替代实机。

镜像：`artifacts/current/run147/UniXNU-fairlady-run147-aqe-contract-boot.img`
90,525,696字节；SHA256：
`2e72d2e622aa50d3a3536d77dd747819544ceb01ea9e61c943418c27e8b9ab5d`。

只换boot；21H461根盘、正确Run36 UEFI/shim/DTB、4GiB/1GiB RAM Data、cpus=1、
208项var、物理盘写入OFF、原CPU显示/触控/panic不变。未启动或刷写手机，不再采集900e。
旧Run146镜像及发布快照保留，新的实测记录不回填旧归档。
新源码快照：`out/current/run147/analysis/source-snapshot.tar.gz`，
其回读/大小/哈希在同目录source-snapshot-validation.json。

成功仍需 `GPUX s=30/0 ... cp=1 zap=1 fence=47505538`，不是单看ACK，更不是Hello GPU渲染。
若失败，只需最后完整六行，优先GMUF e/k/v；last live仍只是最后记录点。
