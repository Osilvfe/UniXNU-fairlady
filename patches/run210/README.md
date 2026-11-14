# Run210：进入IB前启用双线程与上下文初始化

Run209实机GPUE RUN s4/tx0/ack0/idle4/f0/1/x0：RAW请求已成功应答，失败在等待GPU idle，尚无完成fence。不能把ACK当成shader完成，也不能把x0当作全部GPU核心无故障。

对照myron A8xx和13T Adreno830源码发现：BOTH必须在ring/RAW进入用户IB之前选择。Run209在私有IB里面选BOTH，不能让未获取该IB的BV补读它。同时Native owner入口缺少原生上下文的时间戳/资源表/BV-BR计数清理和双SRAM初始化。

本轮成组修复：
- 先发31词、精确白名单的KMD上下文RAW：零私有fence等待、双线程同步、CP_RESET_CONTEXT_STATE(0xf)、LRZ清理、A8xx 0x449/0x5e8两项SRAM初始化及0x19f完成等待。每个新owner只执行一次；两次成功提交只初始化一次。
- 用户RAW改为30词：在IB外依次SYNC BR、UCHE flush/invalidate/WFI、BOTH与IFPC disable，再进入私有IB1；末尾原设备fence和IFPC enable。缓存入口移出根流，不重复。原GPU raw上限仍32词，不增大、不拆分用户完成fence。
- 普通用户包仍不能发CP_RESET_CONTEXT_STATE或低寄存器SRAM写入；KMD RAW只可由内部contextPending状态选择，逐词比对并绑定当前封闭私有根/owner，不开放公开ABI新能力。未知DMA保留/poison不变，不把上下文状态初始化当作失败重试或GPU电源复位。
- 第五行格式压缩为GPUE RUN s/t/a/i/f/x/ao/c：原阶段保留，s9/s10是上下文传输/idle，c为上下文是否完成，ao为原已采样GMU AO值。不在RAW期间新增GX读取/调试选择器写入，不放宽访问门控或延长超时。

实际编译执行固定myron A8xx emitPrologue，逐词核对31词上下文正文及30词用户入口前缀。模型新增IB入口线程可见性约束，能复现旧BR-only入口即使IB内再选BOTH仍卡住；覆盖KMD篡改、用户保护拒绝、上下文传输/idle失败不发用户工作且保留引用。仍非完整GPU/固件模拟，实机效果待测。

构建python patches/run210/build.py，随后audit.py、audit-packed.py、snapshot.py。只换boot：artifacts/current/run210/UniXNU-fairlady-run210-turnip-metal-boot.img。失败拍完整GPUE/GPUR两行；完整通过仍要求M650f/E0/b0/q=N/N、N>0及实际像素检查。

真实Turnip/probe/签名/trust/addon逐字复用Run209，原Run36 UEFI/128MiB上限、4GiB/1GiB RAM Data/init208、UFS30秒/无重试、触控/原panic/六行HUD/物理写入OFF保持。原发布物不改，详见docs/history/run210-native-context-entry.md。
