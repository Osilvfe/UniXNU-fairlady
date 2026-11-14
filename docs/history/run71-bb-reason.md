# Run 71：保存 backboardd 原始崩溃注释

## Run 70 照片已经推进到具体失败路径

照片 `2026-10-27-21-35-00-502.jpg` 确认 RUN70 越过绿色交接早停。
原路径、SHA256、原始 PC/回溯、匹配 UUID 的符号与反汇编保存在
`out/run71-analysis/run70-user-faults.json`；分析脚本为同目录 `symbolicate-run70.py`。

| 角色 | 本次实际现场 | 原始程序核对结果 |
| --- | --- | --- |
| SB PID 25 | SIGTRAP，PC/LR `0x1aa3d0ca8`，ESR `f2000000`，指令 `d4200000` | slide `0xea68000`，FrontBoardServices 的 `FBSDisplayMonitor` 初始化 +0x488，原指令完全一致 |
| BB PID 56 | SIGABRT，PC `0x1d107f198`，ESR=0 回退，指令 `540000e3` | pthread_kill syscall 328 返回点；栈为 libc++abi/ObjC terminate → abort |

SB 断点块的 ADRP/ADD 指令引用原始 CFString，解码原 v2 slide 指针后文本为
`failed to find the main CADisplay`。本机现有证据现在可以与上游同函数记录对应；
不能再把它仅视为待验证的猜测。但原始错误文本核对仍不是本机 runtime log 抓取，
也没有证明 backboardd 的异常与上游其他设备完全同根因。

BB 的 `_abort_message` 与 demangling terminate handler 支持未捕获异常方向；尚无实际类型和 reason。
不能把 PC 的较远最近 local-only 符号 `_memcpy` 当成当前函数，或把 SpringBoard 栈末端
的远距析构符号当成崩溃根因。分析仍使用原 20H392 映射与已解码、匹配 UUID 的符号文件。
本图 DISPLAY open=0/0、RPC=0，只描述该时刻；尚无首帧证据。

## 为何读取固定崩溃注释

上游 sheng 使用退出时扫描 malloc 区域查找异常文本。本机已定位到 `_abort_message`
会保存格式化消息的原始路径，原缓存的 Foundation、CoreFoundation 和 libc++abi 又都具有
64 字节、version 5 的 `__crash_info` 节，因此本轮使用更小的固定读取范围。
不扫描进程堆，也不安装新的用户态异常处理程序。

`OriginalCrashInfo.h` 中的只读诊断地址由原始 Mach-O section 表核对：

| 库 | 未 slide 的注释地址 |
| --- | --- |
| Foundation | `0x1dcd6a3a8` |
| CoreFoundation | `0x1dcdd68a8` |
| libc++abi | `0x1dee72e20` |

地址只适用于本机准确的原始 20H392 cache，主 UUID 为 `8f970452c9e33e88b114feb1864bc9e0`。
分析脚本同时验证源码 UUID/地址与实际原始 header/section 表一致，避免误用上游不同系统的偏移。
运行时先从当前 task 的 cache 基址加实际 slide 读取并逐字节核对 UUID，不匹配即停止；
随后分别验证 version=5，再尝试 message 与 message2 两个 char 指针。

采集沿用 Run 69/70 的同 PID、IRQ 开启、释放探针锁后的普通退出路径，只针对首次 BB/SIGABRT。
上限为 16 字节 UUID、三个 40 字节注释前缀及六个最多 256 字节字符串，即最多 1672 字节。
加法溢出、无效指针、copy 错误和缺失注释均作为诊断失败，不阻止原退出。
记录优先选择含 `reason:` 的消息，其次含 `exception` 的消息，其余为低优先级。
控制字符替为空格，超长保留有界前缀。原始文本留在 RAM，后续同名退出不覆盖。
注释本身可能为空或只包含异常类型；目前没有承诺一定能获得完整 reason。

## 固定屏幕与校验

正常 UI 区仍为原来 12 行，SB 四行 PC/六项回溯保留，BB 前两行 PC/slide 保留。
有注释时，BB 后两行改成 `BB why FND/CF/CXX ...` 和续行；若有 `reason:`，屏幕优先展示其后的原因。
`~` 表示可见文本截断。缺失注释时保留一行 BB 回溯，并显示 `BB why unavailable e...`。
采集路径只记 RAM，无每事件绘屏；panic 保留固定内容并冻结。

24 条主机检查命令通过：增加 UUID 不匹配只读一次、注释版本拒绝、指针/slide 溢出、
消息排序、截断/字符清理，以及真实 exit hook 的 IRQ、首次保留和不绘屏检查。
实际 framebuffer 解码验证两种尺寸下的原因面板与 panic，合成双故障现场仍在 37 行预算内。
源内核与最终预链接内核均执行实际 ARM64 物理入口的对齐检查，通过 Run 70 修正的路径。

本轮从当前源码编译 BootProgress C/Entry.S，复用哈希不变的 Run 69 其他对象并完整重链接。
重链接前先逐字节复现 Run 69 基线，源编译/链接配方和输入哈希均保存到分析目录。
实际对象无编译器 runtime 清零/复制 helper 和 FP/SIMD 指令；新头文件的哈希单独记录。
原 26 个组件可执行段哈希、正确 Run 36 Shim/UEFI/DTB/signature、参数、ADT、原始 trust、
RAM Data 种子和 512 MiB owned window 均保持不变；相对 Run 70 只替换 FAT 中内核。
原生签名特征、固定 RELEASE DarwinBoot ADT parser、FAT/APFS 只读检查通过。
五项预链接资格仍为 false，Run 71 待实机。本轮定位注释，不绕过主显示断言或改变异常、签名、根盘策略。

源码增量、归档和精确重放清单保存在 `patches/run71/`；Apple 二进制、缓存符号、磁盘镜像及私钥不进入源码归档。

```text
UniXNU-fairlady-run71-bb-reason-boot.img
75,857,920 bytes
SHA256 fd5782a6713305e106691623227eaa4288dbb724ef1b1b564cbf1312fea04cc5
source kernel 3aa9d0ec7191abfda242f7da80fa8b610b86c0f8c08a473e63d4e19213ec5887
prelinked     7ecaac40c2eb603d62a6cac2b53deebd8330a4977eab74c22ba6735c4dea7314
```

在父目录临时启动：

```sh
fastboot boot UniXNU-fairlady-run71-bb-reason-boot.img
```

确认 RUN71 后拍包含 `BB why` 的完整屏幕即可；无须抄数字或连续拍很多张。
后续根据原始异常原因选择显示发现、服务依赖或 ABI 的源码兼容修复。
