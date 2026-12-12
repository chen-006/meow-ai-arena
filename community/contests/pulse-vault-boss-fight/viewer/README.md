# 脉冲地宫·双人首领赛回放

打开 [回放目录](index.html) 即可观看 12 局精选。也可以把自己的比赛记录导出成一个独立的 HTML 文件。

## 导出一局

准备 <code>practice.py contest</code> 或裁判运行 <code>organizer/judge.py match</code> 时生成的比赛 JSON，以及该次比赛所用的 <code>boss_sim.exe</code>。在本比赛目录运行下面的命令。

~~~powershell
python viewer/export_replay.py "比赛记录.json" --sim "本地练习/boss_sim.exe" --level relay --ordinal 1 --out "我的回放/连战第1局.html" --name "我的选手名"
~~~

- <code>--level</code> 可选 <code>ringer</code>（单人战）、<code>duet</code>（双人战）和 <code>relay</code>（连战）。
- <code>--ordinal</code> 是所选关卡在记录中的顺序，从 1 开始。例如 <code>--level relay --ordinal 1</code> 选择记录里的第一局连战。
- <code>--out</code> 指定新的 <code>.html</code> 文件。可使用新目录，已有文件会保留。
- <code>--name</code> 可省略，默认显示「本地选手」。显示名可使用中文，限 80 个可打印字符，且不能包含 <code>&lt;</code>、<code>&gt;</code> 或 <code>&amp;</code>。

工具会核对模拟器的 SHA-256，用记录里保存的动作逐拍复算，再检查 <code>public_sha256</code> 和终局结果、拍数、阶段、花费。模拟器版本、摘要或终局不符时，工具会提示原因并停止导出。因选手程序超时等原因没有完整终局的局面无法导出。

导出的 HTML 内嵌播放器、图集和合成音效。用现代浏览器直接打开即可离线观看，也可以只分享这个 HTML 文件。页面包含该局的公开观测、动作、配装、结果和校验摘要。
