# Run93：首帧前 HUD 与 RPC 结果修正

详见 [本轮记录](../../docs/history/run93-precopy-hud.md)。

```sh
python patches/run93/build.py
python patches/run93/test.py
python patches/run93/verify.py
```

两个源码补丁只修正诊断：EARLY_HUD 显式开启、不伪造 scanout 所有权或复制；三个 RPC
观察点移至真实方法返回后，不改变返回值。初次构建后拒绝覆盖成品；verify 还需先生成
源内核/预链接的 early-alignment 报告，命令见本轮记录。

依赖整理后的 Run92 当前源快照/库、共享 SDK 与签名根材料；只重编两项对象并完整重链接，
不是重新下载用户态或恢复旧 iOS16 转换器。仍用同一份21H461根盘，不需要重复刷 unixnu。

18:05–18:07 十图实测已补入本轮记录：HUD、205项同版 Data 初始化通过，lsd 正在扫描应用；
尚无首帧或 seeding 完成证据。本次未重编/替换 boot，未操作手机。

`hardware-20261029-1805.json` 保留逐图人工转录及分 generation 的地址页；
`python patches/run93/analyze-hardware.py` 用同版原始 cache/symbols 重做符号化，检查 UUID、
16K CodeDirectory 页面哈希与照片哈希。只依赖 `out/current/run93/analysis/cache-21H461/`
中的 main/symbols，不恢复整套 SystemOS。7z 无法直接解 ZBM symbols；解码来源及复跑见本轮记录。

五图长时补测覆盖到约706秒，明确取得seeding waiter；live64预算已耗尽，Setup.app是旧路径，
不能据它判断当前位置。新增 `hardware-20261029-1841.json`，沿用原脚本的默认十图分析，或运行：

```sh
python patches/run93/analyze-hardware.py --input patches/run93/hardware-20261029-1841.json
```

报告按新启动的 PID98 / slide0x04dd0000 符号化，未混入上一轮 PID95 的地址。
