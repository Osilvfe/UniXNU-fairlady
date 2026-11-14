# Run155：AP CNOC/DDR 启动底票

2026-11-05。在 Run154 的固定运行配置上，只新增启动前 AP BCM 带宽投票及最小状态显示。

- 从本板运行时 cmd-db 解析 CN0、SH0、MC0、ACV 地址/单位/宽度/VCD。
- 使用已核对本板 DT 的 CNOC 档1与 DDR 档11，保持 AP 峰值底票；不复制13T的数值。
- 共享触控的 RSC 锁；只用本板 DRV2 的空闲 active TCS，检查同资源在途冲突。
- 要求每条 ISSUED/COMPL、ready、fresh completion、清理及 CM3 reset=1，失败不继续 GMU/SQE。
- HFI BW1/四ACK、GMU AB关闭、页表/IOVA、固件、安全链及 SQE/WPTR临界区不变。
- 现有末行加 B=2 表示两组投票均完成；失败显示 GPUB，不新增HUD行或滚屏。

镜像：`artifacts/current/run155/UniXNU-fairlady-run155-ap-bus-boot.img`
90,533,888字节；SHA256：
`ff40802c716f019dffa029a75311652fac1a6f792c0c2e6936197cf373e876c0`。

B=2不是有效带宽测量、CP成功或GPU渲染；AB保持0，尚非动态总线聚合/DVFS服务。
保留高IB底票是为暂无公共带宽管理者的启动隔离候选，可能增加功耗。
不提供受保护内存假后端，不修改固件，不因失败撤票或释放未知在途请求。

正确Run36链、同一21H461根盘、4GiB/1GiB RAM Data、cpus=1、init208、物理写入OFF及CPU显示/触控/panic不变。
完整依据、回归和测试注意见 `docs/history/run155-ap-bus.md`。实机仍待验证，未操作手机。
