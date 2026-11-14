# UniXNU-fairlady (OnePlus 15T / SM8850)

OnePlus 15T（fairlady / PLZ110）的 UniXNU 适配，当前使用 iOS 21H461 用户态。

## 当前状态

| 功能 | 状态 |
| --- | --- |
| 系统启动 | 已实测进入 Hello 页面 |
| 显示 | 已有系统画面；刷新性能仍需完善 |
| 实体按键与触控 | 已接入并有实测反馈，持续稳定性待验证 |
| 内存与 Data | 4 GiB CPU RAM、1 GiB RAM Data；当前物理盘写入关闭 |
| GPU 基础链路 | CP、受限 2D、用户 BO、IOSurface 共享页导入及 GPU 扫描输出已分阶段验证 |
| Metal / 系统 GPU 合成 | compute 命令缓冲仍停在 Committed，系统 Metal 合成与 60 fps 尚未通过验收 |

当前测试候选为 **Run227**：逐秒输出调度器与提交路径的阶段摘要，等待实机反馈。
当前排查重点是 metal2vulkan 调度器交接后的停滞。

镜像配对与测试说明见[当前 boot](docs/current-boot.md)，构建限制、阶段记录与历史资料见[文档导航](docs/README.md)。
