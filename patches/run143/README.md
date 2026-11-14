# Run143：修正 GX 状态判据与真实寄存器写入窗口

发布后：用户确认本版进入900e；已完整保存67项dump，尚无解密PC或确定末阶段。
不建议重复启动。原镜像/发布快照保留不改，新候选为Run144。
见 `docs/history/run143-900e-dump.md` 与 `docs/history/run144-gx-guard.md`。

## Run142 实测与根因

18:35照片：`GPUX s=23/104 h=0/0/0 cp=0 fs=400 va=1fcc9c8f027cd rst=1`。
GPU MMU/ECATS与vote已越过，但未进入CP初始化；旧HUD未保存OOB/GX，不能认定OOB已经成功。
证据：`patches/run142/hardware-20261104-1835.json`，旧镜像与发布快照不变。

核对匹配Canoe厂商源码发现两处确定的软件缺陷：

1. GPUCC+0x905c是`GPU_CC_GX_BCR`，不是GDSCR。
   旧代码要求它的bit31为1，正常复位读数0也会被拒绝；
   激活MMU之前也错误地用它判断GX关闭。
   改用厂商`GEN8_GMUCX_GFX_PWR_CLK_STATUS`（word0x1f7e8，PA0x3d7dfa0），
   bit0为电源OFF、bit1为时钟OFF。GX访问必须两位都清零，0xffffffff拒绝；
   建立新GPU上下文前必须实际POWER_OFF。
2. GPU MMIO适配器读范围是word<0xdc00，写范围却仅word<0x4000，
   导致GRAS/RB/SP/TPL等高位寄存器写入被静默丢弃，后续GMEM保护写入也受影响。
   只把内核自有GPU适配器的写范围补到已映射窗口，与读一致；不是任意用户提交接口。
   新测试提取实际生产read/write/configure方法，核验全部191项配置到达正确窗口、物理地址和值。

`fs=400`仅为FSR.FORMAT，未命中0xc00001fe故障位，不能把无效FAR当作GPU访问地址。
现在仅在有真实FSR故障位时采用FAR；不放宽任何翻译/权限拒绝。

## 本轮合并

保留Run142完整GPU执行候选：自有SID0冻结图、真实SQE/AQE、222MHz/BW1、
OOB、Gen8.2.1配置、CP init、签名ZAP/PAS13、安全切换、GPU写回。
OOB确认与GX实际开启各有100ms有界等待，失败记录原因，而不是绕过电源检查。
成功仍须GPU写出哨兵；无直接TRUST_CNTL降级，不释放或重用隔离资源。

## 镜像与验收

```text
artifacts/current/run143/UniXNU-fairlady-run143-gx-status-boot.img
90,521,600 bytes
SHA256 5fcae13cb71005978a245eda8b6cffd81063f3c5996177a14683a03fad91f076
```

只换boot，保留21H461根盘、Run36正确UEFI/shim/DTB、4GiB RAM/1GiB RAM Data、
cpus=1、208项initial-var、物理盘写入OFF；CPU显示、触控、panic路径不变。

成功仍看：
```text
GPUX s=30/0 cb=<bank> hw=<实际>/<总数> cp=1 zap=1 fence=47505538
```

仍六行HUD，不新增刷屏。若s23失败，末行保留：
```text
GPUX s=23/104 o=<OOB原值> gx=<真实状态> d=<原因> fw=<值> ao=<值> fs=<值> rst=1
```
d1=健康检查失败，d2=OOB确认超时，d3=GX电源/时钟仍关闭，d4=GX状态不可读。
其他阶段沿用Run142细分字段；拍完整六行即可，不必长等。

## 本地验证与边界

新增真实生产适配器191项配置、地址边界、GMEM保护、GX全状态/延迟/超时/不可读测试，
并重现旧BCR误拒绝与高地址写丢失；保留全部CP/ZAP/PM4/SMMU/触控/UFS/panic回归、
源码链接/prelink、early alignment、Run36封装回读、旧发布哈希与源码归档检查。

这些是本地检查，尚待实机验收。CP_MEM_WRITE不是绘制帧；
通用提交/动态VM/fence服务、native17 IOUserClient、A840用户态与IOSurface呈现仍未接入，
不宣称Hello/Metal加速。无真实SEP、资格false保持；未操作手机。
来源：固定graphics revision d447f713d6403f707a2910383495f4ada98cfa4d、
platform revision fc30e54174d254ff7f33622a9278e4435f6718d2；
具体匹配源码与可执行审查见gpu-exec-audit.py。临时文件仅放out。

```sh
python3 patches/run143/build.py
TMPDIR="$PWD/out" python3 patches/run143/test.py
TMPDIR="$PWD/out" python3 patches/run143/hardware-audit.py
TMPDIR="$PWD/out" python3 patches/run143/gpu-reference.py
python3 drivers/BootProgress/Test/early-alignment.py out/current/run143/build/fairlady/kernel/kernel.macho --report out/current/run143/analysis/early-source-alignment.json
python3 drivers/BootProgress/Test/early-alignment.py out/current/run143/prelink/kernel.prelinked.macho --report out/current/run143/analysis/early-prelink-alignment.json
TMPDIR="$PWD/out" python3 patches/run143/verify.py
python3 patches/run143/snapshot.py
```
