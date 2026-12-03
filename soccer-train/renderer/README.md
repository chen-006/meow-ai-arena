# 第 13 期《训练 AI 踢足球》体素 3D 渲染器

本目录是将 2v2 足球文本回放渲染为 3D 视频画面的完整开源管线（沿用节目第 10～13 期统一体素角色风格），支持两种出片后端，共用同一套 Python 导演层（时间表、镜头、平滑插值、踢球脚部 IK、撞击反应与比分信息栏）：

1. **three.js 实时渲染后端（推荐，`web/`）**：普通 Python 导演层导出网格与逐帧矩阵 → 无头 Chrome（three.js r170 + WebCodecs H.264 硬件编码）→ ffmpeg 合成，单局约 1～2 分钟，1920×1080 30 fps。
2. **Blender EEVEE 后端（`src/`）**：由 Blender 5.2 直接执行 `src/render_s.py` 渲染 3D 帧 + PIL 叠加信息栏 + ffmpeg 合成。

## 依赖准备

### 1. 基础 Python 依赖（两后端共用）

- Python 3.10+：`pip install numpy pillow`（绘制学习曲线 `src/curve_chart.py` 另需 `matplotlib`）
- `ffmpeg`：加入 `PATH`，或通过环境变量 `SOCCER_FFMPEG` 指定路径。
- 字体（可选）：默认自动查找系统的 Noto Sans SC / 微软雅黑 / 黑体；可用环境变量 `SOCCER_FONT` 指定 `.ttf`/`.ttc` 路径。
- 角色头像：默认自动复用仓库已有头像 [`../../boomerang/renderer/assets/avatars/`](../../boomerang/renderer/assets/avatars/NOTICE.md)（无需重复下载）；可用 `SOCCER_AVATARS` 覆盖。

### 2. three.js 后端额外依赖（`web/`）

- Python：`pip install playwright` + 本机 Chrome 浏览器（Playwright 通过 `channel="chrome"` 调用）。
- **three.js r170（第三方 MIT 库，未随仓打包）**：在 `renderer/web/stage/` 下放置 `three@0.170.0` 到 `vendor/three/`（需含 `build/three.module.js` 和 `examples/jsm/`），例如：

```bash
cd soccer-train/renderer/web/stage
npm init -y && npm install three@0.170.0
mkdir -p vendor && cp -r node_modules/three vendor/three
```

### 3. Blender 后端额外依赖（`src/`）

- [Blender 5.2](https://www.blender.org/)（实测 5.2.4），加入 `PATH` 或通过环境变量 `SOCCER_BLENDER` 指定路径。

### 4. 可选音效（Mixkit 许可不随仓分发）

`素材/音效/` 已收录节目自制的踢球声 `踢球_自制.wav`。观众欢呼（`欢呼.mp3`，Mixkit #462）与哨声（`终场哨.mp3`，Mixkit #614）因 Mixkit 许可限制不随仓打包：缺少它们时渲染器会自动跳过这两轨并正常出片；如需完整音效，请按 [`素材/音效/音频来源.md`](素材/音效/音频来源.md) 自行下载后放入 `素材/音效/`。

## 一条命令出片

先准备一份最小任务 JSON（例如 `job.json`）：

```json
{
  "replay": "../replays/astra_vs_opus_s39_9比3.txt",
  "preset": "dusk",
  "tag": "第 13 期 · 正式赛",
  "opts": {
    "start": 0,
    "end": 1200,
    "sps": 12,
    "replay": true,
    "celeb": 2.6,
    "cam": "fit",
    "smooth": true
  }
}
```

### 方式 A：three.js 实时渲染（推荐）

```bash
cd soccer-train/renderer
python web/render.py --job job.json --out out.mp4
# 只渲前 90 帧快速验证：
python web/render.py --job job.json --out sample.mp4 --frames 0:90
# 只出指定静帧（例如第 18 帧和第 127 帧）：
python web/render.py --job job.json --stills 18,127 --dir stills_out
```

### 方式 B：Blender EEVEE 渲染

```bash
cd soccer-train/renderer
python src/make_s.py --job job.json --out out.mp4 --samples 10 --pct 75 --procs 2 --threads 4
# 只渲前 60 帧试片：
python src/make_s.py --job job.json --out sample.mp4 --frames 0:60
```

### 纯 Python 快速自检（无需装 Blender 或 Chrome）

不安装 Blender / Chrome 也可以先验证回放解析、镜头时间表、动作插值与导演层二进制导出是否正常工作：

```bash
cd soccer-train/renderer
python web/py/director.py --job job.json --out _check_out --frames 0:30
```

## 其他工具与本期专用画面

| 脚本 | 用途 |
|---|---|
| `src/stills_s.py` | Blender 按事件出静帧（如 `goal:0`、`replay:1`、`s300`、`final`） |
| `src/evo_split.py` | 进化对比分屏（2×2 / 三格 / 并排逐帧对齐） |
| `src/curve_chart.py` | 绘制训练学习曲线静态图或生长动画 MP4 |
| `src/info_card.py` | 生成选手训练档案信息卡（体素立绘可先用 `src/portrait_vox.py` 在 Blender 中生成） |
| `src/pure_cut.py`、`src/batch_s.py` | 批量出片与按对阵分层抽样拼接纯享版 |
| `src/check_judge.py`、`web/py/verify_probe.py` | 动作与物理判定逐帧对齐核查工具 |

## 许可与署名

本目录代码及自制素材沿用仓库 [MIT 许可](../../LICENSE)。第三方依赖见 [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md)。

角色形象署名：**角色形象设计参考：小叶子XIYZ；美术和制作：喵了个猫了个咪了个猫**（仓库链接：`https://github.com/chen-006/meow-ai-arena`）。
