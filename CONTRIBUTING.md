# 参与方格智算

欢迎提交问题、改进玩法或优化搜索。参与前请阅读[行为准则](CODE_OF_CONDUCT.md)。可能影响用户数据或系统安全的问题请使用[安全报告渠道](SECURITY.md)。

## 报告问题

先搜索[已有问题](https://github.com/Rrrayy/2048/issues)。提交时写明操作系统、Qt 和编译器版本、项目版本、最短复现步骤、预期行为和实际结果。棋盘问题请附移动前的四行数字、移动方向和玩法模式，空格用 0 表示。

例如，第一行 [4, 4, 8, 0] 左移后，随机落块前应为 [8, 8, 0, 0]，本步增加 8 分。新生成的 8 在本回合不能再次合并。

## 开发与验证

从 main 创建独立分支，每次集中解决一个问题。环境配置见[构建指南](docs/BUILD.md)。

| 修改内容 | 主要目录 | 验证重点 |
|---|---|---|
| 移动、计分和落块 | src/core | 无效移动、单次合并和随机状态 |
| 估值与决策 | src/ai | 合法方向、预算回退和取消 |
| 界面、存储与异步调度 | src/ui、src/storage、src/app | 暂停、重开、动画和过期结果 |
| 离线实验 | tools/bench | 种子唯一性和统计口径 |

使用 C++20，头文件采用 .hpp。遵循相邻代码的命名习惯，新增代码使用 Tab 缩进和同行左大括号。核心规则保持独立于 Qt，搜索通过棋盘快照读取局面。

规则和搜索改动可先运行以下命令。

~~~powershell
cmake --preset core-debug
cmake --build --preset core-debug
ctest --preset core-debug --output-on-failure
~~~

涉及桌面端时还需在已配置 Qt 的环境运行完整测试。

~~~powershell
cmake --preset desktop-release
cmake --build --preset desktop-release
ctest --preset desktop-release --output-on-failure
~~~

## 提交 Pull Request

说明问题、修改原因、验证命令和结果。修复缺陷时尽量附上回归用例。界面调整请提供前后截图，算法优化请在同一批种子和相同预算下对比，并注明评测入口、耗时和未完成局数。详见[实验口径](docs/BENCHMARK.md)。

请排除本地构建目录、个人环境配置和临时日志。提交前确认有权贡献相关代码和素材，并保留适用的第三方许可声明。项目采用 [Apache-2.0](LICENSE)。