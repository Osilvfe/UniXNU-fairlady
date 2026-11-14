# Run165

以Run164冻结产物为基线，修复secure CSW为4GiB而profile只配置[0xf0000000,4GiB)的合同错误。
CSW移至既有trusted窗口内，页表/HFI/profile共享布局常量；RAW提交前读回验收，不扩大保护范围。
真实物理归属/权限、PAS元数据规则及完整CP写回路径保持，不恢复旧AP/SQE试写。

本地21组新后端/512组安全START/TSB适配器及CP/ZAP回归、实际XNU重链和Run36拆包通过，尚未实测。
仅重编三个对象，复用冻结GpuStart/GpuZap；原boot和源码归档不覆盖。
顺序：`test.py`、`build.py`、`verify.py`、文档/catalog更新、`snapshot.py`。
详情和厂商依据见[Run165说明](../../docs/history/run165-trusted-csw.md)。
