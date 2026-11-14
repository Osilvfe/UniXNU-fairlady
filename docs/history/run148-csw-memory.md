# Run148：修正START非安全上下文分配误拒绝

22:25实测补记：非安全kind4已通过，mem6增至7；下一kind5/fl1007/sz13f000是明确secure CSW请求，
受控停s11/90/ack6/rst1，尚未进入CP。不是普通RAM误拒绝，不能去掉secure标志放行。
后续见Run149显式AQE-off/SQE-CP隔离候选；原镜像/发布归档不覆盖，以下为发布时说明。

2026-11-04。21:55照片显示Run147：
`GMUB s=11/90 ack=6 mem=6 k=4 fl=33f sz=13f000 d=c00b14 rst=1`。
GMU原4263页/SID5全部通过。用户报告本次未进入900e。

## 明确结论

六个前缀ACK包含新增AQE feature29；START发出后，六项分配成功，再遇kind4请求。
本地gmuServiceValidate返回90，因为旧allowlist禁用了kind4，而不是内存已耗尽或路径问题。
flags33f在现有3ff范围内、size13f000=1276KiB小于现有2MiB单池上限。
d=c00b14是固件请求header：seq12、11字、id20；不是错误地址。
请求handle/alignment和先前六项分配内容没有显示，不补造这些实机信息。

kind4在匹配厂商adreno_hfi.h中明确定义为CSW_PRIV_NON_SECURE。
adreno_hwsched.c仅在ADRENO_DEFER_GMEM_ALLOC时才走特殊GMEM延迟分配；
匹配Gen8.2.1 profile不含该能力，走普通global RAM加GMU导入映射。
不能因为名称含CSW就把非安全RAM分配等同于启用抢占执行。

## 最小源码修复

白名单仅增加kind4，其他类型及flags/size/alignment/handle验证不放宽。
沿用零初始化自有arena、GMU预映射pool3与真实GPU privileged RW/NX页；
不伪造地址/成功ACK、不新增安全映射、不改运行中GMU页表。
原2MiB池、八池/16MiB服务区、4263页及32个allocation上限均不变。
secure kind5/flag12、nonpriv6、LPAC21、MMIO/HW fence仍拒绝；抢占feature未开启。
AQE协议/微码/197项配置、CP安全窗口、忙时GX隔离及签名ZAP要求保留。

## 验证

- 旧Run147头文件复现kind4/33f/13f000直接返回90且无commit。
- 当前真实页表测试遍历319页，核对PA、privileged/RW与PXN/UXN，NX不变。
- 合成六个16KiB先前分配，再申请1276KiB CSW和16KiB AQE sandbox，现有池仍有余量。
- START全256个四字对齐ring起点均完成七ACK；secure与超大请求保持受控失败。
- 多种合法alignment、重复请求幂等、冲突/耗尽拒绝及原ASan/UBSan完整回归保留。
- 构建、硬件/参考/完整链审核、source/prelink早期对齐、容器封装与源码归档回读通过。

测试中的handle/alignment和六项先前分配为合成值，不代表照片中未显示的真实请求。
新版本实机待测；本次受控拒绝尚未进入CP，**不证明旧RAW后的900e已解决**。

## 交付

`artifacts/current/run148/UniXNU-fairlady-run148-csw-memory-boot.img`
90,525,696字节；SHA256：
`49dc5bd3cd46fd139a3c3c72a090cc82a50dc9c777a7b36c11d6b5a5b58c5371`。

只换boot，保持21H461根盘与正确Run36链；4GiB/1GiB RAM Data、cpus=1、
208项var、物理盘写入OFF、CPU显示/触控/panic不变。未操作手机，不再采集900e。
成功仍需 `GPUX s=30/0 ... cp=1 zap=1 fence=47505538`；不是仅看ack7或Hello出现。
若再次停在GMUB，保留末行的s/ack/mem/k/fl/sz/d；若进入GPUX/GMUF，保留完整六行。
原Run147镜像/快照不覆盖。新归档为out/current/run148/analysis/source-snapshot.tar.gz，
大小/哈希及回读报告在同目录source-snapshot-validation.json。
