# Run163

以Run162冻结产物为增量基线，接入真实保护CSW绑定及HWSCHED/KPROF/AQE/START，不启动SQE/CP/ZAP。
普通分配器安全拒绝不变，唯一严格合同为kind5/0x1007/0x13f000，回复已保护的真实64位GPU地址。

本地执行顺序：`test.py`、`build.py`、`verify.py`、文档/catalog更新、`snapshot.py`。
脚本均从仓库根目录用Python3运行，临时文件放`out`，不覆盖旧发布物。
测试/生产源码和构建脚本在build前冻结，之后仅更新文档/索引和硬件证据。

21组生产后端、512组安全START、15负例、6组HFI回归和实际XNU编译、重链接、Run36拼接验收通过；尚未实测。
详情和镜像见[Run163说明](../../docs/history/run163-hfi-secure-csw.md)。
