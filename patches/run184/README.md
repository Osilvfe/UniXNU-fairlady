# Run184：IOSurface精确访问修复

基于冻结Run183；实机原BO8/8通过，但第一张makeSurface返回空，未达到导入。12/1不是系统错误码，不认定已证明Sandbox拒绝。

- `surface-access.patch`、`GpuSurfaceAccess.h`：补精确探针IOSurfaceRoot/type0授权，实际provider/client双向匹配，保留原required-entitlement检查。真实IOSurface方法结果按身份限定读取，不做全局Sandbox绕过。
- `gpu-probe.c`：实际打开原IOSurface服务，区分字典/数值/创建失败，保留真实IOReturn；原16轮GPU与surface检查不变。
- `GpuUserWire.h`、`GpuUserCore.h`：ABI3，仅FGPU_QUERY追加只读surface方法/状态；新签名与信任精确匹配。
- `test.py`、`access-test.cpp`：生产授权/解析器拒绝用例、真实C程序七类失败与原BO/导入/缓存/VM/PM4回归。
- `hardware-run183.json`：本轮输入照片与解释；原Run183发布物保留。

构建 `python patches/run184/build.py`，归档 `python patches/run184/snapshot.py`。
镜像 `artifacts/current/run184/UniXNU-fairlady-run184-iosurface-access-boot.img`，只换boot。
目标 `n=16/16 i=2/8 ok=1 u=21/0`。失败关注u22服务打开、u23/24 CF、u25框架空值、u32原selector0或u45原selector13错误。
本地模型/编译不是实机导入证明；保持原CPU显示、触控、panic回退、正确Run36固件和物理写入OFF。
完整记录见 `docs/history/run184-iosurface-access.md`。
