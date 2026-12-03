# 分析稿、花费表与控制变量实验（`analysis/`）

> **重要声明**：本目录中的分析稿、选手作品解析与专题实验报告由 AI（Gemini、Claude）阅读选手源码、分析训练日志与运行对照实验后整理生成，并经 GPT 逐条核对修订，**仍可能存在疏漏或误差**。所有事实与成绩以封存的选手源码（[`../bots/`](../bots/README.md)、[`../control/`](../control/README.md)）和正式逐局对局数据（[`../results/`](../results/README.md)）为准。
>
> 收录前已按本仓库开源范围清理：移除了视频编导指示、内部路径、原始会话日志与成段原始思考摘录；比赛期间的全部中断、补时与重赛事实统一记录在 [`../CONDITIONS.md`](../CONDITIONS.md)。

## 目录索引

| 路径 | 内容 |
|---|---|
| [`数据总汇.md`](数据总汇.md) | 统一终版口径数据总账（8 位训练 AI 主表、3 位手写对照附表、第 8 集 6 队跨届标尺、单项荣誉榜、历史曲线与效率分析） |
| [`横向主题分析.md`](横向主题分析.md) | 十一大横向深度专题（陪练过拟合与趋同吸引子、读题与自知之明、最后一公里决策、外卷盲测、训练 vs 手写三极分叉、跨届对比、移植实验、一份程序两个人协同、两两克制、同一时刻对比、足球转播级技术统计） |
| [`花费表.md`](花费表.md) | 11 席 API 折算费用、Token 统计与 TPU 机时成本表（仅含公开单价口径数字） |
| [`profiles/`](profiles/) | 9 份逐席深度技术解析：8 位训练选手（[`astra.md`](profiles/astra.md)、[`opus.md`](profiles/opus.md)、[`neon.md`](profiles/neon.md)、[`qwen.md`](profiles/qwen.md)、[`deepseek.md`](profiles/deepseek.md)、[`kimi.md`](profiles/kimi.md)、[`glm.md`](profiles/glm.md)、[`doubao.md`](profiles/doubao.md)）+ 3 位手写对照合篇（[`control.md`](profiles/control.md)） |
| [`experiments/`](experiments/README.md) | 4 份 0 故障控制变量专题实验终版报告（反事实与消融、外卷盲测、移植公平性、跨届公平对比），附 27 份精简源码/移植 diff 补丁（`patches/`）与 6 个脱敏复现/统计脚本（`scripts/`） |
| [`data/`](data/) | 脱敏结构化数据表（`整合_总表.csv` / `.json`、7 份专题实验结果 JSON）与 9 张定稿分析图表 PNG |
