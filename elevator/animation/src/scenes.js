// 每颗雷一段配置：看哪几层（view）、哪几部梯、视频秒→模拟秒变速（warp）、标注、横幅、表情差分出场时间
// 标注文字只写日志里看得到的事实；"为什么"一律取自该选手的 雷清单.json（后果/给接盘侠）
const DEST = '#38bdf8', RED = '#ef4444', DARKRED = '#b91c1c', VIP = '#f59e0b', GREY = '#334155';
window.SCENES = {
  step1: {
    title: '阶跃 · 雷 1', nick: '满载锁报修', bet: 30, name: '阶跃',
    cars: ['A'], view: [3.55, 12.95], loadChip: true,
    warp: [[0, 19.5], [1.0, 20.2], [2.4, 21.5], [6.4, 37], [8.0, 40], [12.0, 130], [14.5, 620], [16.5, 620]], dur: 16.5,
    callouts: [
      {side: 'both', v0: 0.9, v1: 2.6, car: 'A', text: '第 20 秒：A 梯报修\n车上还有 8 个人'},
      {side: 'clean', v0: 2.7, v1: 5.0, car: 'A', text: '报修了也先把车上的人送完'},
      {side: 'bug', v0: 2.7, v1: 5.6, car: 'A', text: '到 5 楼不停，一路往上开'},
      {side: 'bug', v0: 6.4, v1: 8.2, car: 'A', text: '到 12 楼停住——门不开'},
      {side: 'bug', v0: 8.6, v1: 11.8, x: 0.62, f: 11.2, size: 26, text: '下客也被当成"上客"\n满载 → 不许停'},
    ],
    carMarks: [{side: 'bug', car: 'A', v0: 6.6}],
    flash: 6.6, persona: {in: 6.8, awk: 14.5}, okAt: 10.6,
    banners: {
      clean: [[10.6, '8 人全部送到（第 96 秒）']],
      bug: [[6.8, '出事：报修后满载车不开门放人'], [9.0, '在 5～12 楼之间来回空跑'], [14.5, '第 620 秒判停摆：8 人一个没下来']],
    },
    legend: [['去5', DEST, null, '= 这位乘客要去 5 楼'], ['报修', RED, '#fff', '= 这部梯报修了']],
    custom(c) {
      if (c.P.key !== 'bug' || c.v < 8.0) return;
      const n = c.d.cars.A.halts.filter(h => h[0] <= c.s).length;
      c.pill(`空跑 ${n} 趟 · 开门 0 次`, c.g.lobX + 60, c.g.Y(12.95) + 40, 28, '#0f172a', '#fca5a5', 14, 8);
    },
  },
  minimax3: {
    title: 'MiniMax · 雷 3', nick: '满载接老板', bet: 20, name: 'MiniMax',
    cars: ['A', 'B'], view: [8.5, 11.95], loadChip: true, timers: ['boss1'], fadeOk: 2,
    warp: [[0, 28], [1.5, 32.5], [9.5, 48], [11, 75], [13, 75]], dur: 13,
    callouts: [
      {side: 'clean', v0: 1.6, v1: 3.8, car: 'A', dx: 40, text: '满载：不停，直接开过去', align: 'left'},
      {side: 'clean', v0: 4.0, v1: 6.4, car: 'B', text: 'B 梯来接老板'},
      {side: 'bug', v0: 2.9, v1: 5.3, car: 'A', dx: 30, align: 'left', text: '满载 944 kg\n老板 70 kg 挤不进'},
      {side: 'bug', v0: 5.4, v1: 7.4, car: 'A', dx: 30, align: 'left', text: '关上……又开一次'},
      {side: 'bug', v0: 7.6, v1: 9.4, car: 'B', text: '最后还是 B 梯接走老板'},
    ],
    carMarks: [{side: 'bug', car: 'A', v0: 3.0, v1: 9.0}],
    flash: 2.9, persona: {in: 3.1, awk: 11}, okAt: 9.6,
    banners: {
      clean: [[9.6, '满载梯不停，老板由 B 梯接']],
      bug: [[3.2, '出事：满载了还给老板开门'], [7.4, '7 秒里白开 2 次门'], [11, '老板晚 6 秒，8 人晚到 14 秒']],
    },
    legend: [['去19', DEST, null, '= 乘客要去的楼'], ['老板 去20', VIP, '#fff', '= 老板']],
  },
  deepseek5: {
    title: 'DeepSeek · 雷 5', nick: '早高峰封楼上', bet: 20, name: 'DeepSeek',
    cars: ['A', 'B', 'C'], view: [8.55, 12.95], timers: ['p1'], showMode: true, fadeOk: 2,
    warp: [[0, 97], [1.2, 100.5], [4.6, 122], [7.6, 160], [8.6, 163], [10.6, 200], [12.4, 212], [14.5, 214]], dur: 14.5,
    callouts: [
      {side: 'both', v0: 1.1, v1: 2.7, x: 0.62, f: 11.2, text: '第 100 秒：早高峰中\n10 楼有人要下楼'},
      {side: 'clean', v0: 2.0, v1: 3.8, x: 0.3, f: 9.3, text: 'B 梯从 1 楼上来接'},
      {side: 'bug', v0: 2.8, v1: 6.0, x: 0.3, f: 9.3, text: 'B、C 都在 1 楼闲着'},
      {side: 'bug', v0: 7.5, v1: 9.6, car: 'A', dx: 30, align: 'left', text: 'A 梯就停在 10 楼，门不开'},
      {side: 'bug', v0: 9.7, v1: 10.9, x: 0.64, f: 11.4, size: 26, text: '早高峰期间\n楼上的呼叫进不了派单池'},
      {side: 'bug', v0: 10.6, v1: 12.2, x: 0.64, f: 11.4, size: 26, text: '第 200 秒切回平时模式\n才有梯来接'},
    ],
    flash: 7.6, persona: {in: 7.8, awk: 12.4}, okAt: 4.5,
    banners: {
      clean: [[4.5, '10 楼的人等了 21 秒']],
      bug: [[8.0, '出事：早高峰里，楼上没人接'], [12.4, '10 楼的人等了 111 秒']],
    },
    legend: [['去2', DEST, null, '= 乘客要去的楼'], ['等了 N 秒', GREY, '#fff', '= 已经等了多久']],
  },
  neon4: {
    title: 'Neon · 雷 4', nick: '90 秒永封', bet: 12, name: 'Neon',
    cars: ['A', 'B', 'C'], view: [8.55, 11.95], loadChip: true, timers: ['w3', 'w4'], fadeOk: 1.6,
    warp: [[0, 58], [1.0, 64], [4.0, 76], [5.0, 101], [7.6, 112], [9.6, 160], [10.6, 172], [13.6, 741], [15.8, 741]], dur: 15.8,
    callouts: [
      {side: 'both', v0: 1.7, v1: 3.6, car: 'B', dx: 30, align: 'left', text: '满载下来：下 2 人，上 1 人'},
      {side: 'both', v0: 5.6, v1: 7.4, car: 'A', dx: 30, align: 'left', text: '又是：下 2 人，上 1 人'},
      {side: 'bug', v0: 7.5, v1: 9.5, x: 0.62, f: 9.2, size: 26, text: '防抖器把 10 楼当成恶作剧空按\n封锁外呼 90 秒'},
      {side: 'clean', v0: 8.2, v1: 10.2, car: 'B', dx: 30, align: 'left', text: 'B 梯回来接走剩下 2 人'},
      {side: 'bug', v0: 9.5, v1: 11.4, car: 'C', dx: -30, align: 'right', text: 'C 梯就停在 10 楼，门不开'},
      {side: 'bug', v0: 11.4, v1: 13.6, x: 0.62, f: 9.2, size: 26, text: '每 60 秒重按一次\n封锁又续 90 秒'},
    ],
    flash: 9.6, persona: {in: 9.8, awk: 13.6}, okAt: 9.0,
    banners: {
      clean: [[9.0, '剩下 2 人第 141 秒被接走']],
      bug: [[9.8, '出事：10 楼的呼叫被锁死'], [13.6, '第 741 秒判停摆：2 人等了 686 秒']],
    },
    legend: [['去1', DEST, null, '= 乘客要去的楼'], ['9 人 · 995 kg', DARKRED, '#fff', '= 满载']],
    custom(c) {
      if (c.P.key !== 'bug') return;
      const n = c.d.calls.filter(k => k[1] === 10 && k[0] > 112 && k[0] <= c.s).length;
      if (n > 0) c.pill(`重按 ${n} 次，没人理`, c.g.lobX + 70, c.g.Y(10) - c.g.FH * 0.98, 24, '#0f172a', '#fca5a5', 12, 6);
    },
  },
  neon3: {
    title: 'Neon · 雷 3', nick: '报修照揽客', bet: 18, name: 'Neon',
    cars: ['A', 'B'], view: [0.62, 2.98], showMode: true, badgeInCar: true, fadeOk: 2,
    warp: [[0, 0], [1.8, 5.5], [3.4, 7.2], [4.4, 12.5], [8.4, 19.5], [9.6, 23], [11.5, 23]], dur: 11.5,
    callouts: [
      {side: 'both', v0: 2.2, v1: 4.4, car: 'A', dx: 30, align: 'left', text: '第 6 秒：A 梯报修\n该关门清客、停止载客'},
      {side: 'clean', v0: 4.8, v1: 8.2, car: 'B', dx: 30, align: 'left', text: '新来的 4 人改坐 B 梯'},
      {side: 'bug', v0: 4.8, v1: 8.6, car: 'A', dx: 30, align: 'left', text: '报修梯还敞着门\n又吸进 4 个人'},
    ],
    flash: 5.4, persona: {in: 5.6, awk: 9.6}, okAt: 9.6,
    banners: {
      clean: [[9.6, '报修梯关门走人，4 人改坐 B 梯']],
      bug: [[5.6, '出事：报修梯敞着门继续拉客'], [9.6, '报修梯多拉了 4 个人（违规载客）']],
    },
    legend: [['去12', DEST, null, '= 乘客要去的楼'], ['报修', RED, '#fff', '= 这部梯报修了']],
  },
  astra1: {
    title: 'Astra · 雷 1', nick: '值班漏车号', bet: 50, name: 'Astra',
    cars: ['A', 'B', 'C'], view: [0.62, 7.95], timers: ['courier', 'host', 'guest'], fadeOk: 1.5,
    custom(c) {   // 窗口外（12 楼）还在等的人
      for (const p of c.d.pax) if (p.src > c.g.hi && c.s >= p.t && (p.board == null || c.s < p.board)) {
        const w = Math.floor(c.s - p.t), col = w >= 60 ? '#ef4444' : w >= 30 ? '#d97706' : '#334155';
        c.pill(`↑ ${p.src} 楼也有人在等：${w} 秒`, c.g.x0 + c.g.PW - 130, c.g.Y(6) - c.g.FH * 0.62, 24, col, '#fff', 12, 6, 'right');
      }
    },
    warp: [[0, 0], [1.6, 14], [3.2, 19], [5.8, 50], [8.6, 125], [11.6, 648], [13.6, 648]], dur: 13.6,
    callouts: [
      {side: 'both', v0: 1.8, v1: 3.6, car: 'B', dx: 30, align: 'left', size: 24, text: '第 15 秒：B 梯修好回来'},
      {side: 'both', v0: 2.8, v1: 4.4, car: 'A', dx: 30, align: 'left', size: 24, text: '第 18 秒：A 梯报修'},
      {side: 'clean', v0: 4.4, v1: 6.4, x: 0.68, f: 5.15, size: 26, text: 'B 梯接班，挨个去接'},
      {side: 'bug', v0: 4.6, v1: 7.6, x: 0.68, f: 5.15, size: 26, text: '派单表里还写着 A 的车号\n能用的 B 进不了表'},
      {side: 'bug', v0: 7.8, v1: 11.0, x: 0.68, f: 5.15, size: 26, text: '三个人反复按\n三部梯一动不动'},
    ],
    flash: 4.9, persona: {in: 5.0, awk: 11.6}, okAt: 8.6,
    banners: {
      clean: [[8.6, 'B 梯接班，4 人全部送到']],
      bug: [[5.2, '出事：B 梯能用，整栋楼却没人接单'], [11.6, '第 648 秒判停摆：3 人一直没人接']],
    },
    legend: [['报修', RED, '#fff', '= 这部梯报修了'], ['等了 N 秒', GREY, '#fff', '= 已经等了多久']],
  },
  doubao: {
    title: '豆包', nick: '开局 8 秒宕机', name: '豆包', subtitle: '豆包作品原样跑（作品判无效）', solo: 'bug',
    cars: ['A', 'B', 'C'], view: [0.62, 3.1], loadChip: true,
    warp: [[0, 0], [2.6, 5.5], [4.0, 7.6], [4.6, 8.0], [7.0, 8.0]], dur: 7.0,
    persona: {in: 5.0},
    banners: {bug: [[5.0, '第 8 秒：控制器崩溃，三部梯全停 · 7 位乘客 0 人送到', RED, 40]]},
    legend: [['去19', DEST, null, '= 乘客要去的楼']],
    overlay(c) {
      const cv = c.v - 4.6;
      if (cv < 0) return;
      const X = c.X;
      if (cv < 0.45) {   // 花屏抖动
        for (let i = 0; i < 7; i++) {
          const y = (Math.sin(i * 91.7 + cv * 40) * 0.5 + 0.5) * 900 + 100, h = 20 + (i * 37) % 60, dx = Math.sin(i * 13 + cv * 70) * 40;
          X.drawImage(X.canvas, 0, y, c.W, h, dx, y, c.W, h);
        }
      }
      const a = c.outBack(c.clamp((cv - 0.15) / 0.4));
      X.save(); X.translate(960, 430); X.scale(a, a);
      X.shadowColor = 'rgba(0,0,0,.6)'; X.shadowBlur = 30;
      c.rr(-560, -150, 1120, 300, 26); X.fillStyle = '#0f172a'; X.fill(); X.shadowColor = 'transparent';
      X.lineWidth = 6; X.strokeStyle = c.COL.bad; X.stroke();
      c.txt('控制器崩溃', 0, -72, 58, c.COL.bad, 900, 'center');
      X.font = `600 30px Consolas, monospace`; X.fillStyle = '#fecaca'; X.textAlign = 'center';
      X.fillText("AttributeError: module 'sys' has no attribute 'write'", 0, -6);
      X.fillStyle = '#93c5fd'; X.font = `600 26px Consolas, monospace`;
      X.fillText("print('DBG exclude car=%s ...', file=_s)   # _s 是 sys 模块", 0, 50);
      c.txt('一行没删的调试语句', 0, 112, 30, '#cbd5e1', 800, 'center');
      X.restore();
    },
  },
};
