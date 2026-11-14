# Run200：Native 阶段入口修复与签名校验表无损压缩

修正 Run199 NativeBegin 误用启动自检固定 generation=4／syncs=8 的门槛，改为审计真实空 VM、无所有者／映射／引用／隔离，原首次启动自检仍保留固定计数。GPUR 在扫描输出之前显示，早期 device／ABI 失败无需结束 Note，报告轮询不再在旧阶段21停住；成功文件记录保留650f。

两份原签名 VerifiedRoot manifest 只进行连续重复32字节摘要的存储压缩，保留原160字节头与384字节签名。NativeUfs 分配原尺寸缓冲区、有界还原、只读保护，再调用原封不动的 RSA／SHA256 verifier 和逐块验证。原根盘、可信公钥、签名、UUID、generation、完整哈希表、运行时 vr_view ABI 不变。不删除校验或驱动，不写物理分区。

`python patches/run200/build.py` 构建并验证；随后运行 `audit.py`、`snapshot.py`。真正的 Turnip／Metal 库沿用 Run199 已固定构建，输入与原件见 `patches/run199/reference/` 和冻结归档，不重复编译第三方库。

只换 boot：`artifacts/current/run200/UniXNU-fairlady-run200-turnip-metal-boot.img`。目标 **GPUR M=650f E=0 b=0 op=…/0 q=N/N（N>0）**。失败拍完整 GPUR，M 是 Metal 阶段、E 是用户态状态，op 为首个 ABI 错误，b 为快照校验详情，r 为报告文件读取状态。尚无实机 Turnip／Metal 渲染或系统 Metal 合成资格。原 Run199 发布物不变。
