# Run206：补齐标准 BO map/unmap 的定向 MIG 权限

## 已知边界

最新Run205照片的GPUE为TU cpu=2 kr=35 rpc=14/0 c=10 n=0/20480 a=0；GPUR为M6501 E6501 b0 op18/0 q0/0 r0 cm0/0/0。kr按十六进制输出，0x35=53=KERN_DENIED，不是errno35。BoCpuMap租约成功，IOConnectMapMemory64返回拒绝；后续rpc14是清理成功，不能覆盖最初错误。证据、原照片与hash保留在patches/run206/hardware-run205-20261108-2230.json及本轮analysis/hardware。

Run205已检查真实21H461 IOKit使用标准map2863；本版XNU的ipc_kobject_server_internal在调用生成MIG例程之前运行task kobject filter，并原样返回回调的拒绝码，符合cm尚无结果的边界。**实机尚未直接证明拒绝来自该回调**；本轮kg仅记录命中的实际Native请求，避免把候选位置写成已确认硬件根因。不改GMU/供电/PM4/SMMU或VM缓存属性。

## 修复与限制

原kobject策略回调始终先运行，只对KERN_DENIED及标准MIG2863/2864补精确授权。消息必须符合本版生成的完整类型大小、complex和单个send-port描述符、正确类型/处分/NDR。通过原convert_port_to_task_mig及iokit_lookup_connect_port，引用对称释放；无任何用户指针copyin或自造端口转换。

Native客户端还必须处于active、current task=owner=目标task，并通过已有root、有效签名、PID/uniqueid、vnode/CDHash等探针身份验证。持锁检查公共BO的handle/token/CPU lease、prepared descriptor、shared且非import、未poisoned、完整长度。map维持原WC和已知flags/对齐/用户地址范围；unmap要求非零对齐用户地址、无额外flags/size。获得授权只允许进入**原生成MIG例程**，其消息验证/端口转换和IOKit的真实map/unmap引用匹配、VM权限仍继续执行。不会映射私有arena/fence，也不改变其他服务/Mach trap/其他错误码。

同一轮补齐unmap2864，避免首次成功map之后立刻在释放路径遇到相同过滤缺口；不会跳过未确认DMA的引用保留或租约保护。Run205真实渲染器、探针、4KiB签名、trust及addon逐字复用，两个自己的trust条目也不变。

## 验证

新增生产decoder/dispatch的ASan/UBSan测试，直接使用本版生成MIG类型；错误长度、非complex、多描述符、错type/disposition/NDR、空/异task和错误连接均拒绝，port引用平衡。原回调及非53返回码不被改变。原文件反向补丁逐字比较，Native政策正反例覆盖token、lease、私有/import/未prepared/poisoned及flags/地址/size边界。

真正重编译并替换链接filelist中的ipc_kobject.o，连同其他12个内核对象重链；链接前冻结源码，记录依赖/对象/编译配方与符号。原Surface/worker/Turnip mapper/根盘密码学、Run36拼接、4KiB签名及指令审计继续运行。主机不能验证手机真实IPC或shader执行。

## 实机验收

镜像100,225,024字节，SHA256为9d1790d025b8f422ea77b5384bd22f6ce2d04a3c4a17c8eb1e4a90eab2e8acd5。预链接128,110,592字节，距128MiB限制6,107,136字节；13对象源码重编译/重链、原回归/新增ASan/UBSan、Run36封装/签名/指令与只读压缩策略审计通过。源码归档out/current/run206/analysis/source-snapshot.tar.gz，原Run205发布物不变。

只换boot，保持现有21H461根盘。镜像：artifacts/current/run206/UniXNU-fairlady-run206-turnip-metal-boot.img。

看完整GPUE和GPUR即可，无需等Hello。cm为实际本地map成功数/返回数/最初错误；kg为十六进制bitmask：1/2为owner map拒绝被看到/获准，4/8为unmap对应状态。kg3确认补丁命中实际map拒绝；还需cm确认标准映射结果。若kg0且仍kr35，应继续查未命中原因或其他门控，不能把它当内存/硬件故障。若kg1/5但未获准，保留拒绝并查身份/租约/消息字段，不扩大权限。

最终目标仍是M650f/E0/b0/q=N/N、N>0；不能将库加载、map成功或测试计时当成Metal/系统合成器通过。原UEFI/128MiB限制、根盘、4GiB/1GiB RAM Data/init208、UFS 30s/无重试、触控/原panic/六行HUD和物理写入OFF保持。
