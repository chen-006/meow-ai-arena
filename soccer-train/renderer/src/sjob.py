# -*- coding: utf-8 -*-
"""一条片子的全部设置写在一个 job.json 里，Blender 渲染和合成都读它（保证两边算出来的时间表一模一样）。

job 字段：
  replay        回放文件（必填）
  roster        4 个造型名（按座位），不给就按回放名字猜（smatch.Match._cast）
  names         4 个显示名；team_names 两队队名；nn 训练出来的网络属于哪位选手（如 "kimi"）
  opts          时间表参数（stl.Opts）：sps / replay / celeb / start / end / lead_in / tail / goal_limit / cam
  preset        dusk / night / day
  team_colors   两队颜色，默认 左蓝 #2E8CFF、右红 #FF5B4D（系列惯例"左蓝右红"）
  tag           左上角的小标签（如"训练 30 分钟"、"纯享版"）；caption 下沿的说明条（可空）
  hud           true / false：false = 不画比分条（分屏对比时由外面统一画）；names_on：头顶名牌
  cast          回放 PLAYER 名字 → {"key", "label", "team"}（正式比赛按提交名单写，优先于自动猜）"""
import json
import os

import smatch
import stl

DEFAULT_COLORS = ["#2E8CFF", "#FF5B4D"]


def load(path):
    with open(path, encoding="utf-8") as f:
        job = json.load(f)
    return job


def build(job):
    m = smatch.Match(job["replay"], roster=job.get("roster"), names=job.get("names"), team_names=job.get("team_names"),
                     nn_label=job.get("nn"), cast=job.get("cast"))
    tl = stl.Timeline(m, stl.Opts(**job.get("opts", {})))
    job.setdefault("team_colors", list(DEFAULT_COLORS))
    job.setdefault("preset", "dusk")
    return m, tl


def save(job, path):
    os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
    with open(path, "w", encoding="utf-8") as f:
        json.dump(job, f, ensure_ascii=False, indent=1)
