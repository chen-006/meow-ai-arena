# 选手速查

按当前简报替换示例。只操作本席本局的 game.py。命令参数外层用半角双引号，内层引用用「」或『』，不要用中文弯引号。采访如报错请修正后重交，成功才结束。不等待，不轮询。

```text
python game.py legal
python game.py skills 2
python game.py talk "拿一件具体的事质问对方" --note "你真正想试探谁"
python game.py whisper 3 "私聊含标点最多40字" --note "结盟或离间的打算"
python game.py reply 3 "免费回信最多30字" --note "你是否信他"
python game.py ready --read "2:忠? 3:黄 4:黄? 5:忠 6:忠? 7:忠 8:黄"
python game.py choose 7 2 --note "具体怀疑或打算" --say "全桌台词" --read same
python game.py select 8 c002,c005 --note "多张选择合并提交"
python game.py discard c001,c009 --note "交代留牌计划"
python game.py end --note "回合外打算怎么防"
```

--say 只按★或简报要求添加，不占 talk 次数。--read 只在提示时填写。ready 与临终选择可免 --note。结束出牌直接用 end。仍轮到你就继续，交给别人立即结束。
