# Run128：CX/MX ARC默认档投票

Run127实机已通过安全CX、live AO推进和全162页/SID5/HFI准备；触控初始化/绑定通过，实际触点尚未证实。
RCG仍选择XO。匹配Canoe时钟源码要求corner先于GMU475MHz/HUB150MHz，本轮先建立共享AP CX/MX的板级默认请求。

使用command DB唯一cx.lvl/mx.lvl及LE u16 AUX，把DT初始common level0x180映射为真实硬件index。
只借用空闲ACTIVE TCS0..2，要求两个ISSUED/COMPL、ready和本次fresh completion，清理后保留投票。
超时最多100ms，未知在途不清slot、不做低档/zero回滚。新增共享有界RSC锁，避免触控VDDI与GPU相互覆盖。
这是共享rail请求/ACK，不是独立GPU电源、实测毫伏、完整旧AP投票保留或动态DVFS。

镜像：`artifacts/current/run128/UniXNU-fairlady-run128-arc-rails-boot.img`
90,501,120 bytes；SHA256 `12228ed52a4e2564e716e452c7b804f15ec0b15a925ae587aa307b5d804376b5`。

```text
GMUM E=3 n=9 pg=162 cb=<bank> hw=162/162 sid=5 on=1
GMUV s=5/0 cx=<address>/<index> mx=<address>/<index> v=180/180 a=3 tcs=<0..2> rst=1
```

成功看s5/0、a3/rst1，地址/index由真实DB决定，v是common corner、不是mV。
失败拍完整GMUV和TOUCH，不能仅凭a3判定成功。仍六行HUD，完成的GMUCX摘要让位于GMUV。
**仍不升频、不释放CM3、不执行固件/HFI，无GPU加速。**

```sh
python3 patches/run128/build.py
python3 patches/run128/test.py
python3 patches/run128/hardware-audit.py
python3 patches/run128/gpu-reference.py
python3 drivers/BootProgress/Test/early-alignment.py out/current/run128/build/fairlady/kernel/kernel.macho --report out/current/run128/analysis/early-source-alignment.json
python3 drivers/BootProgress/Test/early-alignment.py out/current/run128/prelink/kernel.prelinked.macho --report out/current/run128/analysis/early-prelink-alignment.json
python3 patches/run128/verify.py
python3 patches/run128/snapshot.py
```

来源/hash见 `arc-source.json`。ASan/UBSan覆盖AUX/index、拒绝/忙/partial/超时、fresh ACK、实际锁函数/RAII、
实际GMUV格式与六行HUD，原触控/SCM/机器码/162页/HFI/UFS/panic回归继续通过。
build和snapshot拒绝覆盖旧产物；只换boot，无需重刷根盘。正确Run36固件链、21H461、
4GiB RAM/1GiB RAM Data、cpus=1及208项var不变；物理盘写入关闭，无真实SEP/数据加密，资格仍false。
离线通过、实机待测，未操作手机。完整记录：`docs/history/run128-arc-rails.md`。

## 2026-11-03 17:17 实机回报

`GMUV s=4/37 cx=30000/8 mx=30010/8 v=180/180 a=3 tcs=0 rst=1`：真实地址/index查询通过，双命令完成位已有，
但ready/fresh组合条件未完成。照片不含两项原值，不能唯一断定哪一项缺失，也不能把a3当整体成功。
源码却屏蔽了TCS通知后等待其状态，与上游wait_for_compl使能门控不同，宿主模型也误将该状态视为恒定raw。
Run129修正此逻辑，GIC SPI37只读确认为关闭才轮询门控，清理时保持门控开启验证clear，超时屏蔽并保留未知slot。
证据：`hardware-20261103-1717.json`；原镜像/快照不改，频率和CM3仍不变。
