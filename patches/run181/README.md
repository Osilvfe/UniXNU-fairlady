# Run181：精确 GPU 诊断授权与 panic 回退

基于已发布 Run180，仅替换 `GpuUser.o`、`GpuStart.o`、`GpuProbeLaunch.o`、`IOUserClient.cpo`、`BootProgress.o`，真实源码重链，无二进制补丁。

- `gpu-open.patch`：在原单次探针身份记录中增加进程 uniqueid；每次授权重新核对 root、成功 exec、PID/uniqueid、有效签名、当前执行 vnode、只读 alias 挂载、权限/尺寸/路径与确切 CDHash。客户端仍要求同一 task、管理员、type0、有界 BO/PM4 接口。
- `iokit-open.patch`：参考 Shad0w23333 的 13T `Adreno830/NativeAdrenoPublish.cpp` 所述自有客户端 Sandbox 兼容策略，只在精确 `FairladyGpu2D` 服务、当前 task、type0 和上述身份通过时替代三处 open 策略门。其他服务、set-properties、签名和 exec 检查不变。不是全局 Sandbox 关闭，也不是仅凭进程名授权。
- `panic-rollback.patch`：完整撤回 Run179 画布/清行/重放/footer/提前寄存器打印改动；控制台与 Run178 逐字节一致，仅四处 RUN181 版本文字不同。保留原 Run113 捕获后重绘机制，不宣称原 panic 原因已修复。
- `test.py`：原 panic-first 像素解码测试、生产探针的身份/挂载/签名否定用例、生产 IOKit helper 的类/task/type 否定用例，ASan/UBSan 通过。
- `verify.py`：独立拆包，验证 Run36 固件链、ADT/Data/trust/config 与 Run180 相同，两个 archive 中仅四个指定成员变化，filelist 仅替换 IOUserClient 对象，其余 link 输入哈希保持。

构建并验证：`python patches/run181/build.py`，自动加载工具链环境。单独运行 `verify.py` 时须先加载 `out/build-support/run92/environment.json`，其中包含 mtools 路径。
归档：`python patches/run181/snapshot.py`，继承并保留 Run180 已归档源码，验证新快照回读与全部源码哈希。

产物：`artifacts/current/run181/UniXNU-fairlady-run181-gpu-open-boot.img`。
90,640,384 字节；SHA256 `43dee5dc2edbe1a202a0ff4594640b5344a5f3080a57ea46424b8a8641d70a1e`。
只换 boot，根盘/unixnu 分区不动。23:27实机照片已确认有界用户态GPU闭环通过，尚非系统GPU呈现或长期稳定证明，见 `hardware-20261106-2327.json`；panic回退后重绘尚未实机复测。
成功重点：`c=1 n=8/8 ok=1 u=11/0 x=4/0 g=7/0`；`g` 仅证明探针身份授权通过，不单独证明 GPU 绘制。
原始照片与 Run180 记录见 `hardware-run180-20261106-2306.json`；Run180 已恢复 CPU 显示交接，但 GPU IOServiceOpen 返回 NotPermitted，不能当作 GPU 已成功。

原发布源码快照5024文件完整回读，SHA256 `9fc966e2273b505ea15e07ef576fc0a1df319b3ef14fdb2a63681df001c1cb12`；生成于23:27实测入库前，不覆盖原快照。

构建记录勘误：冻结配方继承了多个 `-MF`，原Run181构建的console/gpu-start/gpu-user依赖文件实际写入旧Run180分析目录；这三个旧收据已从Run180不可变源码归档逐字节恢复，未改源文件、对象、archive或boot。实际编译命令保留原样，不能把首个-MF当作最终输出位置。后续Run182准备脚本先移除所有旧-MF再写当前目录，不重放此问题。
