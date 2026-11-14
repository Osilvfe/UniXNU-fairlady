# Run164

以Run163冻结产物为基线，恢复厂商HWSCHED RAW CP、签名ZAP、非安全切换和GPU真实写回。
不接AP ring，不直接写SQE_CNTL/WPTR，不运行旧SQE观察；保持真实secure CSW与SID2前置。

PAS元数据使用独立连续、4KiB对齐非缓存页，按厂商明确例外不主动注册SHM bridge；
此前Run162/163文档关于“ZAP缺注册”的推断已纠正，旧发布物不改。
完整源码替换位于本目录，非二进制补丁；只重编四对象并完整重链接。

顺序：`test.py`、`build.py`、`verify.py`、文档/catalog更新、`snapshot.py`。
21组生产ZAP后端及原安全/HFI、CP顺序/适配器/SID2保护回归、真实XNU重链/Run36拆包通过。
尚未实测，不是GPU UI加速版，详情见[Run164说明](../../docs/history/run164-hwsched-cp.md)。
