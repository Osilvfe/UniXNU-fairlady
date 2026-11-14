# Run179：修正用户签名声明与panic捕获光标

## 22:24实测更新

alive0xce（206秒）仍 `GPUUSR s=1/0 c=0 n=0/0 ok=0 p=0 e=0 u=0/0 r=2 x=12/1 j=5/0 a=3/0`。
已定位MAC vnode exec返回EPERM，补ad-hoc标志未解决此拒绝；用户报告本次始终无显示交接，HUD copy0。尚无用户GPU调用，不把它当成GPU绘制失败。
本地原版AMFI钩子实跑返回0，当前组合指向Sandbox；Run180保留缓存任务原路径，并修正owner前插导致苹果System模块移出原静态位置的问题。
显示根因尚未证明。证据位于 `patches/run180/hardware-run179-20261106-2224.json`；以下保留发布时说明，原boot/源码/归档不回写。

2026-11-06。Run178照片确认alive0x2e时 `x=1/1 u=0/0 r=2 c=0 n=0/0`，随后CPU copy7/0仍无连接。
缓存任务入口已触发，exec_activate_image返回EPERM，尚未进入用户GPU调用；不回退已通过的A2D/VM或要求继续等待。
最后一张为panic，运动模糊，原因和caller无法可靠辨认；用户决定等下次再采集，不重启复现或读取加密dump。
证据：`patches/run178/hardware-20261106-2145.json`。

## 签名修正

直接解析Run178真实Mach-O：CodeDirectory.flags为0，没有CMS槽。ldid默认未自动添加CS_ADHOC，而之前的验证只核代码页、entitlement与CDHash，遗漏了此签名类别声明。
Run179明确用 `ldid -Cadhoc -Hsha256`，验证flags精确为2、无CMS、4KiB SHA256代码槽及XML/DER特殊槽；用旧Run178文件做拒绝回归。
新CDHash为 `bbc478a36058c53b11cf94a5bca70b150486394c`；owner模块仅授权该确切哈希，原两个Apple模块逐字节保持。
不加入platform-application、get-task-allow或全局签名豁免，不关闭MAC或启动约束；原确切签名匹配后设置非系统启动类别的条件保持。
签名声明遗漏已经字节验证，是否足以解决实机EPERM仍待测试，不能先当作唯一根因。

## 保留实际首拒绝

原x1是exec_activate_image总返回，可能覆盖更早细节。本版用原子CAS保留首个非零错误，后续通用失败或成功不得覆盖。
阶段10=namei、11=getattr、12=MAC vnode exec、13=vnode执行权限、15=激活器、16=权限汇总、17=Mach-O装载；原2/3/4为签名/启动约束/最终签名。
只观测已定向的探针PID，不改变其他程序结果；所有原权限/装载/MAC钩子正常执行。正常完成仍是 `x=4/0`。
例如x12/1表示已具体定位MAC exec拒绝，并非GPU或像素完成失败；失败阶段不再由最终x1覆盖。

## Panic输出修正与边界

原panic_capture为追加文本流，但渲染逻辑会清行、回退光标并覆盖MESSAGE占位符；追加流不能表示这些操作，回放可能保留旧占位文本、错接消息和footer。
本版使用原4096字节预算的屏幕单元画布，按实际行列覆盖，清行同步清除捕获单元；不额外清整屏。
格式化前的caller/原始format仍先绘出；实际message替换占位区域，ESR/PC/FAR提前；footer固定在底部，不追加到消息流中。
停止后仍每秒幂等重绘，保留三色条/完成标记；长信息明确裁剪，不跨入像素保护区。不解除panic、不伪造继续运行或复位。

host定向回归在1216×2640与960×1920、非紧密pitch和首尾guard下覆盖清行回退、格式化原因、寄存器、footer、重复绘制和7000字节裁剪；ASan/UBSan通过。
原照片没有可解读的实际panic原因，故本版不宣称修复其根因。下次若再发生，读更完整的原因/caller再修，不要求重现旧panic。

## 验收

镜像：`artifacts/current/run179/UniXNU-fairlady-run179-user-2d-boot.img`。
90,583,040字节；SHA256：`f0f8d87266fbf963096dec9c9247555e017cf7937745341c49d191d41f809ee6`。
只换boot，不改原21H461根盘/unixnu；Run36 shim/UEFI/DTB/尾部签名、ADT/Data/配置、CPU显示/触控、4GiB/1GiB RAM Data、init208、六行HUD和物理写入OFF保持。
成功重点：`GPUUSR s=5/0 c=1 n=8/8 ok=1 p=0 e=0 u=11/0 r=0 x=4/0`，后续alive继续增长。
u/r含义沿用Run178；j/a仍只代表目录/文件，不单独证明执行。无需密集拍照，失败保留完整末行或下次清晰panic。
定向实际用户程序/BO/VM/RAW/PM4、签名与panic画布测试、完整源码重链和独立Run36拆包核验；尚待实机。
不是shader/3D、Turnip/Metal、IOSurface或Hello GPU加速。Run178的boot/源码/原始归档保留不改；本轮文档与更正硬件证据独立收录。
