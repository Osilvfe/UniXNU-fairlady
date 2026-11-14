# Run202：库文件资格与 dyld 首个实际原因

Run201确认失败发生在dlopen，但长路径占满摘要，不能认定缺文件、缺符号或签名问题。本轮先提取dyld第一个tried路径的括号内原因（保留嵌套括号），不以备用路径的no-such-file掩盖首因。

加载前以NOFOLLOW验证真实库的regular-file／当前root所有权／0755、精确长度、ARM64 Mach-O dylib头及完整SHA256；期望长度／hash来自本轮实际签名库，编译进同一签名探针。检查失败不会调用dlopen或伪造设备。LIB错误时GPUE同时显示A=files/written/same/failed/errno五项原安装器计数，区分未解包、短写、权限／模式、字节损坏与加载策略。正常dyld错误继续使用原一行74字符。

目标系统使用CommonCrypto SHA256，主机相同生产C逻辑用OpenSSL后端覆盖真实目标库、缺失／截断／损坏／mode／symlink／错误CPU。原签名及逐块校验、GPU VM／PM4边界、Run200压缩空间、UEFI／根盘／触控／panic／物理写入OFF不变。不凭截断文字猜改安装器或放宽加载验证。

`python patches/run202/build.py`、`audit.py`、`audit-packed.py`、`snapshot.py`。只换boot：`artifacts/current/run202/UniXNU-fairlady-run202-turnip-metal-boot.img`。失败拍完整GPUE＋GPUR；真实Metal渲染仍待验收。
