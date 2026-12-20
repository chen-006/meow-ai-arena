# 体素小人（武林大会）

本集渲染器用的格斗身材体素小人（手脚比往期粗、多了出招表情）。每位四个文件：`.glb`（分部件、带顶点色）、`.json`（方块数据）、正面和斜 45 度预览图。[总览.jpg](总览.jpg)。

| 文件名 | 角色 |
|---|---|
| `astra` | GPT（本集三档 GPT-6.3 都用它） |
| `opus` | Claude（Opus 5.5、5.6） |
| `gemini`、`gemini_s` | Gemini（大、小） |
| `deepseek`、`glm`、`kimi`、`qwen`、`doubao`、`mimo` | 各家 |
| `minimax`、`mistral`、`motif`、`cohere`、`k2`、`sarvam` | 各家 |

由 [`fight/renderer/export_voxchars.py`](../../fight/renderer/export_voxchars.py) 导出。署名：角色形象设计参考：小叶子XIYZ；美术和制作：喵了个猫了个咪了个猫。以 [MIT 许可](../../LICENSE) 发布。角色名里的模型名和公司名属于各自的权利人。
