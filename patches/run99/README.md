# Run99：补齐原生IOPlatformUUID的ADT输入

Run98实测configd主线程持续在gethostuuid（同版syscall142），实际ADT的chosen没有chip-id和
unique-chip-id。上游设备树指南与本机XNU原始实现均明确这两个字段用于生成/发布IOPlatformUUID。
Run99的15:14视频已确认CD/PD主线程越过上述等待点到RunLoop；仍无首帧，NE worker采到LS查询。
人工转录见hardware-20261030-1514.json，后继../run100/保留UUID修复，回查SB/BB/LS。
本轮修生成器和同版打包参数，不修改gethostuuid、IOBSDGetPlatformUUID或原生UUID算法，不返回假成功。
见[本轮记录](../../docs/history/run99-platform-uuid.md)和[Run98视频](../../docs/history/run98-network-chain.md)。

```sh
python patches/run99/build.py
python patches/run99/test.py
python drivers/BootProgress/Test/early-alignment.py out/current/run99/build/fairlady/kernel/kernel.macho --report out/current/run99/analysis/early-source-alignment.json
python drivers/BootProgress/Test/early-alignment.py out/current/run99/prelink/kernel.prelinked.macho --report out/current/run99/analysis/early-prelink-alignment.json
python patches/run99/verify.py
```

`platform-identity.patch`记录生成器与同版打包器的源码修改，构建时两份实际输入冻结到
`out/current/run99/build/fairlady/adt/`。补齐两个chosen属性后，其余ADT逐节点/属性比较与Run98完全相同。
CLI的chip-id/unique-chip-id此前只接收未转发，现按上游十六进制语义解析、校验4/8字节宽度并传入。
两者必须成对、非零且无溢出；内部缺省旧模式仅为历史重放，发布镜像必须通过本轮最终字段校验。

本轮沿用既有manifest的开发身份种子0x1570000000000001和SM8850编号0x8850，不声称读到了真实硬件ECID。
该种子不是密码、密钥、SEP身份或量产唯一标识；同种子在不同设备上会产生相同UUID。
原生算法的预期UUID为8c3431db-6611-53be-b512-fdd1660d8f1c，不作为硬编码资源写入内核。

无新增角色探针，仍PD/NE/CD和14行HUD，4 GiB/1 GiB不变；只更新控制台轮次并源码重链接/预链接。
正确Run36固件、trust、参数、工厂空seed、28原始组件与21H461根盘保持，已安装无需重刷unixnu。
这是已实测越过旧等待点的输入修复，不宣称首帧或全部服务依赖已解决。
