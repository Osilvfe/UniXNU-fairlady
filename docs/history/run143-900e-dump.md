# Run143：900e采集与落盘验证

2026-11-04。用户确认已实际启动Run143，显示power之后的下一阶段崩溃进入900e。
上一张18:55照片仍为Run142，不能用它定位这次Run143的最后执行阶段。
USB识别05c6:900e；未刷写分区、上传loader或自动启动boot。

## 完整文件已保存

目录：`out/crash/run143-20261104-1857/recovered/`。

- 67/67个Sahara memory-debug区段文件，含load.cmm；总计16,034,188字节。
- `regions.json`保存设备区段表，`downloaded.json`保存逐文件字节数和SHA256。
- 逐文件重新打开回读，所有大小和SHA256通过；所有区段已fsync。
- 父目录`integrity-validation.json`保存校验结论。
- `capture-events.json`记录all-regions-saved在final-reset-response之前，复位响应command8。
- 原始内存及密钥包装侧车仅保留本地out目录，不纳入源码快照或Git，不输出其内容。

downloaded.json SHA256：
`15e451a9174dae021854269205e26a7c73c330227562f64aa9c57c09aef991d7`。

## 采集过程

最初仅用edl-ng的未匹配filter列区段；工具在空选择后也执行复位，只取得目录日志，未取得正文。
用户重新进入900e后，原版edl-ng 1.6.0已保存TZ_DIAG等前4项，但在下一段前USB OUT超时；
它的失败复位也超时，设备仍在900e。这批部分文件保留在`full/`，不冒充完整采集。

根据edl-ng和已安装bkerler Sahara实现核对64位内存读取协议，使用
`scripts/capture-fairlady-sahara.py --resume`恢复同次设备会话。
为完整512字节倍数的响应预留额外512字节读空间，以消耗结束ZLP；
模式恢复只请求相同MemoryDebug模式，始终不上传执行代码或发送存储写入命令。
先保存并校验所有文件，最后才发送允许的Sahara复位。主机模型测试和真实67项采集均通过。
该成功恢复支持ZLP边界处理是必要的，但不将它视为已经定位手机GPU崩溃根因。

测试入口：`TMPDIR="$PWD/out" python3 scripts/test-fairlady-sahara-capture.py`。
采集器若传输失败保留已完成及partial文件，不主动复位，以便恢复；输出路径拒绝覆盖。

## 当前能与不能推断的内容

TZ_DIAG、TZ_OCIMEM、HYP_DIAG、MDMP_LOG、XBL/UEFI等主要段呈高熵内容，
并有AES密钥包装、IV、MAC等侧车；没有可直接读取的明文panic、崩溃PC或调用栈。
不能凭这些加密字节猜测访问地址、将随机FSR解释成硬件状态，或宣称已解密。
CPUCP_RASLOG包含GRAS/RAS格式头，但没有有效错误载荷；CPUCP_LOGBUF全零。
这不等于AP/GPU没有硬件异常，也不能排除安全固件/总线故障。

Run143原镜像SHA256仍为
`5fcae13cb71005978a245eda8b6cffd81063f3c5996177a14683a03fad91f076`，
原源码快照仍为
`5787619b66d5983dab236a9aad78b43d2112b51422a5f36df1e6a6175d6a4844`。
本记录只新增采集证据，不把已发布产物改写为已通过GPU执行或渲染。

## ramparse.py 的适用边界

本机尚未找到用户所指的高通工具包，已询问其路径或链接，不能把未核对的新版本说成不支持解密。
已取得的旧公开Linux Ramdump Parser参考明确要求匹配Linux vmlinux和可读内存；
它不是通用OEM解密器，也不能直接把本次XNU Mach-O按Linux结构解析。
新版若附有匹配平台的minidump转换/解密插件，仍值得核查；是否能解密取决于该工具及匹配密钥材料，
不能仅因dump存在AES_KEY文件便假定其中是可直接使用的明文AES密钥。
即便恢复了TZ日志，也需要区分TZ固件符号与XNU符号，不能用Android vmlinux伪造XNU调用栈。

Run144增加可重复的 `patches/run144/dump-audit.py`，重新回读全部67项并检查完成保存早于复位，
只输出大小、摘要、熵和证据边界，不复制原始dump或密钥内容到源码快照。
后续源码安全修复与当前不能取得明文PC的限制见 [Run144](run144-gx-guard.md)。
