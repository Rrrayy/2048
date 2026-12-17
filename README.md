# 方格智算 · 2048

<p align="center"><img src="docs/assets/hero.png" alt="主视觉" width="100%"></p>

<p align="center"><b>C++20 · Qt 6 · Expectimax</b></p>

## 项目简介

方格智算是一款使用 C++20 与 Qt 6 开发的桌面版 2048。项目从零实现规则引擎、启发式估值、Expectimax 搜索、异步 AI 观战、道具、存档与可复现实验。

## 动态展示

<p align="center"><img src="docs/assets/gameplay.gif" alt="AI 自动观战" width="960"></p>

动图由当前 Qt 程序离屏录制。

## 功能

- 经典模式，方向键、WASD 和界面按钮
- Random、Greedy、Expectimax 三种策略
- 四方向估值与合并预览
- 消除锤、时光回溯、数字加倍
- AI 后台搜索、暂停、单步、速度调节和取消
- 最高分、撤销、2048 动效和新手提示
- 固定种子、多线程跑分和 CTest 测试

## 快速开始

需要 C++20、CMake 3.25+、Ninja 和 Qt 6 Widgets、Concurrent、Test。

~~~powershell
cmake --preset core-release
cmake --build --preset core-release
ctest --preset core-release --output-on-failure
cmake --preset desktop-release
cmake --build --preset desktop-release
ctest --preset desktop-release --output-on-failure
~~~

## 架构

~~~mermaid
flowchart TB
 UI[Qt UI]-->APP[GameController]
 APP-->CORE[Game Core]
 APP-->AI[Expectimax]
 APP-->STORE[GameStore]
 BENCH[Benchmark]-->CORE
 BENCH-->AI
~~~

core 不依赖 Qt，ai 只读取棋盘快照，app 负责异步搜索与过期结果，ui 负责绘制，bench 负责实验。

## 性能数据

10,000 局固定种子实测，平均分 123,840.32，总体标准差 64,043.10。

|目标|达成局数|达成率|
|---:|---:|---:|
|512|9990|99.90%|
|1024|9931|99.31%|
|2048|9761|97.61%|
|4096|9071|90.71%|
|8192|5632|56.32%|
|16384|763|7.63%|
|32768|0|0.00%|

完整说明见 [docs/BENCHMARK.md](docs/BENCHMARK.md)。

## 文档

[构建](docs/BUILD.md) · [架构](docs/ARCHITECTURE.md) · [算法](docs/ALGORITHM.md) · [玩法](docs/GAMEPLAY.md) · [跑分](docs/BENCHMARK.md) · [变更](CHANGELOG.md)

## 社区与许可

[行为准则](CODE_OF_CONDUCT.md) · [贡献指南](CONTRIBUTING.md) · [安全策略](SECURITY.md)

方格智算采用 [Apache License 2.0](LICENSE)（SPDX 标识符为 Apache-2.0）。第三方依赖遵循各自的许可条款。
