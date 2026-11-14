# Run206：Native BO 标准 MIG 映射权限

Run205实测是TU cpu2、kr35（十六进制0x35=KERN_DENIED）、n0/20480、a0、cm0/0/0。租约已经成功，rpc14/0只是释放租约的成功状态。不能继续把它当分配失败或GPU超时。

本轮修复标准MIG2863/2864在ipc_kobject过滤回调后的定向权限：先运行原策略，仅KERN_DENIED进入额外检查；只允许原已授权的root/有效签名探针、实际Native客户端、当前owner task，以及有CPU lease的公共非import BO。内核直接使用本版生成的MIG结构，检查完整消息长度、complex/单port描述符/类型/处分/NDR，再走原task转换与IOKit connect引用。映射只允许原WC/已知flags与完整BO范围；撤映射只向owner/同token交还原标准例程。其他返回值、RPC、客户端保持拒绝结果。没有替换用户态系统框架，也没有新增绕过接口。

标准MIG的全部验证/端口转换和IOKit map/unmap仍执行；实际映射地址/descriptor匹配及VM权限仍由原实现判定。Native自己的token、lease、shared/import、prepared、poisoned和长度检查不省略。私有命令/fence内存不暴露。

复用Run205真实Turnip库、探针、签名、trust、addon的完整原字节及编译报告，不重编译渲染器或放宽文件mmap。13个内核对象源码重编译/重链（含真正替换的ipc_kobject.o）。原Run36封装、128MiB上限、根盘、4GiB/1GiB RAM Data/init208、触控/原panic/六行80列HUD/物理写入OFF保留。

test-kobject.py在ASan/UBSan下运行生产decoder及生产dispatch分支，使用本版生成的MIG类型，覆盖错误长度/描述符/端口/NDR/其他返回码并核对引用回收；反向补丁验证其余ipc_kobject源码逐字不变。test-native-memory.py同时执行生产owner/token/lease/BO政策正反例。原Turnip mapper、Surface、GPU、scanout、签名/根盘等回归保留。主机不执行真实iOS IPC/GPU。

构建：python patches/run206/build.py；随后audit.py、audit-packed.py、snapshot.py。只换boot：artifacts/current/run206/UniXNU-fairlady-run206-turnip-metal-boot.img。

观察GPUR的cm与新增kg（十六进制）：bit1表示遇到该owner的map拒绝，bit2表示该map请求获准，bit4/8对应unmap。kg3确认命中并批准map，kgf表示两种请求均有命中；标准映射完成还需cm计数。kg0不能证明没有IPC，也不能据此猜改硬件。最终成功仍要求M650f/E0/b0/q=N/N且N>0；未实测前不宣称真实Metal渲染通过。
