# Run154：独立 GPU bootstrap IOVA 布局

Run153最新照片仍为s26/W=3d02054/v1、alive4，未见NOTIFY或CP完成证据。
用户随后确认再次进入900e；最后绘制点不是故障PC。

- 六个GPU启动缓冲区采用13T成功链的独立低IOVA：SQE100000、AQE180000、ring200000、
  memptrs300000、pwrup301000、sentinel302000；不再由GMU服务arena偏移决定GPU地址。
- 显式选择发生在页表commit之前；限定私有handle/slot容量/对齐，检查GPU VA碰撞后才提交。
- HFI共享服务的0x80000000地址、GMU/SID5、实际物理backing、RX/RW/NX权限保持不变。
- GPU IDR2.UBS几何、CB0/HUPCF、首SQE/WPTR临界区、TSB、签名PAS13和IRQ/GMEM顺序保留。

镜像：`artifacts/current/run154/UniXNU-fairlady-run154-bootstrap-va-boot.img`
90,533,888字节；SHA256：
`847a00d7b0ac2d41358f1ffe7d29a32a5b5a910bbc88345cd0e103f7041ce0e4`。

这是一项参考布局隔离修复候选，不声称旧0x80000000 IOVA已被证明非法。
实际分配器、PTE、指令ECATS、容量/对齐/冲突拒绝和旧高VA服务由ASan/UBSan验证；
源码编译、完整回归、容器及源归档校验不代表实机CP或GPU加速通过。

只换boot，正确Run36链、同一21H461根盘、4GiB/1GiB RAM Data、cpus=1、208项var、
物理写入OFF、CPU显示/触控/panic和六行HUD保持；不操作手机、不采集dump。
观察s26的NOTIFY/BUSY/IDLE或新的具体错误；目标仍是s30/0、cp1、zap1、fence47505538。
见`docs/history/run154-bootstrap-va.md`。
