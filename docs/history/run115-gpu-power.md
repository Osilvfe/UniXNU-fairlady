# Run115：GPU CX 域受控上电

更新：2026-10-31。Run114 实机照片（`patches/run114/hardware-20261031-2229.json`）给出
`GPUC cx=222f801 hw=2a00010a gx=0 ahb=8000000 n=14/900c`，据此确认：

- 四项 `gen80200` 固件已嵌入，预检停在 `need-power`，`fw=4/4`；
- GPUCC 窗口可从 XNU 只读访问，映射方式成立；
- `0x9080` 确为 CX GDSCR：`SW_COLLAPSE=1`、`RETAIN_FF=1`、等待字段 `0xf/0x2/0x2`
  与上游 `gpucc-kaanapali`、`gpucc-glymur` 的 `clk_dis_wait_val/en_few_wait_val/en_rest_wait_val`
  完全一致，说明两代驱动共用该布局；
- `0x9094` 的 bit31（域已上电）为 0，`0x905c`（GX）为 0，AHB 分支 enable 位为 0——
  GPU 确实处于完全断电状态；
- Run114 的 `n=/at` 统计把 bit31 当成“power-on”，实际 bit31 是 `SW_COLLAPSE`，
  该计数只说明有多少寄存器处于塌陷态，Run115 不再使用这个判据。

## Run115 做了什么

只做厂商 `gen8_gmu_first_boot()` 的第 2、3 步：打开 CX GDSC 与 GMU 固件加载前的
四个 GPUCC 分支（`CX_GMU`、`CXO`、`AHB`、`HUB_CX_INT`）。序列实现在
`patches/run115/GpuPowerSeq.h`，与内核共用同一份代码，宿主模型覆盖冷/热/超时/未接线。

安全边界：

- 唯一的写是 GDSCR 的 `SW_COLLAPSE` 位与四个分支的 enable 位；失败立即回滚塌陷；
- 不写 GCC、不写引擎窗口、不写 GMU TCM、不发 HFI；
- 读出 `0`/`0xffffffff` 视为窗口未接线，直接放弃且不写任何寄存器。

## 判读

- `GPUP gd=1 m=1 x=1 a=1 h=1 cx=... hw=...`：CX 上电并四分支就绪，下一步可进 TCM 加载；
- `GPUP FAIL r=... f=1`：GDSC 未在 2 ms 内上报上电，已回滚，说明还缺 CX 供电票或 SCM 初始化；
- `f=10..13`：对应 `CX_GMU/CXO/AHB/HUB_CX_INT` 分支未确认，通常是父时钟源未配置；
- `hw` 仍无 bit31、`cx` 仍为 `...1`：状态与 Run114 相同，等于没改动硬件。

## 镜像

```text
artifacts/current/run115/UniXNU-fairlady-run115-gpu-power-boot.img
90,488,832 bytes
SHA256 78edbf3d436f3f7c62e8b721855eed2e8dabfab3e1a5150539107916e5a1c2ac
```

离线通过、实机待测。`hardware_tested=false`，五项运行资格仍为 false。
