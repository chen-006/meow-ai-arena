# 回放

用浏览器打开 [`../workspace/阶段一/viewer.html`](../workspace/阶段一/viewer.html)，把 `.json` 拖进去就能看，不用装东西。文字版：`python workspace/阶段一/replay.py 回放.json`。

文件名是“组名_第几局_座次”，跟 `results/` 里逐局结果的 `replay`、`tag`、`game` 对得上。全部 7,298 局的回放约 260 MB，没有放进来；想看别的局，用 `python tournament/rerun.py` 照原来的图和种子重打。

## 挑出来的

| 文件 | 看什么 | 回合 |
|---|---|--:|
| [`stage2/duet_bear_toad_vs_lark_mole_0008_bear_toad_lark_mole.json`](stage2/duet_bear_toad_vs_lark_mole_0008_bear_toad_lark_mole.json) | Opus 的车把 Astra 挡在圈外一百回合，MiniMax 从 4 个点追到 10 个，最后 10:10，Astra 超时出局 | 236 |
| [`stage1/d_bear_lark_0023_lark_bear.json`](stage1/d_bear_lark_0023_lark_bear.json) | Astra 和 Opus 同一回合冲线，157.03 对 157.25 | 158 |
| [`stage1/d_boar_lark_0017_lark_boar.json`](stage1/d_boar_lark_0017_lark_boar.json) | 更近的一局，195.06 对 195.11，Gemini 赢 Opus | 196 |
| [`stage1/d_boar_lark_0035_lark_boar.json`](stage1/d_boar_lark_0035_lark_boar.json) | 1v1 里最狠的一撞，双方同时开盾，第 113 回合 | 234 |
| [`stage2/duet_bear_toad_vs_lark_mole_0033_lark_mole_bear_toad.json`](stage2/duet_bear_toad_vs_lark_mole_0033_lark_mole_bear_toad.json) | 全场最狠的一撞，第 141 回合前后 | 245 |
| [`stage1/d_kite_mole_0019_mole_kite.json`](stage1/d_kite_mole_0019_mole_kite.json) | MiniMax 绕着第一个圈点打转，一百回合没进去 | 100 |
| [`stage1/f_000_0005_toad_hare_bear_kite_lark_mid.json`](stage1/f_000_0005_toad_hare_bear_kite_lark_mid.json) | DeepSeek 从第 123 回合起开出场外 23,236 | 225 |
| [`stage1/d_crow_mid_0005_mid_crow.json`](stage1/d_crow_mid_0005_mid_crow.json) | Sonnet 对中档陪练，0:3 开局翻盘 18:17 | 229 |
| [`stage2/duet_bear_toad_vs_lark_mole_0073_lark_mole_bear_toad.json`](stage2/duet_bear_toad_vs_lark_mole_0073_lark_mole_bear_toad.json) | Opus＋MiniMax 从 3:8 追到 15:11 | 331 |
| [`stage2/duet_bear_toad_vs_lark_mole_0045_lark_mole_bear_toad.json`](stage2/duet_bear_toad_vs_lark_mole_0045_lark_mole_bear_toad.json) | 18:18 同一回合冲线 | 313 |
| [`stage1/f_007_0008_mid_toad_bear_crow_boar_hare.json`](stage1/f_007_0008_mid_toad_bear_crow_boar_hare.json) | 六车混战，Astra 和 Sonnet 换了 6 次领先 | 199 |
| [`stage1/f_005_0009_mole_bear_crow_boar_mid_hare.json`](stage1/f_005_0009_mole_bear_crow_boar_mid_hare.json) | 最乱的一局，224 回合撞了 88 次 | 224 |
| [`stage1/f_006_0005_boar_lark_toad_kite_mole_bear.json`](stage1/f_006_0005_boar_lark_toad_kite_mole_bear.json) | Astra 从第四追到第一 | 226 |
| [`stage2/duet_bear_toad_vs_boar_hare_0051_boar_hare_bear_toad.json`](stage2/duet_bear_toad_vs_boar_hare_0051_boar_hare_bear_toad.json) | 看 Astra 怎么遥控豆包，18:4 | 151 |

## 每一对的第一局

1v1 的 28 对、队伍赛的 6 对、分账决斗的 4 队，各放编号最小的那一局，不挑结果。

