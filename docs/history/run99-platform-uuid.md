# Run99：修复gethostuuid所需平台身份输入遗漏

更新：2026-10-30。实机视频已确认越过旧gethostuuid和profiled主线程等待，仍无首帧；本轮修正缺失ADT输入。

## 证据链

Run98视频中PD仍等NEHelper；nehelper主线程在RunLoop，worker取得SystemConfiguration的
`wait_for_PreferencesMonitor`等待。configd PID37的主线程从g17到g33反复在syscall142。
同版syscalls.master确认142为gethostuuid；**不能仅凭角色名称假设IPC接收端或完整死锁环**。
完整转录、符号化与限制见[Run98补记](run98-network-chain.md#实机补记2026-10-30-1138视频)。

独立解析Run98实际封装的ADT，chosen确实同时缺少chip-id和unique-chip-id，不是模型/iPad身份判断。
本机链接的XNU原始实现：IOPlatformExpertDevice::generatePlatformUUID要求8字节unique-chip-id与
4字节chip-id，按固定命名空间的SHA1生成v5 UUID；缺字段不生成资源。
gethostuuid进入IOBSDGetPlatformUUID等待IOPlatformUUID资源，零超时参数在此语义为无限等待。
上游`docs/porting/device-tree.md`也明确记录同一要求；副本在Run98视频分析目录的upstream下。
此前审计遗漏了这条平台身份链，本轮补正；不因此认定其他显示/用户态问题已经全部消失。

## 源码修复

- make-fairlady-adt.py增加成对、非零、无溢出的32/64位输入，按little-endian写chosen的chip-id和
  unique-chip-id，与manifest中的CHIP/ECID保持一致。CLI此前接收但忽略的两个参数现真正转发，按上游十六进制解析。
- Run92共用同版打包器增加可选身份参数，默认旧行为用于历史重放；Run99显式提供并独立验证最终FAT内ADT。
  board.toml补齐chip_id配置，正常CLI可接收外部unique-chip-id，不能把未提供种子的旧内部模式当当前发布验收。
- 沿用既有manifest的开发种子0x1570000000000001、SM8850编号0x8850，**不是实读硬件ECID或量产唯一标识**。
  不构造SEP/密码/数据加密保护；此种子跨设备相同会导致同UUID，不应用作秘密或安全身份。
  原生算法预期8c3431db-6611-53be-b512-fdd1660d8f1c，不在内核中硬编码此UUID或替换系统调用返回。
- 最终ADT删除新增的两项chosen属性后，与Run98整棵树精确相等；manifest、random-seed、软件身份、
  compatible、内存、内核参数均不变。固件/BootShim/DTB、trust、seed、21H461根盘和28原始组件不变。
- 沿用PD/NE/CD、16帧/四页/g与14行HUD，没有新增角色或服务禁用、Setup完成标记、用户态指令补丁。
  4 GiB owned RAM/1 GiB RAM Data、cpus=1、物理持久写入关闭，重启仍丢失Data。

## 验收

生成器10项测试通过，包括CLI参数实际转发、字段宽度/端序、manifest一致、零值/溢出/半对输入拒绝。
宿主在ASan/UBSan下直接编译并执行XNU原始generatePlatformUUID的ARM源码分支，验证正确4/8字节输入
生成上述UUID，以及缺chosen/缺属性/错误长度不发布。此测试用宿主API替身，不等于手机原生资源已发布。
旧三种观察模式、四页一致、引用归还、阻塞后端与非阻塞前端、真实14行绘制/RPC返回回归通过。
源内核与最终prelink的实际ARM64 MMU-off对齐通过，独立Android/FAT回读通过；原UUID代码路径未打补丁。
原固件、trust/seed/config及所有复用摘要核对，非probe显示archive成员不变；Run98旧成品验证回归通过。
源码patch对冻结前后生成器双向检查通过；报告和冻结源在out/current/run99/，没有操作手机。

源内核SHA256：43a14763b8388f8734bf9696f4d2e58b9d7b4f616d181e4b783ebe91aaa3ab00。
预链接SHA256：c70b89adfe2b30b0ea913a00e4eeb852ca548638292fe33e9f698189c7ea87ae。
五项预链接运行资格仍false，修复效果及非空白首帧必须实测。

## 产物与验收点

```text
artifacts/current/run99/UniXNU-fairlady-run99-platform-uuid-boot.img
90,165,248 bytes
SHA256 8397792091a2b9669925be5a608035af6f8fee206aea2b1f78d70da34c148426
```

仍配Run92的unixnu-root-21H461.img，已安装无需重刷unixnu。

```sh
fastboot boot artifacts/current/run99/UniXNU-fairlady-run99-platform-uuid-boot.img
```

确认RUN99、4096/4096M。重点看CD主线程t=142是否持续消失、PD/NE等待栈是否改变，以及copy/retire/sample。
约90秒后录一分钟完整HUD即可；没有t=142本身不等于服务全部完成，copy计数变化也不自动等于非空白UI。
若出现EXIT、panic或图像变化，优先拍完整屏幕，不要求继续补拍旧Run98。

## 实机补记：2026-10-30 15:14视频

输入/home/osilvfe/Downloads/2026-10-30-15-14-40-420.mp4，123.191033秒、311,590,632字节，SHA256
eed7ab9b49253582646e667c43711d2d27042c29749e59239ba7b6798e179277。
关键帧在out/current/run99/analysis/video-1514/，人工转录patches/run99/hardware-20261030-1514.json，
符号化out/current/run99/analysis/hardware-20261030-1514.json；重新验证21H461原始main/symbols UUID及签名代码页。
本次slide=0x1df58000，PD131/NE119/CD37，不沿用旧启动的slide/PID。

- 索引帧覆盖alive=0x2b至0x9a（43–154秒），仍4 GiB/1 GiB、Data s4/e0/init205/W=OFF；
  末尾可用828164/1048576 KiB，ro0，已观察lsd写3838次/同步25次/fail0。copy/retire/sample n仍0，索引帧未见panic/非空白UI。
- PD g17取得9帧完整主栈，已在CFRunLoop/NSRunLoop，不再是上轮NEHelper同步等待。
  CD g25取得8帧完整RunLoop主栈，已不在gethostuuid；M=4/pc0的早期样本只是未采到合格等待现场。
  这是越过旧停止点的实机证据，支持UUID输入修复有效，但没有直接读出实际IOPlatformUUID值，也不证明全部请求完成。
- NE主线程同样在RunLoop。NW1 g17的完整16帧仍采到NSXPC→LSCopyServerStore→LS Database Context及应用代理查询，
  不是继续停在旧SystemConfiguration PreferencesMonitor。此样本不能证明视频末期仍持续等待LS。
- g25的PD worker在liblockdown消息接收，NE worker在SystemConfiguration/NetworkExtension配置保存路径的open，
  两者均有完整12帧；不凭等待态或单一syscall推断永久阻塞、具体文件错误或完整死锁环。
- SpringBoard/backboardd不在本轮选择器中，当前UI等待点未知。dyld首项b变化不代表PID131重启。
  近邻符号不保证函数边界，主程序地址继续保持未解析，未认定LS seeding完成。

重新下载13T STAGE6 SHA256仍16804ac42ea803cf03ba421249e70b638ba7ebaa4b1a1ba4f8eacd54988237bf，未见新同根因补丁。
后继[Run100](run100-post-uuid-ui.md)保留本轮修复，回看SB/BB并同步观察lsd，不再要求补拍旧三组。
