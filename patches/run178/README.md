# Run178：修正用户程序实际启动

继承Run176实测资源/VM和Run177有界用户接口；保留旧boot、源码和原归档，不重复旧自检等待。

同版13T记录明确指出21H461 launchd使用 `/System/Library/xpc/launchd.plist` 缓存，不会因系统LaunchDaemons union而执行新增/替换任务。
本版接入首次root launchd/xpcproxy的DumpPanic入口，只定向到RAM中确切签名的 `fgpu-probe`；目标缺失/模式/挂载/启动参数不符时原行为保持。
仅该程序通过签名有效位、原路径、root0755、RAM Data同挂载与确切CDHash验收后，改为非系统启动类别；不关闭MAC启动约束、AMFI或根盘校验。
另按目标缓存修正IOKit install name为 `Versions/A/IOKit`，重签用户程序、更新精确owner信任模块；原Apple模块保持。

原六行HUD末行读回RAM报告，成功重点：`c=1 n=8/8 ok=1 p=0 e=0 u=11/0 r=0 x=4/0`。
`x=0`未触发定向入口，`x=4/0`内核签名路径完成；`u`为用户阶段/错误，`r`为读取errno。`u=0 r=2`仅说明报告不存在，不能独立断言dyld失败。
报告每秒在GPU提交锁外只读一次，要求36字节、root0600普通文件、NOFOLLOW及Data同挂载；成功后停止读取。无物理存储写入。

镜像：`artifacts/current/run178/UniXNU-fairlady-run178-user-2d-boot.img`。
SHA256：`3a30a33725ae387af753c9f7ddba379eebd495b1a57168b2e035b959ece4b0c6`；90,583,040字节。
只换boot，不改unixnu/Root/SystemOS；Run36 UEFI、CPU显示/触控/panic、4GiB/1GiB RAM Data、init208保持。
定向host ASan/UBSan、真实源码重链及独立拆包核验；尚待实机，不冒充用户态IPC/DMA或Turnip/Metal/Hello加速。
详见 `docs/history/run178-user-2d.md`。