| 文件 | 谁对谁 | 赢家 | 回合 |
|---|---|---|--:|
| [`stage1/d_bear_boar_0000_bear_boar.json`](stage1/d_bear_boar_0000_bear_boar.json) | GPT-6.3 Astra 对 Gemini 4 Neon | GPT-6.3 Astra | 125 |
| [`stage1/d_bear_crow_0000_bear_crow.json`](stage1/d_bear_crow_0000_bear_crow.json) | GPT-6.3 Astra 对 Claude Sonnet 5.6 | GPT-6.3 Astra | 120 |
| [`stage1/d_bear_hare_0000_bear_hare.json`](stage1/d_bear_hare_0000_bear_hare.json) | GPT-6.3 Astra 对 DeepSeek V4.1 Flash | GPT-6.3 Astra | 122 |
| [`stage1/d_bear_kite_0000_bear_kite.json`](stage1/d_bear_kite_0000_bear_kite.json) | GPT-6.3 Astra 对 Kimi K3.2 Flash | GPT-6.3 Astra | 113 |
| [`stage1/d_bear_lark_0000_bear_lark.json`](stage1/d_bear_lark_0000_bear_lark.json) | GPT-6.3 Astra 对 Claude Opus 5.6 | GPT-6.3 Astra | 120 |
| [`stage1/d_bear_mole_0000_bear_mole.json`](stage1/d_bear_mole_0000_bear_mole.json) | GPT-6.3 Astra 对 MiniMax M4 | GPT-6.3 Astra | 187 |
| [`stage1/d_bear_toad_0000_bear_toad.json`](stage1/d_bear_toad_0000_bear_toad.json) | GPT-6.3 Astra 对 豆包 Seed Evolving | GPT-6.3 Astra | 105 |
| [`stage1/d_boar_crow_0000_boar_crow.json`](stage1/d_boar_crow_0000_boar_crow.json) | Gemini 4 Neon 对 Claude Sonnet 5.6 | Gemini 4 Neon | 218 |
| [`stage1/d_boar_hare_0000_boar_hare.json`](stage1/d_boar_hare_0000_boar_hare.json) | Gemini 4 Neon 对 DeepSeek V4.1 Flash | Gemini 4 Neon | 212 |
| [`stage1/d_boar_kite_0000_boar_kite.json`](stage1/d_boar_kite_0000_boar_kite.json) | Gemini 4 Neon 对 Kimi K3.2 Flash | Kimi K3.2 Flash | 157 |
| [`stage1/d_boar_lark_0000_boar_lark.json`](stage1/d_boar_lark_0000_boar_lark.json) | Gemini 4 Neon 对 Claude Opus 5.6 | Claude Opus 5.6 | 187 |
| [`stage1/d_boar_mole_0000_boar_mole.json`](stage1/d_boar_mole_0000_boar_mole.json) | Gemini 4 Neon 对 MiniMax M4 | Gemini 4 Neon | 112 |
| [`stage1/d_boar_toad_0000_boar_toad.json`](stage1/d_boar_toad_0000_boar_toad.json) | Gemini 4 Neon 对 豆包 Seed Evolving | Gemini 4 Neon | 168 |
| [`stage1/d_crow_hare_0000_crow_hare.json`](stage1/d_crow_hare_0000_crow_hare.json) | Claude Sonnet 5.6 对 DeepSeek V4.1 Flash | Claude Sonnet 5.6 | 110 |
| [`stage1/d_crow_kite_0000_crow_kite.json`](stage1/d_crow_kite_0000_crow_kite.json) | Claude Sonnet 5.6 对 Kimi K3.2 Flash | Kimi K3.2 Flash | 100 |
| [`stage1/d_crow_lark_0000_crow_lark.json`](stage1/d_crow_lark_0000_crow_lark.json) | Claude Sonnet 5.6 对 Claude Opus 5.6 | Claude Opus 5.6 | 159 |
| [`stage1/d_crow_mole_0000_crow_mole.json`](stage1/d_crow_mole_0000_crow_mole.json) | Claude Sonnet 5.6 对 MiniMax M4 | Claude Sonnet 5.6 | 208 |
| [`stage1/d_crow_toad_0000_crow_toad.json`](stage1/d_crow_toad_0000_crow_toad.json) | Claude Sonnet 5.6 对 豆包 Seed Evolving | Claude Sonnet 5.6 | 126 |
| [`stage1/d_hare_kite_0000_hare_kite.json`](stage1/d_hare_kite_0000_hare_kite.json) | DeepSeek V4.1 Flash 对 Kimi K3.2 Flash | Kimi K3.2 Flash | 200 |
| [`stage1/d_hare_lark_0000_hare_lark.json`](stage1/d_hare_lark_0000_hare_lark.json) | DeepSeek V4.1 Flash 对 Claude Opus 5.6 | Claude Opus 5.6 | 123 |
| [`stage1/d_hare_mole_0000_hare_mole.json`](stage1/d_hare_mole_0000_hare_mole.json) | DeepSeek V4.1 Flash 对 MiniMax M4 | DeepSeek V4.1 Flash | 111 |
| [`stage1/d_hare_toad_0000_hare_toad.json`](stage1/d_hare_toad_0000_hare_toad.json) | DeepSeek V4.1 Flash 对 豆包 Seed Evolving | DeepSeek V4.1 Flash | 146 |
| [`stage1/d_kite_lark_0000_kite_lark.json`](stage1/d_kite_lark_0000_kite_lark.json) | Kimi K3.2 Flash 对 Claude Opus 5.6 | Claude Opus 5.6 | 113 |
| [`stage1/d_kite_mole_0000_kite_mole.json`](stage1/d_kite_mole_0000_kite_mole.json) | Kimi K3.2 Flash 对 MiniMax M4 | Kimi K3.2 Flash | 161 |
| [`stage1/d_kite_toad_0000_kite_toad.json`](stage1/d_kite_toad_0000_kite_toad.json) | Kimi K3.2 Flash 对 豆包 Seed Evolving | Kimi K3.2 Flash | 197 |
| [`stage1/d_lark_mole_0000_lark_mole.json`](stage1/d_lark_mole_0000_lark_mole.json) | Claude Opus 5.6 对 MiniMax M4 | Claude Opus 5.6 | 198 |
| [`stage1/d_lark_toad_0000_lark_toad.json`](stage1/d_lark_toad_0000_lark_toad.json) | Claude Opus 5.6 对 豆包 Seed Evolving | Claude Opus 5.6 | 137 |
| [`stage1/d_mole_toad_0000_mole_toad.json`](stage1/d_mole_toad_0000_mole_toad.json) | MiniMax M4 对 豆包 Seed Evolving | MiniMax M4 | 132 |
| [`stage2/duet_bear_toad_vs_boar_hare_0000_bear_toad_boar_hare.json`](stage2/duet_bear_toad_vs_boar_hare_0000_bear_toad_boar_hare.json) | GPT-6.3 Astra＋豆包 Seed Evolving 对 Gemini 4 Neon＋DeepSeek V4.1 Flash | GPT-6.3 Astra＋豆包 Seed Evolving | 224 |
| [`stage2/duet_bear_toad_vs_crow_kite_0000_bear_toad_crow_kite.json`](stage2/duet_bear_toad_vs_crow_kite_0000_bear_toad_crow_kite.json) | GPT-6.3 Astra＋豆包 Seed Evolving 对 Claude Sonnet 5.6＋Kimi K3.2 Flash | GPT-6.3 Astra＋豆包 Seed Evolving | 158 |
| [`stage2/duet_bear_toad_vs_lark_mole_0000_bear_toad_lark_mole.json`](stage2/duet_bear_toad_vs_lark_mole_0000_bear_toad_lark_mole.json) | GPT-6.3 Astra＋豆包 Seed Evolving 对 Claude Opus 5.6＋MiniMax M4 | Claude Opus 5.6＋MiniMax M4 | 188 |
| [`stage2/duet_boar_hare_vs_crow_kite_0000_boar_hare_crow_kite.json`](stage2/duet_boar_hare_vs_crow_kite_0000_boar_hare_crow_kite.json) | Gemini 4 Neon＋DeepSeek V4.1 Flash 对 Claude Sonnet 5.6＋Kimi K3.2 Flash | Gemini 4 Neon＋DeepSeek V4.1 Flash | 380 |
| [`stage2/duet_boar_hare_vs_lark_mole_0000_boar_hare_lark_mole.json`](stage2/duet_boar_hare_vs_lark_mole_0000_boar_hare_lark_mole.json) | Gemini 4 Neon＋DeepSeek V4.1 Flash 对 Claude Opus 5.6＋MiniMax M4 | Claude Opus 5.6＋MiniMax M4 | 261 |
| [`stage2/duet_lark_mole_vs_crow_kite_0000_lark_mole_crow_kite.json`](stage2/duet_lark_mole_vs_crow_kite_0000_lark_mole_crow_kite.json) | Claude Opus 5.6＋MiniMax M4 对 Claude Sonnet 5.6＋Kimi K3.2 Flash | Claude Sonnet 5.6＋Kimi K3.2 Flash | 225 |
| [`duels/bear_vs_toad_0000_bear_toad.json`](duels/bear_vs_toad_0000_bear_toad.json) | GPT-6.3 Astra 对 豆包 Seed Evolving | GPT-6.3 Astra | 145 |
| [`duels/boar_vs_hare_0000_boar_hare.json`](duels/boar_vs_hare_0000_boar_hare.json) | Gemini 4 Neon 对 DeepSeek V4.1 Flash | Gemini 4 Neon | 156 |
| [`duels/crow_vs_kite_0000_crow_kite.json`](duels/crow_vs_kite_0000_crow_kite.json) | Claude Sonnet 5.6 对 Kimi K3.2 Flash | Claude Sonnet 5.6 | 188 |
| [`duels/lark_vs_mole_0000_lark_mole.json`](duels/lark_vs_mole_0000_lark_mole.json) | Claude Opus 5.6 对 MiniMax M4 | Claude Opus 5.6 | 161 |
