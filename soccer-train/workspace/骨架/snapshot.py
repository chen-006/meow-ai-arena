"""骨架工具 3/4：比赛要求的"每 15 分钟一个快照"。不管你的模型是什么格式，只要给一个"把当前模型写成 .cpp"的函数。

    from snapshot import Snapshotter
    snap = Snapshotter()                              # 默认存到 ~/work/snapshots/，每 15 分钟一次
    ... 训练循环里每轮调用（很便宜，没到点什么也不做）：
    snap.maybe(lambda path: export_source('my_template.cpp', current_tensors(), path))
    ... 想额外存一份（例如训练结束）：
    snap.save(export_fn, tag='final')                 # → snap_final.cpp

文件名 snap_<比赛已用分钟>.cpp（三位数）。分钟数读 ~/work/clock.json（主办方开赛时放的，和本机 clock.py 同一份）；
找不到 clock.json 就用"本脚本启动后的分钟数"，文件名里带 t（如 snap_t030.cpp）。
按比赛时钟对齐到 0、15、30……分钟的时段，每个时段只存一次；第一次调用立刻存一份。已有的同名快照不会被覆盖（重启训练也一样）。
导出出错或超过 262144 字符时只打印警告、不抛异常，训练不会因此中断。
权重等原始文件想一起留，可以在 export 函数里顺手写到同一目录（如 snap_045.npz）。
"""
import json
import time
from pathlib import Path

CHAR_LIMIT = 262144


def race_start(clock_path=None):
    for p in (clock_path, Path.home() / 'work' / 'clock.json', Path.cwd() / 'clock.json'):
        if p and Path(p).is_file():
            try:
                return float(json.loads(Path(p).read_text(encoding='utf-8-sig'))['start']), Path(p)
            except (OSError, ValueError, KeyError, TypeError):
                pass
    return None, None


class Snapshotter:
    def __init__(self, out_dir=None, every_minutes=15, clock_path=None):
        self.dir = Path(out_dir or (Path.home() / 'work' / 'snapshots')).expanduser()
        self.dir.mkdir(parents=True, exist_ok=True)
        self.every = max(1e-3, float(every_minutes))
        self._clock_arg = clock_path
        self.start, self._clock_file = race_start(clock_path)
        self._clock_mtime = self._clock_file.stat().st_mtime if self._clock_file else None
        self.t0 = time.time()
        self.last_slot = None
        prefix = 'snap_' if self.start is not None else 'snap_t'
        done = [int(p.stem[len(prefix):]) for p in self.dir.glob(prefix + '*.cpp') if p.stem[len(prefix):].isdigit()]
        if done:
            self.last_slot = int(max(done) // self.every)

    def _refresh_clock(self):
        """若比赛时钟更新过（如叫回补时），自动同步最新的 start。"""
        if self._clock_file and self._clock_file.is_file():
            try:
                mt = self._clock_file.stat().st_mtime
                if mt != self._clock_mtime:
                    self._clock_mtime = mt
                    self.start = float(json.loads(self._clock_file.read_text(encoding='utf-8-sig'))['start'])
            except (OSError, ValueError, KeyError, TypeError):
                pass

    def minute(self):
        """当前比赛已用分钟（没有 clock.json 时是脚本启动后的分钟；不小于 0）。"""
        self._refresh_clock()
        return max(0, int((time.time() - (self.start if self.start is not None else self.t0)) // 60))

    def name(self):
        return f'snap_{self.minute():03d}' if self.start is not None else f'snap_t{self.minute():03d}'

    def save(self, export_cpp_fn, tag=None):
        """立刻存一份。export_cpp_fn(path) 把当前模型写成能直接编译的单文件源码。返回路径，失败返回 None。"""
        name = f'snap_{tag}' if tag else self.name()
        path = self.dir / f'{name}.cpp'
        if not tag and path.exists():
            print(f'[快照] {path.name} 已经有了，不覆盖', flush=True)
            return path
        try:
            export_cpp_fn(path)
            n = len(path.read_bytes().decode('utf-8', 'replace'))
        except Exception as e:  # noqa: BLE001  快照失败不能把训练带崩
            print(f'[快照] {name} 没存成：{type(e).__name__}: {e}', flush=True)
            return None
        if n > CHAR_LIMIT:
            print(f'[快照] 警告：{path.name} 有 {n} 字符，超过上限 {CHAR_LIMIT}，这份不能提交', flush=True)
        else:
            print(f'[快照] 已存 {path}（{n} / {CHAR_LIMIT} 字符）', flush=True)
        return path

    def maybe(self, export_cpp_fn):
        """到了新的时段就存一份，否则什么也不做。存了返回路径，没存返回 None。"""
        slot = int(self.minute() // self.every)
        if self.last_slot is not None and slot <= self.last_slot:
            return None
        res = self.save(export_cpp_fn)
        if res is not None:
            self.last_slot = slot
        return res
