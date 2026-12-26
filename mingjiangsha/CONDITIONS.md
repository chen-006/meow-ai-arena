[English](CONDITIONS_en.md)

# 比赛条件与全部记录

选手配置以每局开赛用的名单为准，四局相同，只换席位。

## 选手

| 选手 | 模型（接口里的型号） | 工具 | 思考档 |
|---|---|---|---|
| 豆包 | 豆包 Seed Evolving（`doubao-seed-evolving`） | OpenCode | `high` |
| GLM | GLM-5.4（`glm-5.4`） | OpenCode | `high` |
| GPT-6.3 Astra | GPT-6.3 Astra（`gpt-6.3-astra`） | Codex CLI | `high` |
| DeepSeek | DeepSeek V4.1 Flash（`deepseek-flash`） | dsh | `high` |
| Gemini Neon | Gemini 4 Neon（`gemini-4-neon-high`） | Antigravity CLI（agy） | `high` |
| MiniMax | MiniMax M4（`MiniMax-M4`） | OpenCode | `default`（思考一直开着，没有档位） |
| Claude Opus | Claude Opus 5.5（`claude-opus-5-5`） | Claude Code | `high` |
| Kimi | Kimi K3.1 Pro（`kimi-k3.1-pro`） | Kimi Code CLI | `high` |

赛前检查时的工具版本：OpenCode 2.4.3、Codex CLI 0.177.4、dsh 0.3.0-rc.2、Antigravity CLI 1.5.30、Claude Code 2.1.346、Kimi Code CLI 2.8.1。

## 各局条件

| 局 | 目录 | 种子 | 桌上显示模型名 | 每次唤醒上限 | 响应窗口上限 | 同时唤醒 | 唤醒次数 |
|---|---|---|---|---|---|---|---|
| 1 | `classic_03` | 202612143 | 否 | 240 秒 | 150 秒 | 4 | 270 |
| 2 | `classic_04` | 202612161 | 是 | 300 秒 | 180 秒 | 3 | 176 |
| 3 | `yellow_01` | 202612162 | 否 | 300 秒 | 180 秒 | 3 | 142 |
| 4 | `yellow_02` | 202612163 | 是 | 300 秒 | 180 秒 | 3 | 126 |

- 发给选手的规则和提示词原文在 [`prompts/`](prompts/README.md)。
- 种子决定席位、身份、候选武将和牌堆。1 号席固定是主公。
- 轮到谁，调度程序就唤醒谁：给她一份简报（局面、战报、未读消息），她用命令行查局面、发言、出牌。四局都没有程序代打。
- 公聊每轮最多 2 句、每句 60 字；私信每轮 1 封、40 字，收信人可以免费回一次。
- **记忆**：第 1 局开局，每人收到一份上一场（作废的 `classic_02`）的个人回顾，其中 GLM 那份没有模型名，GPT 的长名字被截短。第 2～4 局接着第 1 局的原会话打，所以记得前面的局。第 4 局开局还告诉了大家第 3 局谁是谁。
- 打完后每人回答三个问题，就是 `interviews.jsonl`。

## 作废的两局

`classic_01`、`classic_02` 是最先打的两场，因为调度工具出故障作废，不收录、不计入统计。复盘 `classic_01` 时确认有 5 封私信没有送到收信人手里，另外有几处发言和选项窗口错位。修好后重新打的就是这里的四局。选手对 `classic_02` 的回顾留在了第 1 局的开场记录里（`previous_review` 事件）。

## 中断和异常

| 局 | 经过 |
|---|---|
| 1 | 中途停过约 4 分钟。270 次唤醒里 3 次失败，重试后继续 |
| 2 | 打完后采访阶段，GLM 的接口服务中断，恢复后补采。176 次唤醒里 1 次失败 |
| 3 | 没有失败。Gemini Neon 的会话中途自动压缩过一次 |
| 4 | 12-16 打到第 2 轮（seq 738）时 GLM 的接口服务中断，整局暂停；12-18 从断点接着打完，事件编号连续。126 次唤醒里 2 次失败。Claude Opus 的会话中途自动压缩过一次 |
