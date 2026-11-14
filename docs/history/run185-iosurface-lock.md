# Run185：IOSurface锁/解锁的独立Mach trap合同

## 14:27实机验收通过

`GPUUSR s=5/0 c=1 n=16/16 i=2/8 ok=1 p=0 e=0 u=21/0 r=0 x=4/0`，alive0x2b（43秒）。
两张真实IOSurface的创建/锁/持久导入、八轮GPU写入、用户直接8192像素及24576保护字检查、内核交叉回读、撤映射/解除固定/释放、Finish与关闭全部通过；原八轮BO自检保留。
证据 `patches/run185/hardware-20261107-1427.json`，原照片已保存工作目录。Run185固定为IOSurface导入/受控2D实测基线，不再重复制作导入诊断版。
这不是Metal/3D/Hello GPU合成，也不据43秒照片判定长期稳定或UFS超时已解决。图中copy0只描述这一时刻，不证明显示交接回归。
原发布源码快照5745文件已完整回读，SHA256 `3dbc490e8cf741b28606cad6d189967746e7f0d5b98cd6405273f9062babff3e`；生成于实测前，不覆盖原归档。

## 发布输入与实现

2026-11-07。Run184实测 `n8/8 i0/0 u13/35`，已经创建IOSurface并通过布局校验。
0x35是KERN_DENIED，不是导入错误；旧u13同时覆盖初始lock和unlock，照片不能独立区分是哪次调用。
第二张panic明确为UFS根盘READ超时；当时CPU显示copy147/0，不能当作GPU导入崩溃或显示未交接。
原照片及可靠字段：`patches/run185/hardware-run184.json`。Run184及更早发布物保留。

## GPU主线

原21H461 IOSurfaceLock/Unlock通过快速trap2/3进入Mach trap100，而不是创建使用的IOConnect外部方法。
Run184仅覆盖服务打开与IOUserClient方法策略；ARM64 mach_syscall在进入IOUserClient之前还有独立任务Mach trap过滤，能返回KERN_DENIED。

`mach-trap-gate.patch`仅给trap100增加限定判断，不修改任务过滤位图，也不取消其他Mach调用或debug-rejection检查。
`SurfaceMachGate.h`、`GpuSurfaceAccess.h`要求：

- 原已固定签名探针、root、成功exec、PID/uniqueid、只读执行alias、准确vnode/路径/大小/CDHash全部匹配。
- 只允许当前task端口空间实际查得的IOSurfaceRootUserClient，provider必须准确为IOSurfaceRoot；查找引用配对释放。
- 只允许lock2/unlock3、32位非零surfaceID、本程序使用的读/写选项0/1、有效对齐seed地址及三个空闲参数为0。
- 原IOUserClient trap过滤、原目标查找和原trap实现继续执行；不自行调用不透明IOSurface内核ABI，不对所有IOKit端口放行trap100。

快速trap也进入既有、按精确身份限定的结果记录。用户错误阶段26/27分别区分初始锁/解锁，28/29区分读回锁/解锁；若实际进入客户端trap后返回错误，使用62/63并保留原始状态，避免再把前置过滤与驱动内部错误混为一谈。
真实IOSurface导入、四页持久引用/非连续映射、双TLB、私有fence、物理cache维护、直接共享页/保护区检查均保留。新探针重新签名并仅替换自己的信任项。

## UFS支线

照片为READ(10)、首次e00002d6/OCS0f、end=Timeout；未取得有效SCSI响应，不能误说是签名/根盘校验失败，也不能说已定位硬件挂起原因。
原生产hostRead4k给每次读仅1秒绝对期限。将只读SCSI读命令期限改为30秒，避免在繁忙启动/设备延迟期间过早把整个根盘判死；NOP/query/写入等其他期限不变。
这只是针对过短期限的修正，仍需实机排除真实UFS硬件停滞。超过30秒仍失败并保留DMA/缓冲区隔离，不reset、不取消、不重发、不伪造成功，也不放松根盘完整性和物理写入OFF。
不改panic渲染实现；本次照片已证明原panic正文能正常显示，不能重新引入曾撤回的画布补丁。

## 镜像与观察

镜像 `artifacts/current/run185/UniXNU-fairlady-run185-iosurface-lock-boot.img`。
90,644,480字节；SHA256 `1b5362944be74754208fde1195518893da7d4e1807352bb1f231e34613dc0a6c`。
只换boot；正确Run36固件、原21H461根盘/unixnu分区、4GiB/1GiB RAM Data、init208、物理写入OFF、CPU显示/触控与六行HUD保持。

成功仍看 `GPUUSR s=5/0 c=1 n=16/16 i=2/8 ok=1 p=0 e=0 u=21/0 r=0 x=4/0`。
失败只需完整GPUUSR末行；若再panic，补完整静止照片，不要求密集拍摄。
发布后资源导入已通过本页14:27实机验收；仍不是Metal/3D/Hello GPU合成。

## 本地验证

10对象真实ARM64编译、完整源码重链、独立Run36拆包通过。原Apple信任模块/条目不变，仅替换新探针CDHash；旧复用对象哈希验证通过。
ASan/UBSan执行实际Mach入口helper与端口授权helper，覆盖其他127种调用号、错误类/provider/端口/索引/参数/身份、引用配对、真实HUD解析器及11类用户创建/锁失败。
原BO/导入/缓存/双TLB/PM4/在途保留资源回归通过；Apple框架/IOKit/硬件在宿主仍为模型，不能冒充实机通过。
UFS生产命令路径验证1.5秒延迟读能完成、30秒真实期限仍拒绝、短读/坏响应/错误sense/非法范围及后续隔离保持。
命令 `python patches/run185/build.py`；源码归档 `python patches/run185/snapshot.py`，详细收据 `out/current/run185/analysis/`。
