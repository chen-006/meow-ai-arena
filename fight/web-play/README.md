# 第 15 集《武林大会》网页可玩版

真人对战、选手互打、片中回放和源码浏览都在浏览器本机运行。网页用 [比赛引擎](../workspace/fight.hpp) 和 [20 份正式程序](../bots/) 编译 WebAssembly，用 [格斗渲染器](../renderer/) 生成 Three.js 舞台。无需账号或排位赛服务端。

## 第一次运行

请保留仓库的目录结构。使用 Node.js 20 以上、npm、Python 3.10 以上和 NumPy，以及提供 `em++` 的 Emscripten SDK。先按 [emsdk 安装说明](https://emscripten.org/docs/getting_started/downloads.html) 激活工具链，设置 `EMSDK` 或把 `em++` 放进 PATH。Windows 上可把 SDK 放在 `C:\tools\emsdk`。建议把仓库和系统临时目录放在英文路径下。

在仓库根目录运行下面的命令。Windows 默认用 `python`，其他系统默认用 `python3`。需要指定解释器时设置环境变量 `PYTHON`。

```sh
cd fight/web-play
python -m pip install numpy
npm ci
npm run build:all
npm run dev
```

用支持 WebGL 2 和 WebAssembly 的浏览器打开 [本地期页](http://127.0.0.1:4374/ep15/)。若端口被占用，以终端显示的地址为准，路径仍用 `/ep15/`。也可用 `npm run preview` 查看打包后的 `dist/`。浏览器通过 HTTP 加载 Worker、模型和 WASM，直接双击 HTML 无法运行。

| 路径 | 可以做什么 |
|---|---|
| [期页](http://127.0.0.1:4374/ep15/) | 看总榜、相互战绩、上山成绩和规则 |
| [自己打一架](http://127.0.0.1:4374/ep15/play.html) | 单挑或上山，WASD 移动、跳跃和下蹲，J/K 轻重拳，L 防御，U 抓投，I 技能，O 大招，空格冲刺 |
| [看它们打](http://127.0.0.1:4374/ep15/watch.html) | 选程序和场地，当场计算单挑、混战、三打一 |
| [片里那几局](http://127.0.0.1:4374/ep15/replay.html) | 播放、慢放和拖动 15 局已记录的对局 |
| [代码和手记](http://127.0.0.1:4374/ep15/source.html) | 读选手程序、手记、采访、提示词和裁判源码 |

## 构建与更新

`npm run build:all` 按下表顺序执行。第一次需要全量编译。之后改动前端代码可以直接运行 `npm run dev`。

| 命令 | 输入与输出 |
|---|---|
| `npm run build:wasm` | `scripts/episodes/ep15.mjs` 列出选手及参数，`native/fight/` 提供网页接口。从 `../workspace/fight.hpp` 和 `../bots/*/player.cpp` 编译 1 个裁判和 20 个选手。以源码、参数及编译器版本判断是否重编，可加 `-- --force` |
| `npm run build:data` | 从 `../results/`、`../README.md` 等读取榜单和文档。导入 [回放清单](scripts/data/ep15-import.mjs)，用上一步的裁判核对记录的每个局面和结局。地图来自 `../workspace/maps/` 和 `../tournament/hidden/` |
| `npm run build:stage` | 用 Python 导出动作表、6 张网页场地和 16 套网页造型。复用仓库内 [网格记录器和向量运算](../../soccer-train/renderer/web/py/)，无需安装 Blender。若设置过 `FIGHT_RENDER`，请确保它指向匹配的格斗渲染器源码目录 |
| `npm run build` | TypeScript 检查和 Vite 五页打包，静态成品在 `dist/` |

脚本只读本集比赛原件。中间数据在 `scripts/data/ep15_src/`，运行资源在 `public/gen/ep15/`，这些目录和 WASM、场景包均不提交。活动地图和选手程序会在浏览器中按需加载。重打一局时，部分选手按时钟分配搜索时间，不同机器可能打出不同结果。片中回放按已记录的操作重算。

## 与线上版的区别

保留第 15 集的五页、玩法、中文内容、网页造型和美术，页头只在本集内导航。去掉其他期页面、跨站菜单、线上发布配置和部署用的资源版本路径。网页沿用上线版的对应关系，两代 Opus 和两位 Gemini 各共用一种造型。要生成带青金抹额、紫罗兰配色、蒙面问号头像或雨夜王冠庭院的成片，见 [Blender 出片命令](../renderer/README.md)。

测试环境为 Windows、Node.js 26.14.0、Emscripten 6.0.13、Python 3.12 和 NumPy 2.5.1。独立版的依赖见 [第三方说明](THIRD_PARTY_NOTICES.md)。

## 许可与署名

项目代码和节目组自制美术采用仓库的 [MIT 许可](../../LICENSE)。角色形象设计参考：小叶子XIYZ；美术和制作：喵了个猫了个咪了个猫。项目地址见 [meow-ai-arena](https://github.com/chen-006/meow-ai-arena)。

`public/img/avatars/ep15/doubao.webp` 采用豆包官方公开形象，原形象权利归其权利人，不在本仓库 MIT 许可范围内。模型名和公司名归各自权利人所有。
