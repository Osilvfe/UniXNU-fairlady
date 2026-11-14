# Run148：非安全CSW上下文RAM

22:25实测补记：非安全kind4已通过，mem6增至7；下一kind5/fl1007/sz13f000是明确secure CSW请求，
受控停s11/90/ack6/rst1，尚未进入CP。不是普通RAM误拒绝，不能去掉secure标志放行。
后续见Run149显式AQE-off/SQE-CP隔离候选；原镜像/发布归档不覆盖，以下为发布时说明。

Run147实测 `GMUB s=11/90 ack=6 mem=6 k=4 fl=33f sz=13f000 d=c00b14 rst=1`。
本次不再900e，但停在START的本地拒绝路径，未执行CP，不能据此证明旧CP崩溃已解决。

kind4是厂商HFI_MEMKIND_CSW_PRIV_NON_SECURE，非安全普通RAM；旧白名单按抢占用途一并禁用，分类过粗。
本轮仅增加kind4，仍用真实自有RAM、GPU privileged RW/NX映射、已预映射GMU pool。
1276KiB请求可放入现有2MiB池，不扩大堆、不修改运行中GMU页表、不启用抢占。
secure5/flag12、nonpriv6、LPAC21、MMIO和HW fence仍拒绝；任何失败仍停止并保留资源。

回归覆盖照片三元组、319页真实PTE、带六个先前分配和AQE sandbox的七ACK START、
全部256个队列位置，以及secure/超大/重复/耗尽拒绝；旧Run147误拒绝也有独立反例。
之前分配内容、handle和align并未在照片中显示，测试对应部分为合成样例，不当作实机读数。
仍六行HUD，CPU显示/触控/panic不改，无新增滚屏。

镜像：`artifacts/current/run148/UniXNU-fairlady-run148-csw-memory-boot.img`
90,525,696字节；SHA256：
`49dc5bd3cd46fd139a3c3c72a090cc82a50dc9c777a7b36c11d6b5a5b58c5371`。

只换boot；21H461根盘、正确Run36 UEFI/shim/DTB、4GiB/1GiB RAM Data、cpus=1、
208项var、物理盘写入OFF及渲染资格false不变。未操作手机，不再采集900e。
成功仍需 `s=30/0 cp=1 zap=1 fence=47505538`；七ACK仅代表START，不是渲染成功。
来源：`csw-source.json`、`docs/history/run148-csw-memory.md`。
