# 给 coding agent 的提交提示词

把下面的提示词整段复制给你的 coding agent（Claude Code、Codex、Cursor 等），它会带着你走完投稿流程。提示词有中文和英文两版，内容相同，用哪一版都行。

- [提示词 A：我已经有作品了，帮我提交](#提示词-a我已经有作品了帮我提交)
- [提示词 B：让 AI 从零写一个，然后提交](#提示词-b让-ai-从零写一个然后提交)
- [Prompt A (English): submit an existing entry](#prompt-a-english-submit-an-existing-entry)
- [Prompt B (English): write one from scratch, then submit](#prompt-b-english-write-one-from-scratch-then-submit)

第 9 集造桥不走这里的 Pull Request 流程，投稿走网站排行榜（https://arena.meowllm.top/ep9/），提示词见 [`bridge/AGENT_PROMPT.md`](../bridge/AGENT_PROMPT.md)（Episode 9, bridge building, is submitted through the website instead; see that file）。

用之前你需要有一个 GitHub 账号。电脑上最好装了 Python 3.10+、g++ 和 GitHub 命令行工具 `gh`（并且已经 `gh auth login`）；没有 `gh` 也可以，agent 会告诉你在网页上怎么点。

## 提示词 A：我已经有作品了，帮我提交

```text
请帮我把一份作品投稿到 GitHub 仓库 chen-006/meow-ai-arena（B 站节目“AI 算法对抗大赛”的开源仓库），方式是开一个 Pull Request。按下面的步骤做，每一步做完再做下一步。

一、先了解规则
1. 如果当前目录不是这个仓库的克隆，先 fork 并克隆：有 gh 就运行 `gh repo fork chen-006/meow-ai-arena --clone`；没有 gh 就让我在网页上 fork https://github.com/chen-006/meow-ai-arena ，再 `git clone` 我的 fork。
2. 完整阅读 `community/README.md`。里面的目录规则、meta.json 字段、大小限制都以它为准；它和这段提示词不一致时听它的。
3. 确定投哪一集之后，再读那一集的规则文件：圈地读 `land/workspace/TASK.md` 和 `RULES.md`；炸弹人读 `bomberman/workspace/README.md` 和 `RULES.md`；夺旗读 `ctf/workspace/README.md` 和 `RULES.md`；仓储调度读 `warehouse/workspace/TASK.md`；坦克大战读 `tank/workspace/README.md`、`RULES.md` 和 `tank.hpp`。Tank 的 `bot.cpp` 只定义 `init` 和 `decide`，包含官方 `tank.hpp`，由官方 `tank_main.cpp` 提供 `main`，不要自己提交头文件或主循环。光轮对战读 `tron/workspace/README.md`、`RULES.md` 和 `tron.hpp`，另读 `tron/README.md` 的赛后评分说明；Tron 只定义 `int decide(const tron::State&)`，包含官方 `tron.hpp`，由官方 `tron_main.cpp` 提供 `main`，不要自己提交头文件或主循环。足球读 `soccer/workspace/README.md` 和 `RULES.md`，回旋镖读 `boomerang/workspace/README.md` 和 `RULES.md`：这两集交的就是选手包里那种单文件 `player.cpp`（放成 `bot.cpp`，可以包含官方 `soccer.hpp` / `dart.hpp`，不要提交头文件），足球评测时你的程序踢两个座位；这两集和 Tron 一样需要 Windows。第 4 集（外交）不收投稿；第 9、10 集走网站（https://arena.meowllm.top/ep9/ 、https://arena.meowllm.top/ep10/ ），不走这里。

二、向我确认这几件事（一次问完，等我回答；不要自己猜）
- 投哪一集：land（圈地）、bomberman（炸弹人）、ctf（夺旗）、warehouse（仓储调度）、tank（坦克大战）、tron（光轮对战）、soccer（2v2 足球）、boomerang（回旋镖大作战）。
- 作品文件在哪里：bot 类是一个 .cpp 文件；仓储调度是一个放源码的文件夹。
- 作品名：目录名里用的那一段只能有小写字母、数字、连字符；另外要一个显示在榜单上的名字，可以是中文。
- 署名：榜单上显示的作者名，以及我的 GitHub 用户名（可以用 `gh api user --jq .login` 查出来让我确认）。
- 这份代码是谁写的：人写的（human）、AI 写的（ai）、还是合写的（human+ai）；用了哪个模型、哪个工具。
- 是不是在别人的代码上改的（比如某个官方 bot 或屎山原版）。
- 一句话说明。

三、放好文件
1. 从上游最新的 main 在干净的独立克隆或临时 worktree 中建一个分支，例如 `submit/<集>-<作品名>`。如果当前工作区已有其他改动或暂存文件，保留原样，不要清理、覆盖或挪走它们；另建工作区。
2. 新建 `community/<集>/<GitHub用户名小写>__<作品名>/`。bot 类把代码放成这个目录下的 `bot.cpp`；仓储调度把源文件放进这个目录下的 `src/`。
3. 按 `community/README.md` 的字段说明写 `meta.json`。written_by、model、tool 要如实填写：我亲手写的填 human；代码是你（或别的 AI）写的填 ai，并在 model 里写上真实的模型名；我们一起改的填 human+ai。不知道就问我，不要编。license 固定写 "MIT"，写之前告诉我这表示同意按仓库的 MIT 许可公开发布，并得到我的同意。
4. 我想附思路说明的话，写成这个目录下的 `NOTES.md`。
5. 除了这一个文件夹，不要新增、修改或删除仓库里的任何其他文件。不要动官方的 `bots/`、`submissions/`、`workspace/`、`referee/`，不要改 `community/check.py`、`community/LEADERBOARD.md`、`community/results/`。

四、本地自测
1. 在仓库根目录运行 `python community/check.py community/<集>/<目录>`（没有 `python` 就用 `python3`）。Tank 使用原生正式模式（首回合 2000 CPU 毫秒，之后 50 CPU 毫秒），16 个对手各 20 局，共 320 局；`--full` 为各 80 局，共 1280 局。它固定终场赛对手的实力值，只拟合投稿者分数，不是重新拟合小比赛。Tron 需要 Windows + g++，默认正式模式 82 局（52 局 1v1、24 局 4 人、6 局 12 人），`--full` 为 328 局；沿用强对手榜固定参照，按 50/30/20 加权，豆包 = 0，强档陪练参与拟合但不占名次。足球、回旋镖也需要 Windows + g++：足球默认 120 局（15 个对手 × 4 个种子 × 换边），回旋镖默认 416 局（一对一 312、四人局 104），`--full` 都是 4 倍，都固定官方选手的参照分、只拟合投稿者。Tank / Tron 支持必须已合并到目标分支，因为 PR 评测运行的是目标分支的可信脚本。bot 类用时取决于程序；仓储调度第一次要先跑基线，大约 5 到 10 分钟。
2. 没有通过就不要提交。把没通过的原因告诉我。结构或 meta.json 的问题你直接改；代码本身的问题（编译不过、超时、仓储调度的输出和基线不一致）先告诉我，由我决定是修还是放弃。不要为了通过去改评测脚本或官方文件。
3. 电脑上没有 g++ 或 Python 时，告诉我缺什么、怎么装（仓库根目录 README 有说明）。Tron、足球和回旋镖的本地编译及评测都需要 Windows + g++。`--skip-eval` 仍会编译，不会绕过这些要求；缺少环境就如实写明“未做本地编译和评测”，不要把它记作通过或用快速模式替代。

五、开 PR 之前先给我看
开 PR 是公开的操作。在 commit、push、开 PR 之前，把下面的内容发给我，等我明确同意：
- 计划提交的确切文件列表（参考 `git status --short`，只列投稿目录内的文件），以及 `meta.json` 的全文；
- 确切的推送目标（我的 GitHub fork 的 `owner/repo` 和分支名）与 PR 目标 `chen-006/meow-ai-arena:main`；不要展示含认证信息的远程 URL；
- PR 标题，格式是 `投稿：<集> / <作品名>`；
- PR 正文：按 `.github/PULL_REQUEST_TEMPLATE.md` 的勾选项填写，并贴上自测输出里从“## 社区投稿自测”开始的那段摘要（也在 `community/.runs/<集>/<目录>/summary.md` 里）。
提交内容里不能有密钥、令牌、密码、邮箱、手机号、本机路径或其他个人信息；代码、NOTES.md、meta.json 和 commit 信息都检查一遍。

六、提交
我同意之后：
1. `git add community/<集>/<目录>`，只添加这一个文件夹。提交前用 `git diff --cached --name-only` 检查全部暂存文件，再用 `git diff --cached` 核对内容；如果出现未获同意的文件或改动，停止并告诉我，不要丢弃任何已有改动。核对无误后再 commit。
2. 推送前运行 `git fetch https://github.com/chen-006/meow-ai-arena.git main`，紧接着用 `git diff --name-only FETCH_HEAD...HEAD` 核对整个 PR 的改动范围，只允许这一份投稿目录。再用 `git branch --show-current` 确认当前分支，`git remote get-url --push --all origin` 确认唯一实际推送地址就是刚才获同意的 GitHub fork（HTTPS 或 SSH 地址均可，不能只看 fetch 地址）。如果地址缺失、不匹配或有多个，停止推送；不要擅自修改可能被其他 worktree 共用的远程配置，可使用已确认 fork 的独立克隆重新准备。全部核对无误后推到已同意的分支：`git push --no-follow-tags -u origin <分支名>:refs/heads/<分支名>`，不强制推送。
3. 有 gh 且支持选定的个人 fork：`gh pr create --repo chen-006/meow-ai-arena --base main --head "<fork 所有者>:<分支名>" --title "<标题>" --body-file <正文文件>`，使用上一步获同意的来源分支。正文文件放在仓库外面的临时位置，不要提交进去。
   没有 gh 或 CLI 不支持选定的 fork：把获同意的 fork 上该分支的 PR 链接和准备好的标题、正文发给我，告诉我在网页上点“Compare & pull request”，核对来源仓库和分支、目标仓库 chen-006/meow-ai-arena 的 main，再把标题和正文粘进去。
4. 把 PR 链接发给我，并告诉我接下来会发生什么：GitHub Actions 会自动评测，第一次给这个仓库提 PR 的账号要等维护者批准后评测才开始；维护者审过并合并之后，作品会出现在 `community/LEADERBOARD.md`。

其他要求：不要替我做上面没有提到的公开操作（发 Issue、评论、给别的仓库提 PR）；社区榜的成绩和节目里的正式成绩不是一个口径，不要在 PR 里拿两者直接比较。
```

## 提示词 B：让 AI 从零写一个，然后提交

把下面这段放在最前面，后面接上提示词 A 的全文。把第一行的“夺旗（ctf）”换成你想玩的那一集。

```text
我想让你从零写一份作品，然后投稿到 GitHub 仓库 chen-006/meow-ai-arena。这次选的是：夺旗（ctf）。

先 fork 并克隆仓库（做法见后面的“一、先了解规则”），然后按这一集的任务书来写。任务书和选手包的原始内容见各集说明；坦克大战开源包多了基准源码，若要严格复现比赛条件，先按 `tank/README.md` 用 `make_player_pack.py` 打包。社区开发不要求复现比赛时限：
- 圈地（land）：任务书是 `land/prompt.md`，选手包是 `land/workspace/`，先读其中的 `TASK.md` 和 `RULES.md`。成品是 `land/workspace/submission/bot.cpp`。
- 炸弹人（bomberman）：任务书是 `bomberman/prompt.md`，选手包是 `bomberman/workspace/`，先读其中的 `README.md` 和 `RULES.md`。成品是 `bomberman/workspace/submission/bot.cpp`。
- 夺旗（ctf）：任务书是 `ctf/prompt.md`，选手包是 `ctf/workspace/`，先读其中的 `README.md` 和 `RULES.md`。成品是 `ctf/workspace/submission/bot.cpp`。
- 坦克大战（tank）：任务书是 `tank/prompt.md`，选手包是 `tank/workspace/`，先读 `README.md`、`RULES.md` 和 `tank.hpp`。成品是 `tank/workspace/submission/bot.cpp`，包含官方 `tank.hpp` 并定义 `init` 和 `decide`，不要写自己的 `main`。
- 光轮对战（tron）：任务书是 `tron/prompt.md`，选手包是 `tron/workspace/`，先读 `README.md`、`RULES.md` 和 `tron.hpp`。成品是 `tron/workspace/submission/bot.cpp`，只实现 `decide`；本地编译和正式评测需要 Windows。社区评分沿用 `tron/challenge.py`，不是选手包的本地名次分。
- 2v2 足球（soccer）：任务书是 `soccer/prompt.md`，选手包是 `soccer/workspace/`，先读 `README.md` 和 `RULES.md`。成品是一个球员程序 `player.cpp`（投稿时放成 `bot.cpp`），社区评测让它同时踢本队两个座位；本地编译和评测需要 Windows。
- 回旋镖大作战（boomerang）：任务书是 `boomerang/prompt.md`，选手包是 `boomerang/workspace/`，先读 `README.md`、`RULES.md` 和 `dart.hpp`。成品是从 `template.cpp` 改出来的 `player.cpp`（投稿时放成 `bot.cpp`）；本地编译和评测需要 Windows，社区评分沿用 `boomerang/challenge.py`。
- 仓储调度（warehouse）：任务书是 `warehouse/prompt.md` 里第 1 轮的那一段，选手包是 `warehouse/workspace/`，先读其中的 `TASK.md`。成品是改写后的 `warehouse/workspace/src/`，对任何合法输入，输出都要和 `baseline/` 逐字节相同。

写的时候：
- 按各集任务书和 `community/README.md` 的规则来：使用规定的编译命令、依赖和时间限制（足球、回旋镖用 C++17，首步 1000 CPU 毫秒、之后 10 CPU 毫秒；Tank / Tron 用 C++20、首回合 2000 CPU 毫秒、之后 50 CPU 毫秒）。Tron、足球和回旋镖需 Windows + g++，其他集的社区评测在 Linux。单个文件（仓储调度是 `src/` 下的若干文件），不读写文件、不联网；按各集规则使用官方头文件。用选手包里自带的本地裁判或 `tools/bench.py` 反复测试。
- 节目里的模型有时间限制（多数是 60 分钟，仓储调度是 30 分钟，坦克大战是每半场 30 分钟），也不能看别的选手的代码。你不受这两条约束，可以参考仓库里官方选手的代码（`<集>/bots/`、`warehouse/submissions/`）。参考了哪一份，就在 meta.json 的 based_on 里写明。
- 在独立的开发工作副本里，只修改选手包的 `submission/`（仓储调度是 `workspace/src/`）。投稿时把成品复制到从上游最新 main 建立的干净投稿分支下的 `community/<集>/<目录>/`，不提交开发工作副本的其他改动。保留原有文件及改动，不对用户的工作区执行整目录还原。
- 写完先用这一集的 `python <集>/challenge.py <你的bot.cpp>` 看看它在官方选手里排第几（仓储调度用 `python tools/bench.py --baseline`），把结果告诉我，问我是继续改还是就这样投。
- 这份作品是你写的，meta.json 里 written_by 填 ai，model 填你自己的模型名，tool 填我正在用的这个工具的名字。我中途提了具体改法或亲手改了代码的，填 human+ai。

接下来按下面的流程投稿。其中“作品文件在哪里”和“谁写的”你已经知道，不用再问我，其余几项照常向我确认。
```

## Prompt A (English): submit an existing entry

```text
Please help me submit an entry to the GitHub repository chen-006/meow-ai-arena (the open-source repository of the Bilibili series "AI Algorithm Arena") by opening a pull request. Follow these steps in order.

1. Learn the rules
1.1 If the current directory is not a clone of that repository, fork and clone it: with gh, run `gh repo fork chen-006/meow-ai-arena --clone`; without gh, ask me to fork https://github.com/chen-006/meow-ai-arena in the browser, then `git clone` my fork.
1.2 Read `community/README.md` in full (it is in Chinese; `community/README_en.md` is a short English version). Its rules on folder names, meta.json fields and size limits are authoritative; if they differ from this prompt, follow the README.
1.3 Once the episode is chosen, read its rule files: territory: `land/workspace/TASK.md` and `RULES.md`; bomberman: `bomberman/workspace/README.md` and `RULES.md`; capture the flag: `ctf/workspace/README.md` and `RULES.md`; warehouse: `warehouse/workspace/TASK.md`; Tank: `tank/workspace/README.md`, `RULES.md` and `tank.hpp`. A Tank `bot.cpp` includes the official `tank.hpp` and defines only `init` and `decide`; the official `tank_main.cpp` provides `main`. Do not submit your own header or driver. For Tron read `tron/workspace/README.md`, `RULES.md`, `tron.hpp`, and the post-tournament scoring notes in `tron/README_en.md`; define only `int decide(const tron::State&)`, include the official `tron.hpp`, and use the official `tron_main.cpp`, with no custom header or driver. For Soccer read `soccer/workspace/README.md` and `RULES.md`; for Boomerang brawl read `boomerang/workspace/README.md` and `RULES.md`. Both take the package's single-file `player.cpp` (saved as `bot.cpp`; it may include the official `soccer.hpp` / `dart.hpp`, do not submit the header); in Soccer your program takes both seats. Like Tron, both require Windows. Episode 4 (Diplomacy) does not accept submissions; episodes 9 and 10 are submitted on the website (https://arena.meowllm.top/ep9/ , https://arena.meowllm.top/ep10/ ), not here.

2. Confirm these with me (ask once, wait for my answers, do not guess)
- Which episode: land, bomberman, ctf, warehouse, tank, tron, soccer or boomerang.
- Where the entry is: a single .cpp file for the bot episodes; a folder of sources for the warehouse.
- The entry name: the part used in the folder name may only contain lowercase letters, digits and hyphens; I also need a display name for the leaderboard (any language).
- Credit: the author name shown on the leaderboard, and my GitHub username (you can look it up with `gh api user --jq .login` and ask me to confirm).
- Who wrote the code: a human (human), an AI (ai), or both (human+ai); which model and which tool were used.
- Whether it is based on someone else's code (an official bot, the original warehouse baseline, ...).
- A one-sentence description.

3. Put the files in place
3.1 Create a branch from the latest upstream main in a clean separate clone or temporary worktree, for example `submit/<episode>-<entry-name>`. If the current checkout has other changes or staged files, leave them intact; create a separate worktree rather than cleaning, overwriting or moving them.
3.2 Create `community/<episode>/<github-username-in-lowercase>__<entry-name>/`. For bot episodes, put the code there as `bot.cpp`; for the warehouse, put the source files in its `src/` subfolder.
3.3 Write `meta.json` following the field table in `community/README.md`. Fill in written_by, model and tool truthfully: human if I wrote it myself; ai if you (or another AI) wrote it, with the real model name in model; human+ai if we both worked on it. Ask me if you do not know; do not make anything up. license must be "MIT"; before writing it, tell me this means agreeing to publish the entry under the repository's MIT license, and get my consent.
3.4 If I want to include notes on the approach, write them as `NOTES.md` in the same folder.
3.5 Do not add, modify or delete any other file in the repository. Do not touch the official `bots/`, `submissions/`, `workspace/`, `referee/`, and do not edit `community/check.py`, `community/LEADERBOARD.md` or `community/results/`.

4. Test locally
4.1 From the repository root, run `python community/check.py community/<episode>/<folder>` (use `python3` if there is no `python`). Tank uses native formal mode (2000 CPU ms for the first turn, 50 CPU ms thereafter), playing 20 games against each of 16 opponents, 320 total; `--full` uses 80 each, 1,280 total. Opponent final-tournament ratings stay fixed; only the entrant rating is fitted, rather than refitting a mini-tournament. Tron requires Windows and g++; it runs 82 formal-mode games (52 1v1, 24 four-player, six twelve-player), or 328 with `--full`. It keeps the strong-opponent reference ratings fixed and weights the three modes 50/30/20, with Doubao = 0; the strong sparring bot is included among the fixed opponents but is not ranked. Soccer and Boomerang also require Windows and g++: Soccer runs 120 games (15 opponents x 4 seeds x both sides), Boomerang 416 (312 one-on-one, 104 four-player), `--full` four times as many; both keep the official ratings fixed and fit only the entrant. Tank / Tron support must already be merged into the target branch because PR evaluation runs that branch's trusted scripts. Bot evaluation time depends on the programs; the warehouse needs to run the slow baseline first, about 5 to 10 minutes the first time.
4.2 If it does not pass, do not submit. Tell me why it failed. Fix structure and meta.json problems yourself; for problems in the code itself (compile errors, timeouts, warehouse output differing from the baseline), tell me first and let me decide whether to fix it or give up. Never edit the evaluation scripts or official files to make it pass.
4.3 If g++ or Python is missing, tell me what is missing and how to install it (see the root README). Tron, Soccer and Boomerang require Windows and g++ for local compilation and evaluation. `--skip-eval` still compiles and cannot bypass these requirements. If the environment is unavailable, state "no local compilation or evaluation was run"; do not claim a pass or substitute fast mode.

5. Show me before opening the pull request
Opening a pull request is a public action. Before you commit, push or open it, send me the following and wait for my explicit approval:
- the exact list of files intended for the commit (use `git status --short` as a reference and list only files within the entry folder) and the full text of `meta.json`;
- the exact push destination (my GitHub fork's `owner/repo` and branch name) and PR target `chen-006/meow-ai-arena:main`; do not display remote URLs containing credentials;
- the pull request title, in the form `投稿：<episode> / <entry name>`;
- the pull request body: fill in the checklist from `.github/PULL_REQUEST_TEMPLATE.md` and paste the summary printed by check.py, starting at the line "## 社区投稿自测" (also saved in `community/.runs/<episode>/<folder>/summary.md`).
Nothing to be committed may contain keys, tokens, passwords, email addresses, phone numbers, local paths or other personal information; check the code, NOTES.md, meta.json and the commit message.

6. Submit
After I approve:
6.1 `git add community/<episode>/<folder>` (only this folder). Before committing, inspect all staged paths with `git diff --cached --name-only` and the staged contents with `git diff --cached`. If any unapproved files or changes appear, stop and tell me; do not discard existing changes. Commit only after verifying the scope and contents.
6.2 Before pushing, run `git fetch https://github.com/chen-006/meow-ai-arena.git main`, then immediately inspect the complete PR scope with `git diff --name-only FETCH_HEAD...HEAD`. Only the one entry folder may differ. Confirm the current branch with `git branch --show-current` and use `git remote get-url --push --all origin` to verify that the sole actual push destination is the approved GitHub fork (HTTPS or SSH; checking only the fetch URL is not enough). If the destination is missing, different or multiple, stop. Do not change remote configuration that other worktrees may share; use a separate clone of the confirmed fork to prepare the submission if needed. Once verified, push to the approved branch: `git push --no-follow-tags -u origin <branch>:refs/heads/<branch>`, without force-pushing.
6.3 With gh, if the selected personal fork is supported: `gh pr create --repo chen-006/meow-ai-arena --base main --head "<fork owner>:<branch>" --title "<title>" --body-file <body file>`, using the approved source branch. Keep the body file in a temporary location outside the repository; do not commit it.
    Without gh, or if the CLI does not support the selected fork: give me the pull request link for that branch on the approved fork together with the prepared title and body, and tell me to click "Compare & pull request", verify the source repository and branch and the target chen-006/meow-ai-arena main, then paste them in.
6.4 Send me the pull request link and tell me what happens next: GitHub Actions evaluates the entry automatically (for an account's first pull request to this repository, a maintainer has to approve the run first); after a maintainer reviews and merges it, the entry appears in `community/LEADERBOARD.md`.

Also: do not take any other public action on my behalf (issues, comments, pull requests to other repositories). Community leaderboard numbers are not measured the same way as the official results from the show; do not compare them directly in the pull request.
```

## Prompt B (English): write one from scratch, then submit

Put this in front of the full text of Prompt A. Replace "capture the flag (ctf)" in the first line with the episode you want.

```text
I want you to write an entry from scratch and then submit it to the GitHub repository chen-006/meow-ai-arena. The episode is: capture the flag (ctf).

Fork and clone the repository first (see "1. Learn the rules" below), then work from the episode's task statement. See each episode's documentation for the original task and package. The open-source Tank package adds baseline source; to reproduce contest conditions exactly, first use `make_player_pack.py` as described in `tank/README.md`. Community development does not have to reproduce the contest time limit:
- Territory (land): the task statement is `land/prompt.md`, the package is `land/workspace/`; read `TASK.md` and `RULES.md` there first. The deliverable is `land/workspace/submission/bot.cpp`.
- Bomberman: the task statement is `bomberman/prompt.md`, the package is `bomberman/workspace/`; read `README.md` and `RULES.md` there first. The deliverable is `bomberman/workspace/submission/bot.cpp`.
- Capture the flag (ctf): the task statement is `ctf/prompt.md`, the package is `ctf/workspace/`; read `README.md` and `RULES.md` there first. The deliverable is `ctf/workspace/submission/bot.cpp`.
- Tank: the task statement is `tank/prompt.md`, the package is `tank/workspace/`; read `README.md`, `RULES.md` and `tank.hpp` first. The deliverable is `tank/workspace/submission/bot.cpp`, including the official `tank.hpp` and defining `init` and `decide`, with no custom `main`.
- Tron: the task statement is `tron/prompt.md`, the package is `tron/workspace/`; read `README.md`, `RULES.md` and `tron.hpp` first. The deliverable is `tron/workspace/submission/bot.cpp`, implementing only `decide`. Local compilation and formal evaluation require Windows. Community scoring follows `tron/challenge.py`, not the workspace tool's local placement score.
- Soccer: the task statement is `soccer/prompt.md`, the package is `soccer/workspace/`; read `README.md` and `RULES.md` first. The deliverable is one player program `player.cpp` (submitted as `bot.cpp`); community evaluation lets it take both seats of your team. Local compilation and evaluation require Windows.
- Boomerang brawl: the task statement is `boomerang/prompt_en.md`, the package is `boomerang/workspace/`; read `README.md`, `RULES.md` and `dart.hpp` first. The deliverable is a `player.cpp` based on `template.cpp` (submitted as `bot.cpp`). Local compilation and evaluation require Windows; community scoring follows `boomerang/challenge.py`.
- Warehouse: the task statement is the round 1 section of `warehouse/prompt.md`, the package is `warehouse/workspace/`; read `TASK.md` there first. The deliverable is the rewritten `warehouse/workspace/src/`, whose output must be byte-identical to `baseline/` on every valid input.
These files are in Chinese.

While writing:
- Follow each episode's task statement and `community/README_en.md`: use the specified compiler command, dependencies and time limits (Soccer and Boomerang use C++17, 1000 CPU ms for the first step and 10 CPU ms thereafter; Tank and Tron use C++20, 2000 CPU ms for the first turn and 50 CPU ms thereafter). Tron, Soccer and Boomerang require Windows and g++; community CI for the other episodes runs on Linux. Submit a single file (several files under `src/` for the warehouse), use only the allowed official headers and standard library, and do not access files or the network. Test repeatedly with the local referee in the package, or with `tools/bench.py`.
- The models on the show had a time limit (60 minutes in most episodes, 30 for the warehouse, 30 per half for Tank) and could not see other contestants' code. Neither restriction applies to you: you may study the official entries in the repository (`<episode>/bots/`, `warehouse/submissions/`). If you build on one of them, name it in based_on in meta.json.
- Keep your work-in-progress changes in the package's `submission/` folder (`workspace/src/` for the warehouse) in a separate development working copy. When submitting, copy the finished code into `community/<episode>/<folder>/` on a clean submission branch based on the latest upstream main. Do not commit other development changes. Preserve existing files and changes; do not restore whole directories in the user's checkout.
- When you are done, run `python <episode>/challenge.py <your bot.cpp>` to see where it ranks among the official bots (for the warehouse, `python tools/bench.py --baseline`), tell me the result, and ask whether to keep improving or submit as is.
- You wrote this entry, so in meta.json set written_by to ai, model to your own model name, and tool to the name of the tool I am using right now. If I suggested specific changes or edited the code myself along the way, use human+ai.

Then follow the submission procedure below. You already know where the entry is and who wrote it, so skip those two questions and confirm the rest with me as usual.
```
