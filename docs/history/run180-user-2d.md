# Run180：修正执行路径合同和静态信任槽位

2026-11-06。Run179照片alive0xce（206秒）：`x=12/1 u=0/0 r=2 c=0 n=0/0`，GPU/GMU就绪，触控832次，Data4/0；HUD copy0，用户报告始终没有显示交接。
这次不是“用户GPU任务跑得慢”，而是MAC vnode exec阶段返回EPERM，尚无用户GPU调用。没有panic照片或900e报告，不推断本轮发生崩溃。
证据：`patches/run180/hardware-run179-20261106-2224.json`，此文件记录Run179，不是Run180实测。

## 原二进制定位

固定21H461原kernelcache SHA256 `f18b4df865405f2a287b84977d7aca745e056d656d9fc9df1662970ce2969de7`。
按当前同版mac_policy_ops定位vnode_check_exec槽258（0x810），核对AMFI初始化实际写入的钩子0xfffffff005ab7e98。
该钩子只把非空csflags或入0x300并返回0；以Unicorn执行原始ARM64指令、五种flags验证，未替换任何外部调用。
Sandbox注册表相同槽指向0xfffffff006a0a348，存在策略拒绝路径；在当前安全组合中指向Sandbox检查。没有捕获实机逐策略日志，不宣称已解码其全部规则或原路径外的新路径已放行。
原版二进制只读分析，不对AMFI或Sandbox指令打补丁。报告：`out/current/run180/analysis/exec-policy-audit.json`。

## 保持原缓存任务路径

此前借用DumpPanic任务，却把exec路径改为可写Data下的自定义目录，会改变Sandbox所见路径合同。
本版在RAM addon增加同一签名文件 `exec/DumpPanic`；在Data准备后、launchd启动前，按已有上游只读bindfs union机制覆盖 `/usr/libexec` 的运行视图。
只提供一个同名文件，原 `/usr/libexec/xpcproxy` 等低层文件仍可见；挂载验收同时检查原xpcproxy和该alias。
运行视图中的DumpPanic变为owner探针；原Root/SystemOS字节及封印不改，所有新增文件在RAM，重启消失。这不是“苹果用户态运行视图完全没变化”。
本次开机原DumpPanic诊断程序被占用，内核panic显示和保留机制不变；探针的独占RAM marker仍阻止重复GPU测试。

跟踪前要求：Data4/0/可写、两个原GPU参数、root launchd/xpcproxy、精确请求路径、执行视图stage5、只读bindfs、普通root0755、精确尺寸和完整签名文件SHA256。
随后仍正常执行namei、MAC、执行权限、Mach-O装载和代码签名。仅该PID、同一只读mount、真实规范路径、CS_VALID/CS_SIGNED和确切CDHash全部通过时，沿用原NONE启动类别适配，再执行正常启动约束。
没有全局关闭Sandbox、MAC、AMFI或launch constraints，没有添加no-sandbox/platform-application/get-task-allow授权；不伪报exec成功。
alias挂载失败时不把Data路径作为备用绕过。普通原程序、没有GPU参数的开机路径不受新跟踪逻辑影响。

## 恢复苹果静态信任位置

XNU load_static_trust_cache明确按索引决定类型：slot0为Static0，配置允许时slot1为Static1，其余是Engineering。
Run177至179把单条owner模块放到slot0，原Static移到slot1，原System移到slot2；保留字节不等于保留加载语义。原System有76条，不应因新增探针而移出其原静态位置。
Run180布局：slot0为原Static的2478条完整原记录加1个确切探针条目，重新排序并检查唯一性；slot1为原System完整模块；slot2保留原Static完整模块作为额外原样副本。
原Static所有条目的哈希、hash type、flags、constraint类别逐字节保持，原System模块逐字节保持；两个原Apple模块完整字节均在payload，不额外信任其他程序或放宽约束。
新owner授权仍只为CDHash `bbc478a36058c53b11cf94a5bca70b150486394c`，用户程序本身与Run179相同，仍为CS_ADHOC和真实4KiB SHA256签名。
这项修正恢复静态查询语义，针对显示服务依赖的共同信任前置；不能未经硬件验证就断言其是无显示的唯一原因。

## 镜像与观察

镜像：`artifacts/current/run180/UniXNU-fairlady-run180-user-2d-boot.img`。
90,640,384字节；SHA256：`bb7ee3ecdc40aafd5a093b6d23767139b45870d2ecffa12ba9c19fe55bf98fee`。
只换boot，原21H461根盘/unixnu分区不动；正确Run36 shim/UEFI/DTB/尾部签名、ADT/Data seed/配置、4GiB/1GiB RAM Data、init208、CPU显示/触控、物理写入OFF保持。
六行HUD末行把j改为m：`m=5/0 a=4/0`表示执行视图验收与四个RAM文件；不是执行成功证明。
成功重点：`GPUUSR s=5/0 c=1 n=8/8 ok=1 p=0 e=0 u=11/0 r=0 x=4/0 m=5/0 a=4/0`。
若停在m1/错误则先看视图安装；若x12/1则Sandbox仍拒绝，不能冒称已修复；x4/0后看u/r与真实连接/绘制数。
同时确认HUD copy是否从0变化、是否重新出现原CPU Hello；本版尚未接通系统GPU呈现。

本地：原AMFI指令实跑、原Static条目/原System位置/精确owner签名验证、只读alias/错误mount与权限/完整SHA损坏/短读、首拒绝保留、原用户BO/VM/PM4/像素链及panic画布定向回归通过。
真实源码重链、预链接和独立正确Run36拆包通过；原Run179 boot/源码/归档保持。尚待实机，未宣称IOKit IPC/DMA、显示恢复或长期稳定已通过。
