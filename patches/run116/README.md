# Run116：GPU 分支时钟按上游语义重做

Run115 实机结果（`patches/run115/hardware-20261031-2238.json`）：

```text
RUN115 ... GPU A840 power-fail fw=4/4
GPUP FAIL r=e00002d6 f=12 gd=1 m=1 x=1 a=0 h=0 cx=fa22f800 hw=82000202
```

- **GDSC 上电成功**：`gd=1` 且 `hw=0x82000202` 的 bit31 置位，`cx=0xfa22f800` 的
  `SW_COLLAPSE` 已清零、`RETAIN_FF` 与 `0xf/2/2` 等待字段完好 → 上一版的寄存器布局正确。
- **`CX_GMU`、`CXO` 已使能并锁存**（`m=1 x=1`）。
- **`f=12` 是判据错误，不是硬件故障**：`gpu_cc_ahb_clk` 的 `halt_check` 是
  `BRANCH_HALT_DELAY`，上游注释写明 “No bit to check; just delay”，即该分支**没有 halt 位**，
  Linux 只写使能位再 `udelay(10)`。Run115 却去轮询 bit0，读到 0 就判失败，
  于是 AHB 与后面的 HUB 都没走完。
- 同帧 `AKS o=0 rc=ffffffff` 是采样过早（`alive=0xa`≈10 秒）；Run114 在 `alive=0x2c`≈44 秒
  时 AKS 已是 `o=34`，与 GPU 上电无关。

## 本轮改动

1. **按 `clk-branch.c` 重做分支判据**
   - `CBCR_CLK_OFF = BIT(31)`（置位=停止）、`CBCR_CLOCK_ENABLE = BIT(0)`；
   - `CX_GMU`(0x90d4)、`CXO`(0x90e4)、`HUB_CX_INT`(0x90e8)：写使能后最多轮询 1 ms，
     判据改为「bit0 已锁存」或「bit31 清零（未停止）」；
   - `AHB`(0x90bc)：写使能 + `udelay(10)`，**不判 halt**，原始回读值直接进 HUD，
     `bit31` 清零即认为在运行；
   - 写操作改为读-改-写（等价 `clk_enable_regmap` 的 `regmap_update_bits`），
     只碰使能位，其余字段原样保留。
2. **补上厂商时钟表里的第五个时钟**：`gcc_gpu_memnoc_gfx`（GCC + `0x71010`，bit0 使能）。
   DTB 的 GMU `clocks` 是 `gpu_clk, cxo_clk, memnoc_clk, ahb_clk, hub_clk`，
   其中 `memnoc_clk` 属 GCC。GCC 窗口映射失败时该位软失败（HUD `n=2`），不影响其余步骤。
3. **失败即停手**：GDSC 失败会写回塌陷；分支失败保留已开的域但不继续后续步骤，
   也不再写 AHB/GCC。
4. HUD 第五行：
   - 成功：`GPUP g=1 m=1 x=1 h=1 n=1 a=8000001 rg=.. rh=.. cx=.. hw=..`
     （`a` 是 AHB 原始回读，`n` 是 GCC memnoc 确认，`rg/rh` 是 GMU/HUB 时钟源寄存器）
   - 失败：`GPUP FAIL r=.. f=.. g=.. m=.. x=.. h=.. n=.. a=.. cx=.. hw=..`
     （`f`：1=GDSC，10=CX_GMU，11=CXO，12=HUB_CX_INT；AHB 与 GCC 不再产生失败）

## 构建与验收

```sh
python patches/run116/build.py
python patches/run116/test.py
python patches/run116/hardware-audit.py
python patches/run116/gpu-reference.py
python drivers/BootProgress/Test/early-alignment.py out/current/run116/build/fairlady/kernel/kernel.macho --report out/current/run116/analysis/early-source-alignment.json
python drivers/BootProgress/Test/early-alignment.py out/current/run116/prelink/kernel.prelinked.macho --report out/current/run116/analysis/early-prelink-alignment.json
python patches/run116/verify.py
python patches/run116/snapshot.py
```

宿主模型覆盖 8 种情形：冷上电（6 次写、5 位全确认）、已上电零写、AHB 写不进（未停止仍算运行）、
AHB 停止（只记录不失败）、GDSC 超时回滚、HUB 超时（`f=12`、前两位保留、后续不写）、
GCC 未映射（`n=2` 软失败）、GPUCC 未接线（零写拒绝）。

## 镜像

```text
artifacts/current/run116/UniXNU-fairlady-run116-gpu-clocks-boot.img
90,488,832 bytes
SHA256 1ede424dda10cf95549bf9d0451d51b33b36de652b9e3ffe045171bb6d6c0d7e
```

## 判读

- `GPUP g=1 m=1 x=1 h=1 n=1` → CX 域、四个 GPUCC 分支与 GCC memnoc 全部就绪，可进 TCM 加载；
- `n=2` → GCC 窗口没映射上，其它都正常，仍可先做 TCM 加载（DDR 路径以后再补）；
- `a=` 的 bit31 若仍置位，说明 AHB 分支确实停止，需要查它的父时钟 `hub_clk_src`；
- `rg/rh` 是 GMU/HUB 时钟源寄存器原值：若为 0 或明显未配置，GMU 时钟不会真正输出，
  下一步要先配 RCG 而不是直接写 TCM。
