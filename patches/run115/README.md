# Run115：GPU CX 域受控上电

Run114 实机照片确认：四项 `gen80200` 固件已嵌入（`fw=4/4`、`need-power`），GPUCC
窗口可读，`cx=0222f801 hw=2a00010a`。`cx` 的 `SW_COLLAPSE=1`、`RETAIN_FF=1`、
三组等待字段 `0xf/0x2/0x2` 与上游 `gpucc-kaanapali`/`glymur` **逐位一致**，
因此 canoe 的 GPUCC 偏移不再是猜测；`hw` 的 bit31 为 0，说明 CX 域确实未上电。

Run115 只做第 2 步：**打开 CX GDSC 与厂商固件加载前需要的四个 GPUCC 分支时钟**，
然后读回验证。不上传固件、不启动 GMU、不发 HFI、不碰 `kgsl_3d0` 引擎窗口。

## 改动

- `GpuPowerSeq.h`：与平台无关的寄存器序列，可被宿主模型直接测试。
  - 清零 `GPU_CC_CX_GDSCR(0x9080).SW_COLLAPSE`，保留原有等待字段；
  - 轮询 `GDS_HW_CTRL(0x9094)` 的 bit31（域已上电），上限 2000 µs；
  - 上电失败则写回原值（重新塌陷）并报告 `f=1`，不再继续开时钟；
  - 依次打开 `CX_GMU(0x90d4)`、`CXO(0x90e4)`、`AHB(0x90bc)`、`HUB_CX_INT(0x90e8)`；
    每个分支最多轮询 1000 µs，逐个确认 enable 位；
  - 读取 `GMU_CLK_SRC(0x9318)`、`HUB_CLK_SRC(0x93f0)`、`GX_GDSCR(0x905c)`、`MEMNOC(0x90f0)` 作为现场。
- `GpuPower.cpp/.h`：只映射 `gpucc@3d90000` 的 `0x9800` 窗口，`kIOMapInhibitCache`，
  写后 `dsb sy`；映射失败/读出 `0` 或 `0xffffffff` 时一个字节都不写。
- `GpuStart.cpp`：只在 Run114 的只读探针成功后才进入上电阶段；HUD 第五行从 `GPUC`
  变为 `GPUP gd= m= x= a= h= cx= hw=`；失败显示 `GPUP FAIL r= f= ...`。
- 唯一写目标：GPUCC 的 1 个 GDSC 位 + 4 个分支 enable 位（外加失败回滚写）。
  GCC 的 `gcc_gpu_gemnoc_gfx`（0x71010）本版不写，留到固件加载阶段。

## 构建与验收

```sh
python patches/run115/build.py
python patches/run115/test.py
python patches/run115/hardware-audit.py
python patches/run115/gpu-reference.py
python drivers/BootProgress/Test/early-alignment.py out/current/run115/build/fairlady/kernel/kernel.macho --report out/current/run115/analysis/early-source-alignment.json
python drivers/BootProgress/Test/early-alignment.py out/current/run115/prelink/kernel.prelinked.macho --report out/current/run115/analysis/early-prelink-alignment.json
python patches/run115/verify.py
python patches/run115/snapshot.py
```

宿主 ASan/UBSan 覆盖五种情形：冷上电（1+4 次写、等待字段保留）、已上电（零写）、
GDSC 超时回滚（2 次写、不可再开时钟）、AHB 分支超时（`f=12`、前两个分支仍记录）、
窗口未接线（零写拒绝）。UFS 首错/`end` 保留、触控、A8xx 软件寄存器、panic 重绘、
早期对齐与 Run36 容器检查全部继承 Run114。

## 镜像

```text
artifacts/current/run115/UniXNU-fairlady-run115-gpu-power-boot.img
90,488,832 bytes
SHA256 78edbf3d436f3f7c62e8b721855eed2e8dabfab3e1a5150539107916e5a1c2ac
```

无需重刷 unixnu。实机看第五行：`gd=1` 与 `m/x/a/h=1` 表示 CX 域与四个分支都确认打开，
`hw` 应出现 bit31；`GPUP FAIL` 时按 `f=` 判定失败点（1=GDSC，10..13=分支）。

## 下一步

`GPUP` 全绿后才是固件加载：GMU TCM 写入 `gen80200_gmu.bin`、读 version info、
再谈 HFI/AQE。RPMh 与 GPU 专用 SMMU 仍未实现；本版不涉及 ZAP/secure 路径。
