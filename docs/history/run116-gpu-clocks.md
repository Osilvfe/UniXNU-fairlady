# Run116：GPU 分支时钟按上游语义重做

更新：2026-10-31。

## Run115 实机结果与判读

```text
GPUP FAIL r=e00002d6 f=12 gd=1 m=1 x=1 a=0 h=0 cx=fa22f800 hw=82000202
```

- GDSC 已上电（`hw` bit31=1），`SW_COLLAPSE` 清零且等待字段保留 → 布局与写入方式都对；
- `CX_GMU`、`CXO` 使能成功；
- `f=12`（AHB）是**判据错误**：`gpu_cc_ahb_clk` 是 `BRANCH_HALT_DELAY`，上游注释为
  “No bit to check; just delay”，该分支没有 halt 位，Linux 只写使能并延时 10 µs；
- 同帧 `AKS o=0 rc=ffffffff` 只是采样早（`alive=10 s`），Run114 在 44 s 时已是 `o=34`。

## 本轮修正

1. 分支判据改为 `CBCR_CLK_OFF=BIT(31)` / `CBCR_CLOCK_ENABLE=BIT(0)`：轮询型分支以
   “bit0 锁存 或 bit31 清零”为成功；AHB 只写使能 + 10 µs 延时，不判 halt。
2. 写操作改为读-改-写，只改使能位（等价上游 `regmap_update_bits`）。
3. 补上厂商时钟表第五项 `gcc_gpu_memnoc_gfx`（GCC `0x71010` bit0）；窗口不可映射时软失败。
4. HUD 第五行改 `GPUP g= m= x= h= n= a= rg= rh= cx= hw=`，失败行带 `r=`/`f=`；
   `a` 是 AHB 原始值，`rg/rh` 是 GMU/HUB 时钟源寄存器，用来判断 RCG 是否真的在输出时钟。

## 下一步

- 若 `g/m/x/h/n` 全 1：进入 GMU TCM 加载（`gen80200_gmu.bin` 块头解析已在
  `docs/history/run114-gpu-bringup-plan.md` 记录），先读 version info 再谈 HFI。
- 若 `rg/rh` 显示时钟源未配置：先按主线上 `gpu_cc_gmu_clk_src`(0x9318)、
  `gpu_cc_hub_clk_src`(0x93f0) 的 RCG 字段配源与分频，再写 TCM。
- 若 `a` 的 bit31 仍为 1：查 `gpu_cc_hub_clk_src`/PLL0；AHB 不通时 GMU 的 AHB 访问会挂死。
- 仍未实现：RPMh（CX/MX 电压票与 DDR 带宽）、GPU 专用 SMMU、ZAP/secure 路径。

## 镜像

```text
artifacts/current/run116/UniXNU-fairlady-run116-gpu-clocks-boot.img
90,488,832 bytes
SHA256 1ede424dda10cf95549bf9d0451d51b33b36de652b9e3ffe045171bb6d6c0d7e
```

离线通过、实机待测。`hardware_tested=false`。
