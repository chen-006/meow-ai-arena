"""跑一个场景：python run.py 场景.txt [--code 代码目录] [--log 日志.txt] [--replay 回放.json] [--html 回放.html]

--code  放 dispatch/ 的目录（默认是本文件旁边的目录）。
输出：一行 JSON 摘要（送达、送错、没送到、平均等待、平均全程……）。
--log    写完整事件日志（每行：秒 事件 ...），这是"行为"的唯一标准：两份代码日志逐行相同 = 行为相同。
--replay 写回放数据（给 viewer.html）；--html 直接生成能双击打开的回放网页。
"""
import argparse
import hashlib
import importlib
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))


def load_controller(code_dir):
    code_dir = os.path.abspath(code_dir)
    if code_dir not in sys.path:
        sys.path.insert(0, code_dir)
    for name in list(sys.modules):
        if name == 'dispatch' or name.startswith('dispatch.'):
            del sys.modules[name]
    mod = importlib.import_module('dispatch')
    return mod.Controller()


def run(scenario_path, code_dir, record_frames=False):
    sys.path.insert(0, HERE)
    from sim.engine import Engine
    from sim.scenario import load
    events = load(scenario_path)
    ctrl = load_controller(code_dir)
    eng = Engine(events, ctrl, record_frames=record_frames)
    summary = eng.run()
    return eng, summary


def main():
    try:
        sys.stdout.reconfigure(encoding='utf-8', errors='replace')
    except (AttributeError, ValueError):
        pass
    ap = argparse.ArgumentParser()
    ap.add_argument('scenario')
    ap.add_argument('--code', default=HERE)
    ap.add_argument('--log')
    ap.add_argument('--replay')
    ap.add_argument('--html')
    ap.add_argument('--title', default='')
    a = ap.parse_args()
    eng, summary = run(a.scenario, a.code, record_frames=bool(a.replay or a.html))
    text = '\n'.join(eng.log) + '\n'
    summary['log_sha1'] = hashlib.sha1(text.encode('utf-8')).hexdigest()[:16]
    if a.log:
        with open(a.log, 'w', encoding='utf-8', newline='\n') as f:
            f.write(text)
    if a.replay or a.html:
        data = {'title': a.title or os.path.basename(a.scenario), 'frames': eng.frames, 'summary': summary,
                'log': eng.log}
        if a.replay:
            with open(a.replay, 'w', encoding='utf-8') as f:
                json.dump(data, f, ensure_ascii=False, separators=(',', ':'))
        if a.html:
            tpl = open(os.path.join(HERE, 'viewer.html'), encoding='utf-8').read()
            blob = json.dumps(data, ensure_ascii=False, separators=(',', ':')).replace('</', '<\\/')
            out = tpl.replace('/*__REPLAY__*/null', blob)
            with open(a.html, 'w', encoding='utf-8') as f:
                f.write(out)
    print(json.dumps(summary, ensure_ascii=False))


if __name__ == '__main__':
    main()
