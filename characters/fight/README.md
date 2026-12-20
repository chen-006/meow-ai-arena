# 体素小人（武林大会）

本集渲染器用的 19 套格斗身材体素小人（手脚比往期粗、多了出招表情）。每位四个文件：`.glb`（分部件、带顶点色）、`.json`（方块数据）、正面和斜 45 度预览图。[总览.jpg](总览.jpg)。

| 文件名 | 角色 |
|---|---|
| `astra` | 揭榜后的 GPT-6.3，银白微绿头发 |
| `mask_fish` | 揭榜前的「神秘模型」，斗笠、面巾和蓑衣 |
| `opus`、`opus56` | Opus 5.5 和 5.6，同样的橘发棕衣，后者系青金抹额，额前有星芒，脑后有双飘尾 |
| `gemini`、`gemini_s`、`helium` | Neon 用大 Gemini，另有小 Gemini；Helium 沿用大 Gemini 的身形和猫耳，改用紫罗兰配色 |
| `deepseek`、`glm`、`kimi`、`qwen`、`doubao`、`mimo` | 各家 |
| `minimax`、`mistral`、`motif`、`cohere`、`k2`、`sarvam` | 各家 |

由 [`fight/renderer/export_voxchars.py`](../../fight/renderer/export_voxchars.py) 导出。署名：角色形象设计参考：小叶子XIYZ；美术和制作：喵了个猫了个咪了个猫。以 [MIT 许可](../../LICENSE) 发布。角色名里的模型名和公司名属于各自的权利人。
