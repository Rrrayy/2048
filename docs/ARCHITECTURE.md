# 架构设计

~~~mermaid
flowchart TB
 UI[ui]-->APP[app]
 APP-->CORE[core]
 APP-->AI[ai]
 APP-->STORE[storage]
 BENCH[bench]-->CORE
 BENCH-->AI
~~~

core 保存棋盘类型、移动合并、计分、落块和终局规则，不依赖 Qt。ai 实现估值与 Random、Greedy、Expectimax。app 的 GameController 是主局唯一写入者，QtConcurrent 在后台执行 AI，使用请求编号拒绝过期结果。ui 负责输入、绘制和动画。storage 使用 QSettings 保存最高分。bench 使用固定种子执行离线实验。
