# 体素小人（赛车）

赛车渲染器里的 8 位驾驶员：`astra`、`opus`、`sonnet`、`gemini`、`kimi`、`deepseek`、`minimax`、`doubao`。比往期的细一倍（头 16 格宽）。每位四个文件：`.glb`（分部件，颜色在顶点色里，没有贴图）、`.json`（方块数据，一格 0.035）、正面和斜 45 度预览图。

可动部件是独立节点：`body`、`head`、`hairback`、`tail`、`armA`、`armB`、`footA`、`footB`，三套表情 `face_open`、`face_tight`、`face_happy` 默认只显示第一套。面朝 +Z，脚底在原点。`face_tight` 和 `face_happy` 导出时多带了位移，换表情前把这两个节点的位置归零，渲染器里就是这么做的。

署名：角色形象设计参考：小叶子XIYZ（B 站）；美术和制作：喵了个猫了个咪了个猫。以 [MIT 许可](../../LICENSE) 发布。角色名里的模型名和公司名属于各自的权利人。
