# Run184：补齐探针 IOSurface 访问合同

2026-11-07。Run183照片确认原私有BO八轮绘制/回读仍通过，但停在 `u=12/1 i=0/0`。
这个1只是第一张surface创建失败的自定义序号，不是IOReturn；当时无法区分CF字典、数值和IOSurfaceCreate失败，不能据此断言Sandbox是已确认根因。
原照片和可靠字段在 `patches/run184/hardware-run183.json`，Run183镜像和冻结源码不覆盖。

## 本轮修复

- Run181/183精确授权只覆盖FairladyGpu2D。新增IOSurfaceRoot/type0，但仍须当前task、root、成功exec、原PID/uniqueid、只读执行alias、有效签名、准确vnode/路径/大小/CDHash全部匹配。
- 不只核对provider：实际newUserClient必须分别为FairladyGpu2DClient或IOSurfaceRootUserClient，禁止错配；原required-entitlement检查不变。其他进程/服务/type/set-properties、原签名及Sandbox策略保持。
- 用户程序在创建前实际匹配、打开、关闭IOSurfaceRoot，直接保留原始IOReturn；CF字典、数值及IOSurfaceCreate的失败不再共用12/序号。
- 原三种同步IOConnect入口只对精确探针的IOSurfaceRootUserClient记录最后一次真实selector/IOReturn，不改方法参数或返回值，不打印逐调用日志。FGPU_QUERY在原字段后追加这两项；ABI升为3，新探针重新签名并替换确切信任条目。
- 创建失败时经已打开GPU连接读取该结果，在原GPUUSR末行输出；不是另做一版只加日志的镜像。已有真实surface持久pin、非连续页、双TLB、私有fence、cache维护及16轮检查保持。

核对原21H461框架指令，IOSurfaceCreate确实经过IOSurfaceRoot/type0，随后查询selector13能力和selector0创建；发布内核含准确IOSurfaceRootUserClient类。采用13T自有服务授权的限定模式，但不用仅凭进程名的全局grant。
本地Apple框架仍是宿主模型，未在Linux上实际执行；本轮授权修复能否解决实机创建失败需要测试，不能提前宣称导入成功。

## 镜像与观察

`artifacts/current/run184/UniXNU-fairlady-run184-iosurface-access-boot.img`。
90,644,480字节；SHA256 `07b2bf4127be7e279c1560923aa2f19dc0e4dcef7aca0b5b7b819ced8fdd7797`。
只换boot，不动根盘/unixnu分区。正确Run36 UEFI、4GiB RAM、1GiB RAM Data、init208、物理写入OFF、CPU显示/触控、六行HUD和已回退的panic实现保持。

成功仍看 `GPUUSR s=5/0 c=1 n=16/16 i=2/8 ok=1 p=0 e=0 u=21/0 r=0 x=4/0`。
其中必须同时有用户直接共享页检查与结束标记，不能只看i计数。

- `u22/状态`：IOSurfaceRoot匹配/打开/关闭；ffffffff表示未匹配或无连接，其他为真实IOReturn。
- `u23/1`：CFDictionaryCreateMutable返回空；`u24/序号`：第几个CFNumberCreate失败。
- `u25/序号`：IOSurfaceCreate返回空但无可用内核失败结果；异常查询时直接显示查询错误。
- `u32/状态`：真实IOSurface selector0创建错误；`u45/状态`：selector13能力查询错误。其他32..95对应selector=阶段−32。
- `u13..20`仍分别为布局/锁、导入、填充、直接检查、回读、释放及Finish的原阶段。

若失败，只需完整GPUUSR末行；不要求密集拍照，不以Hello交接速度代替导入结果。
这仍是资源导入/受控GPU 2D闭环，不是Metal/3D或Hello的GPU合成。

## 本地验证

`python patches/run184/build.py` 执行生产源码回归、8对象ARM64编译、完整内核重链、打包及独立Run36拆包；`python patches/run184/snapshot.py` 保留源码归档。
ASan/UBSan覆盖实际授权helper的类/task/type/身份/客户端错配拒绝、真实HUD解析器和七类用户创建故障；保留原BO/非连续surface/PM4/cache/双TLB/在途资源隔离回归。
原21H461公开exports、subcache UUID和全部签名页重新校验；只读复用Run183提取的框架，避免重复解包大型缓存。
详细收据在 `out/current/run184/analysis/`，原轮次源文件/依赖收据/镜像保持。
