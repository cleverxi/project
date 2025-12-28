# OrderBook Lab：撮合引擎回放 + 微观结构分析（学习向项目）

这个项目是我用来做作品集的，但我刻意把它做成“初学者也能看懂、能跑起来、能改参数做实验”的版本：先用 C++ 从零实现一个简化撮合引擎（限价单/市价单/撤单、同价位 FIFO），再把撮合过程当作数据生成器，输出成交与盘口快照，最后做一层微观结构分析，把结果汇总成报告。
一句话概括：C++ 回放并撮合订单事件流生成成交与盘口快照，自动做微观结构统计分析，并一键生成可视化 HTML 报告用于复盘

我是一名大三区块链方向学生，平时接触合约、DEX、链上数据多一点。一开始我总觉得撮合是“交易所的黑盒”，后来自己动手写了一个最小可用版，才真正理解：撮合里藏着非常多数据结构与工程细节（有序结构、队列、索引、增量统计），而这些能力对大厂后端/系统/量化相关岗位都很通用。


## 你能从这个项目看到什么

- C++ 能力：模块化组织、命令行工具、跨平台 CMake、单元测试、可复现数据生成
- 数据结构：双边有序价格簿（bid/ask）、价位聚合、同价位 FIFO 队列、O(1) 撤单索引、深度快照
- 数据分析：盘口快照 + 成交数据的统计与因子（点差分布、VWAP、实现波动率、收益自相关、L1 OFI、Depth5 流动性压力）

## 快速开始

### 依赖

- CMake 3.20+
- 支持 C++20 的编译器（Windows 推荐 Visual Studio 2022；Linux/macOS 用 clang/gcc 均可）

### 构建与测试

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

Windows 下如果使用 VS 多配置生成器，二进制一般在 `build/Release/ob.exe`；Linux/macOS 一般在 `build/ob`。

### 1) 生成一份可复现的事件流

```bash
./build/ob generate --out events.csv --n 200000 --seed 42 --start-price 100.00 --tick 0.01
```

会生成 `events.csv`，格式如下：

```text
ts,type,order_id,side,price,qty
0,LMT,1,B,99.99,10
1,LMT,2,S,100.01,5
2,MKT,3,B,,7
3,CXL,2,,,
```

- `type`：`LMT`(限价单) / `MKT`(市价单) / `CXL`(撤单)
- `price`：市价单与撤单可以为空
- `ts`：事件时间戳（这里用递增整数，回放时当作时间轴）

### 1.5) 校验事件文件（我用来防止“数据一脏全都白跑”）

我在写回放的时候踩过坑：数据里只要混进一两行坏数据（时间戳倒序、qty<=0、撤单撤不存在的单），后面的统计结果就会变得很奇怪。所以这里加了一个校验命令，先把输入过一遍“体检”：

```bash
./build/ob validate --events events.csv --out validate_report.txt --max-bad-lines 50
```

如果有坏行，会在 `validate_report.txt` 里列出前 `max-bad-lines` 条坏行原因，同时给出汇总计数。

### 2) 回放撮合，输出 trades 与 snapshots

```bash
./build/ob simulate --events events.csv --trades trades.csv --snapshots snapshots.csv --snapshot-every 100 --depth-levels 5
```

输出文件：

- `trades.csv`：逐笔成交
- `snapshots.csv`：盘口快照（L1 + L2..L5 深度）

`--snapshot-every` 表示每多少条事件记录一次快照，值越小数据越细但文件越大。

`--depth-levels` 表示输出多少档深度（例如 5 表示 top5 bid/top5 ask）。快照里会包含类似这些字段：

- `best_bid/best_ask/mid/spread`
- `l1_bid_qty/l1_ask_qty`、`l1_bid_orders/l1_ask_orders`
- `microprice`（用 L1 深度加权出来的“更偏向成交方向”的 mid）
- `total_orders`、`bid_levels`、`ask_levels`
- `bid_px_1,bid_qty_1,bid_orders_1 ...` / `ask_px_1,ask_qty_1,ask_orders_1 ...`

### 3) 分析输出（我自己复盘也会看的那种）

```bash
./build/ob analyze --trades trades.csv --snapshots snapshots.csv --out analysis.txt --out-csv analysis.csv
```

`analysis.txt` 会输出类似：

```text
OrderBook Lab Analysis Summary
trades: 12345
total_qty: 67890
vwap: 100.0012
taker_imbalance: -0.031
snapshots: 2000
mean_spread: 0.0200
spread_p50_approx: 0.0200
realized_vol(log_return_rms): 0.0123
return_autocorr_lag1: -0.004
ofi_sum_l1: 4567
avg_depth5_pressure: 0.021
```

`analysis.csv` 是同一份结果的 key-value 形式，方便你用 Excel/脚本快速做二次处理。

### 4) 数据可视化（静态 HTML，无第三方依赖）

我加了一个最“省心”的可视化方式：用 Python 标准库直接把 `snapshots.csv` / `trades.csv` 画成一份静态 HTML 报告（SVG 图），不依赖 matplotlib/plotly，生成后双击就能在浏览器打开。

```bash
python tools/viz.py --snapshots snapshots.csv --trades trades.csv --out report.html --max-points 5000
```

生成的 `report.html` 目前包含：

- mid vs microprice
- spread 时间序列
- L1 imbalance 时间序列
- trade price / trade qty 时间序列

## 设计与实现（工程视角）

### 核心模块

- 撮合与订单簿：[`OrderBook`](file:///d:/project/src/order_book.hpp)
- 回放引擎与数据生成：[`run_simulation`](file:///d:/project/src/engine.hpp)、[`generate_synthetic_events`](file:///d:/project/src/engine.hpp)
- 分析模块：[`run_analysis`](file:///d:/project/src/analytics.hpp)

### 订单簿数据结构

- 价位簿
  - bid：按价格降序（最高买价优先）
  - ask：按价格升序（最低卖价优先）
- 同一价位的挂单队列
  - FIFO：先到先撮合
- 撤单索引
  - `order_id -> (side, price, iterator)`，撤单可以 O(1) 定位到具体挂单并删除
- 深度快照
  - `top_levels(side, N)` 输出前 N 档的 `(price, total_qty, order_count)`

### 撮合规则（简化版）

- 限价单：
  - 先作为主动单去对手盘撮合，能成交就生成 `Trade`
  - 撮合后若仍有剩余，作为被动单挂入本方价位队列
- 市价单：
  - 只撮合不挂单，吃完对手盘或数量用尽为止

## 学习笔记（初学者视角）

- 我一开始最容易写错的是“撤单”：如果没有 `order_id -> iterator` 这种索引，撤单就会变成线性扫描，数据量一大就会很慢。
- 同价位 FIFO 用 `list` 做起来最直观：撮合时从 `begin()` 吃、挂单时 `push_back()`，撤单用 iterator 直接删。
- 微观结构分析最直观的入口是点差与 mid：`spread`、`log return`、`realized vol` 都可以在快照序列上增量算出来。
- OFI（Order Flow Imbalance）我用的是 L1 版本，核心是比较相邻快照的 bid/ask 价格与深度变化，再累加成一个序列。

## 苏州科技大学 区块链2312 季熙隆

