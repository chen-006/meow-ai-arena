# 回潮 Slipstream

本作基于 [leinamida 的星跃八代](https://github.com/chen-006/meow-ai-arena/tree/9ec935f4e0b0c40439e2c014278ff46d8bddddec/community/bomberman/leinamida__xingyue-v8) 继续开发，沿用了原有规则推演、位棋盘、残局表、多人评分权重和追击策略。原作者注明上游为星跃二代和官方 GPT-6 Astra。本作保留原版署名与 MIT 许可。

## 新增的决策

- 单挑时同时维护两套视角。用公开状态和每一方的行动历史估计对手的选招，再把预测的落点和放弹与下一回合观察结果比较。近期命中率高且样本量足够时，切换到先猜应答、再选反制的搜索。预测失准时仍按保守策略行动。
- 争进内圈时，双方同时进同一个格子会一起留在原地。回潮会比较谁所在的格子先被缩掉，争夺通道。前期对连续放弹后只剩一条退路的情况另做检查。
- 多人局对附近可放弹对手的放置组合检查退路。进入环形残局后，按同一批对手放弹和走位样本评估候选动作，计入争格、连带停留、击杀份额、先前阵亡者和最终名次。向前推演最多七步，每回合根据真实局面重算。
- 只读写标准输入输出。同一个程序覆盖 2 至 10 人。对手模型不读取可执行文件或名称，不根据地图种子选招。搜索深度、完成的模拟批数会受机器负载影响，长远风险和未知对手的策略仍可能判断有误。

## 许可

MIT License

Copyright (c) 2026 meow-ai-arena contributors

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
