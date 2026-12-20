# 渲染器

把一份对局回放（`FIGHT-REPLAY 2`，格式见 [../workspace/回放格式.md](../workspace/回放格式.md)）渲染成 30 帧的 mp4：侧视 2.5D、体素小人、按场地换主题、大招切立绘、信息栏。

## 要装什么

| 东西 | 版本 | 说明 |
|---|---|---|
| Blender | 5.2.4 LTS（测试过的版本） | 后台模式，不用装插件。放进 PATH，或用环境变量 `FIGHT_BLENDER` 指到 `blender.exe` |
| Python | 3.10 以上，装 `numpy`、`pillow` | 出片总控和信息栏；`psutil` 可选 |
| ffmpeg | 较新版本 | 放进 PATH，或 `FIGHT_FFMPEG` |
| 中文字体 | Windows 自带的思源黑体 / 宋体（`NotoSansSC-VF.ttf`、`NotoSerifSC-VF.ttf`） | `FIGHT_FONT` 可换黑体；华文行楷随 Office 安装，没有就退回宋体 |

测试过的环境是 Windows 11 + RTX 4060 笔记本显卡。

## 出静帧和出片

在 `fight/` 下运行：

```text
python renderer/src/still13.py replays/boss/第二次_二关_g20.txt 开场@60 大招@super:1 终局@final+12 --pct 50 --samples 8
python renderer/src/make13.py replays/boss/第二次_二关_g20.txt -o renderer/样片/g20.mp4 --pct 75
```

静帧默认写到 `renderer/静帧/`，出片的中间帧在 `renderer/_work/`；中断后原样再跑会续渲。时刻写法见 `still13.py` 开头。

- 造型默认按回放里的选手名选；`--roster 甲,乙,…` 按座位指定（名单见 `src/voxchars/__init__.py`）。
- 不设置 `FIGHT_UNMASK` 时，十分钟版 `gptfish` 戴斗笠和面巾，头像为问号，名号卡、信息栏、对话和胜利页只标「神秘模型」。其他两档默认用银白微绿发的 Astra。`FIGHT_UNMASK=1` 全部露脸，`FIGHT_UNMASK=0` 全部蒙面。
- `FIGHT_THEME=bamboo|dojo|rooftop` 换场地主题，`FIGHT_JIANGHU=0` 不出开场名号卡。

## 成片造型与王冠庭院雨夜

下列命令从 `fight/` 运行。角色由回放中的程序名决定。第一个例子是 5.6 系青金抹额、5.5 不系发带的同框镜头。第二个例子可检查斗笠、头像和胜利页。第三个例子用第二次上山的回放，能同时看到紫罗兰 Helium、青金抹额和露脸的守关者。

```sh
python renderer/src/still13.py "replays/混战回放/单挑_5.6对5.5_十四秒满血_道场.txt" 两代@f251 --samples 10
python renderer/src/still13.py replays/gptfish_vs_opus_g2.txt 神秘@f185 结算@win --samples 10
python renderer/src/still13.py "replays/boss/第二次_一关_g111.txt" 雨夜@f219 --theme dojo:crownrain --samples 10
python renderer/src/make13.py "replays/boss/第二次_二关_g20.txt" -o renderer/样片/g20_rain.mp4 --theme dojo:crownrain --pct 100 --samples 10 --clean 1
```

`--theme dojo:crownrain` 用于 `crown6` 地图，保留平台、机位和碰撞几何，加入三层斜雨、湿石地、冷色天光和暖色灯影。省略主题使用暮色庭院。切换造型或天气后换一个输出文件名或指定新的 `--work` 目录，以免续用旧帧。`--clean 1` 会同时输出无信息栏版。

`opus56` 和 `opus` 共用身形、橘棕头发与原衣。5.6 使用独立的青金抹额头像和青色名牌。Neon 保留原版大 Gemini，`helium` 使用紫罗兰大 Gemini。信息栏的收缩条放在倒计时下方，提前结束的对局不会在庆祝动作中误弹提示。造型及署名见 [角色清单](../../characters/fight/README.md)。

## 文件

`src/` 里：`make13.py` 出片总控，`still13.py` 静帧，`render13.py` Blender 入口，`compose13.py` 信息栏和切立绘，`timeline.py` 逐帧时间表和镜头，`engine_replay.py` 读回放，`moves.py` 招式动画，`rig.py` 装配，`stage_*.py` 场地主题，`voxchars/` 一人一个体素小人，`cards13.py` / `namecard13.py` 入场卡和对阵卡，`paths13.py` 外部程序和素材位置。`export_voxchars.py` 把体素小人导出成通用素材（仓库顶层 [`characters/fight/`](../../characters/fight/README.md) 就是这样出的）。

立绘取自仓库顶层 [`art/`](../../art/README.md)；`assets/avatars/` 里另有单独提供的头像，出处见 [NOTICE](assets/avatars/NOTICE.md)。

和节目制作时的差别：写死的本机路径改成仓库相对路径和环境变量；头像改为直接从立绘上裁；只收出片用到的源码，批量出样片的一次性脚本没有收录。画面细节可能和视频略有出入。
