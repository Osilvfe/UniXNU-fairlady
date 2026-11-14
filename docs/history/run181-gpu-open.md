# Run181：GPU 服务打开授权，顺带回退 panic 画布

## 最新实测：有界用户态GPU 2D闭环通过

23:27照片alive0x25（37秒）：`s=5/0 c=1 n=8/8 ok=1 p=0 e=0 u=11/0 r=0 x=4/0 g=7/0`。
真实签名用户进程打开IOKit服务，两块动态BO交替八轮GPU填充/回读，8192像素校验、BO释放、Finish及关闭均完成。
证据：`patches/run181/hardware-20261106-2327.json`。这不是只有身份grant或内核自检的计数，也不是Metal/3D/IOSurface/Hello GPU呈现；未认定长期稳定。
拍照时HUD copy0；用户随后先报告b0仍未交接，再确认1xxs后已经交接，仅此次等待较慢。没有后续copy计数，不把口述推定为具体帧数或Hello状态；尚未连接GPU到屏幕。panic回退后未再次实机触发，不宣称已验证正文恢复。
发布时源码归档 `out/current/run181/analysis/source-snapshot.tar.gz` SHA256 `9fc966e2273b505ea15e07ef576fc0a1df319b3ef14fdb2a63681df001c1cb12`，5024文件全部回读验证；生成于本次实测入库前，不覆盖原归档。

## 发布前依据

2026-11-06。Run180 最新照片确认 `x=4/0 u=3/e00002e2 r=0 m=5/0 a=4/0`：签名执行已完成，真实用户程序开始运行，在 IOServiceOpen 被拒；不是之前 MAC exec EPERM，也不是 GPU 填充超时。
第二张照片已出现原 CPU 渲染状态栏，`HUD copy=6/0 retire=5`，显示交接恢复；未据此认定 Hello/GPU 加速成功。
原始证据与照片哈希：`patches/run181/hardware-run180-20261106-2306.json`。

## GPU 主线

参考仓库 `Shad0w23333/UniXNU-OnePlus13T`，本地固定 revision `8c1829588f75490093c74d42143305d292c26114`。
`Adreno830/NativeAdrenoPublish.cpp` 明确记录：原 Sandbox profile 不认识自定义 GPU 客户端；IOServiceOpen 除 service-open 外，还经过客户端 MAC 和 filter resolver 两处门控，参考实现使用自有驱动定向 grant。

Run181 移植同一兼容思路，但收窄为本次受控探针：精确服务类 FairladyGpu2D、type0、当前 task、root、已成功 exec 的原 PID 和 uniqueid、当前文本 vnode、原只读 bindfs mount、root0755/精确尺寸/规范路径、CS_VALID|CS_SIGNED 和已固定 CDHash 全部满足才授权。
不是只靠 DumpPanic 进程名，也不给 backboardd、IOSurface 或其他服务授权；不改已有 display grant 的行为，不扩展 set-properties 权限，exec/AMFI/信任条目不变。
三处 IOKit open 门仅对这个自有诊断端口使用驱动 grant；这属于明确的局部策略例外，不宣称仍对该连接执行原 Sandbox 的拒绝结果。
尚无实机逐门策略追踪，不能断言究竟是哪一处原策略拒绝；本版同时覆盖三处参考中明确存在的门，而不再逐门输出一版。

客户端自身再次检查相同身份、管理员、当前 task/type0，仍为独占连接、最多四个16KiB BO、封闭30/17词A2D、4096字节回读、真实设备完成戳。没有任意 PM4 或伪造完成。
HUD 末行用 `g=阶段/errno` 替换已验收的 m/a 安装诊断，不增加行数。`g=7/0` 表示授权身份通过；阶段1前置/root/exec、2进程身份、3签名标志、4文本vnode、5挂载/属性、6路径/CDHash，失败 errno 为 EPERM。

## panic 回退

按用户实测反馈撤销 Run179 的 panic 字符画布改动，包括光标/清行记录、固定网格重放、footer 捕获切换与提前寄存器输出。
最终 BootProgress.c 与 Run178 逐字节一致，仅四处 RUN 标签变为 RUN181；保留原 Run113 先捕获再重绘的实现。
旧补丁、旧镜像与旧源码快照保留，标记为已撤回而非删除。两张新照片不是 panic 照片，原崩溃根因仍未知。

## 产物与验收

`artifacts/current/run181/UniXNU-fairlady-run181-gpu-open-boot.img`，90,640,384 字节。
SHA256：`43dee5dc2edbe1a202a0ff4594640b5344a5f3080a57ea46424b8a8641d70a1e`。
只换 boot，原21H461根盘不动。Run36 shim/UEFI/DTB/尾部签名独立验收，ADT、RAM Data seed、信任 bundle、配置与 Run180 逐字节相同；4GiB/1GiB、init208、物理写入OFF、CPU显示/触控和六行HUD保持。

本地真实源码编译/重链/预链接通过；生产身份检查和类/task/type 否定用例、原 panic-first 像素回读与重绘 ASan/UBSan 通过。仅五个对象替换，其余 GPU archive 成员和所有复用 link 输入哈希保持。
发布时验收目标为 `GPUUSR c=1 n=8/8 ok=1 p=0 e=0 u=11/0 r=0 x=4/0 g=7/0`，现已由23:27照片确认。
若停住，只需完整 GPUUSR 一行；无需密集拍照或再次复现 panic。g通过不代表绘制通过，n8/8且ok1才证明该有界用户接口闭环；仍不是 Metal/3D/Hello GPU 呈现。
