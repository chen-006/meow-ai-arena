# 第三方依赖声明（`soccer-train/renderer/`）

本目录不含第三方程序或音频打包文件，运行渲染器时会引用以下第三方软件或开源库（请按各自许可使用）：

| 名称 | 版本 | 用途 | 出处 | 许可 |
|---|---|---|---|---|
| Three.js | `0.170.0` | `web/stage/` 实时 3D 渲染与后期处理（未随仓打包，需按 README 安装至 `web/stage/vendor/three/`） | https://github.com/mrdoob/three.js | MIT |
| Blender | `5.2.4`（测试版） | `src/` EEVEE 3D 渲染后端与体素角色网格导出 | https://www.blender.org/ | GPL-2.0-or-later |
| FFmpeg | 任意近版本 | 视频封装、编码与音频混音 | https://ffmpeg.org/ | LGPL / GPL |
| Playwright + Chrome | 任意近版本 | `web/render.py` 驱动无头 Chrome 与 WebCodecs H.264 编码 | https://playwright.dev/ | Apache-2.0 |
| NumPy / Pillow / Matplotlib | Python 3.10+ | 导演层数学计算、信息栏合成与曲线绘制 | PyPI | BSD / HPND / PSF |
| Noto Sans SC（或系统黑体） | 任意 | 信息栏中文与比分渲染 | https://fonts.google.com/noto/specimen/Noto+Sans+SC | OFL-1.1 |
| Mixkit 音效（可选，未收录） | #462 欢呼、#614 哨声 | 进球欢呼与哨声（详见 `素材/音效/音频来源.md`） | https://mixkit.co/ | Mixkit Sound Effects Free License（禁止单独再分发） |

角色头像默认复用仓库内 [`../../boomerang/renderer/assets/avatars/`](../../boomerang/renderer/assets/avatars/NOTICE.md) 中的立绘裁切，其出处与署名说明以该目录和仓库根 `README.md` 为准。
