# Run179：修正ad-hoc签名与panic文本捕获

Run178实测入口已触发，但exec返回EPERM，仍无用户GPU连接；不要求继续等待。
实际用户签名无CMS且CodeDirectory.flags=0，本版使用 `ldid -Cadhoc`，强制校验flags=2、无CMS、真实4KiB代码页及授权，再更新确切CDHash的owner模块。
这是确定的签名声明遗漏，不把它未经实机验证就当作EPERM唯一根因。原两个Apple模块、正常MAC/启动约束保持，不新增平台或get-task-allow授权。

`x`改为保留首个具体错误：10路径、11属性、12MAC exec、13执行权限、15激活器、16权限汇总、17Mach-O装载；成功仍为 `x=4/0`。
panic文本改为按屏幕单元捕获，正确处理清行/光标回退；占位文本不会残留、footer不再错误压到消息后，ESR/PC/FAR优先。
原panic照片模糊，根因未知；本版修的是已复现的输出机制，不宣称原panic已根治。

成功关注 `c=1 n=8/8 ok=1 p=0 e=0 u=11/0 r=0 x=4/0`；若失败，保留完整GPUUSR行或下次清晰panic即可，无需重测旧版。
镜像：`artifacts/current/run179/UniXNU-fairlady-run179-user-2d-boot.img`。
90,583,040字节；SHA256：`f0f8d87266fbf963096dec9c9247555e017cf7937745341c49d191d41f809ee6`。
只换boot，不动根盘或unixnu分区；Run36 UEFI、4GiB/1GiB RAM Data、init208、CPU显示/触控、六行HUD和物理写入OFF保持。
本地定向ASan/UBSan、实际用户签名、源码重链及独立拆包核验；尚待实机，不是Turnip/Metal/3D或Hello加速。
详见 `docs/history/run179-user-2d.md`。
