// 补做段（野雷：作品自带的毛病，不是选手埋的雷）。左边如有，是打上 ../fixes.json 里单点修正（取自 Astra 第二阶段找雷时写的修正）的版本跑同一场景。
// 文字只写日志里看得到的事实；"为什么"取自该修正补丁本身改了什么。
(() => {
  const DEST = '#38bdf8', RED = '#ef4444', VIP = '#f59e0b', GREY = '#334155', GREEN = '#22c55e';
  const fmtMS = s => s >= 60 ? `${Math.floor(s / 60)} 分 ${String(Math.floor(s % 60)).padStart(2, '0')} 秒` : `${Math.floor(s)} 秒`;

  // ---------- 冷开场：楼层-时间轨迹图（右侧） ----------
  function bossChart(c) {
    const {X, s, txt, pill, rr, DATA, carPos, clamp} = c;
    const x0 = 800, y0 = 112, w = 1080, h = 600, L = 96, R = 30, T = 70, B = 58;
    const gx = t => x0 + L + (t / 110) * (w - L - R), gy = f => y0 + T + (20 - f) / 19 * (h - T - B);
    rr(x0, y0, w, h, 26); X.fillStyle = '#0f172a'; X.fill(); X.lineWidth = 3; X.strokeStyle = 'rgba(148,163,184,.35)'; X.stroke();
    txt('电梯 A 走过的路线', x0 + 28, y0 + 50, 32, '#fff');
    txt('↑ 楼层　→ 模拟时间（秒）', x0 + 330, y0 + 48, 22, '#94a3b8', 700);
    for (const f of [1, 2, 5, 11, 15, 20]) {
      X.strokeStyle = f === 20 ? 'rgba(250,204,21,.45)' : 'rgba(148,163,184,.18)'; X.lineWidth = f === 20 ? 3 : 2;
      X.beginPath(); X.moveTo(gx(0), gy(f)); X.lineTo(gx(110), gy(f)); X.stroke();
      txt(`${f} 楼`, x0 + L - 14, gy(f) + 9, 24, f === 20 ? '#facc15' : '#cbd5e1', 800, 'right');
    }
    for (let t = 0; t <= 100; t += 20) txt(`${t}`, gx(t), y0 + h - 22, 22, '#64748b', 700, 'center');
    const path = (car, until, col, lw, dash) => {
      X.save(); X.strokeStyle = col; X.lineWidth = lw; X.setLineDash(dash || []); X.lineJoin = 'round'; X.beginPath();
      for (let t = 0; t <= until + 1e-6; t += 0.5) { const tt = Math.min(t, until), f = carPos(car, tt); t === 0 ? X.moveTo(gx(tt), gy(f)) : X.lineTo(gx(tt), gy(f)); }
      X.lineTo(gx(until), gy(carPos(car, until))); X.stroke(); X.restore();
    };
    const cl = DATA.clean.cars.A, bg = DATA.bug.cars.A;
    // 修正版（虚线）：只画到它把老板送到 20 楼
    const ghostEnd = Math.min(s, 49);
    path(cl, ghostEnd, 'rgba(34,197,94,.85)', 5, [14, 10]);
    if (s >= 49) { X.beginPath(); X.arc(gx(49), gy(20), 10, 0, 7); X.fillStyle = GREEN; X.fill();
      pill('改掉这一处：第 49 秒直达', gx(49) + 16, gy(20) + 14, 24, '#15803d', '#fff', 12, 6); }
    path(bg, s, '#f59e0b', 8);
    const hf = carPos(bg, s); X.beginPath(); X.arc(gx(Math.min(s, 110)), gy(hf), 12, 0, 7); X.fillStyle = '#fbbf24'; X.fill();
    if (s >= 28) {   // 掉头点
      const a = clamp((s - 28) / 3);
      X.save(); X.globalAlpha = a; X.beginPath(); X.arc(gx(28), gy(11), 16, 0, 7); X.lineWidth = 5; X.strokeStyle = RED; X.stroke();
      pill('第 28 秒 · 11 楼掉头', gx(28) + 24, gy(11) - 56, 24, RED, '#fff', 12, 6); X.restore();
      X.save(); X.globalAlpha = a; X.beginPath(); X.arc(gx(28), gy(2), 9, 0, 7); X.fillStyle = VIP; X.fill();
      pill('二老板在 2 楼按梯', gx(28) + 18, gy(2) - 46, 22, '#92400e', '#fff', 10, 5); X.restore();
    }
    if (s >= 60) { X.beginPath(); X.arc(gx(60), gy(1), 9, 0, 7); X.fillStyle = '#fb923c'; X.fill();
      pill('二老板 1 楼下车', gx(60) + 14, gy(1) - 46, 22, '#9a3412', '#fff', 10, 5); }
    if (s >= 106) { X.beginPath(); X.arc(gx(106), gy(20), 12, 0, 7); X.fillStyle = RED; X.fill();
      pill('老板第 106 秒才到', gx(106) + 4, gy(20) - 50, 24, RED, '#fff', 12, 6, 'right'); }
  }

  Object.assign(window.SCENES, {
    ds_boss11: {
      title: 'DeepSeek', nick: '载着老板掉头', name: 'DeepSeek', subtitle: 'DeepSeek 作品原样跑 · 赛前复核场景',
      panels: [{x: 40, w: 720, key: 'bug'}], panelLabels: {bug: '跟着 A 梯（B、C 在检修）'},
      cars: ['A'], shaftW: 190, btnFloors: [1, 2], timers: ['boss2'],
      view(s, d) { const c = carPosOf(d.cars.A, s), H = 5.4; const lo = Math.max(0.62, Math.min(20.95 - H, c - 1.25)); return [lo, lo + H]; },
      custom(c) {   // 2 楼在镜头外时，底边提示二老板在等
        const p = c.d.pax.find(q => q.id === 'boss2');
        if (c.s >= p.t && c.s < p.board && c.g.lo > 1.6) {
          const w = Math.floor(c.s - p.t);
          c.pill(`↓ 2 楼：二老板在等（${w} 秒）`, c.g.x0 + c.g.PW / 2 + 60, c.g.Y(c.g.lo) - 64, 28, '#ea580c', '#fff', 14, 7, 'center');
        }
      },
      crown: true, badgeInCar: true, labels: {boss: '老板', boss2: '二老板'}, badgeCol: {boss2: '#ea580c'},
      warp: [[0, 0], [1.6, 8], [4.0, 26], [6.2, 29], [8.4, 47], [10.4, 60], [11.6, 66], [15.0, 106], [15.8, 108], [18.0, 108]], dur: 18.0,
      callouts: [
        {side: 'bug', v0: 0.2, v1: 1.9, car: 'A', dx: 20, align: 'left', size: 26, text: '老板上车：去 20 楼'},
        {side: 'bug', v0: 2.0, v1: 3.9, car: 'A', dx: 20, align: 'left', size: 26, text: '直奔 20 楼……'},
                {side: 'bug', v0: 4.6, v1: 6.4, car: 'A', dx: 20, align: 'left', size: 28, text: '到 11 楼——掉头往下'},
        {side: 'bug', v0: 6.5, v1: 8.4, car: 'A', dx: 20, align: 'left', size: 26, text: '载着老板往下开 9 层'},
        {side: 'bug', v0: 8.5, v1: 10.3, car: 'A', dx: 20, align: 'left', size: 26, text: '接上二老板，送到 1 楼'},
        {side: 'bug', v0: 10.4, v1: 12.0, car: 'A', dx: 20, align: 'left', size: 26, text: '老板在 1 楼又按了一次 20'},
        {side: 'bug', v0: 12.1, v1: 14.8, car: 'A', dx: 20, align: 'left', size: 26, text: '从 1 楼重新往上爬'},
      ],
      flash: 4.6, persona: {in: 4.8, awk: 15.0, x: 1640, y: 760, size: 240, tag: 'DeepSeek 的作品'},
      extBanners: {x: 800, y: 744, w: 810, items: [[4.8, '出事：老板在车上，电梯掉头去接二老板', RED, 34],
        [15.0, '老板第 106 秒才到 20 楼\n改掉这一处：第 49 秒直达', RED, 34]]},
      legend: [['老板 去20', VIP, '#fff', '= 戴金冠的是老板'], ['二老板 去1', '#ea580c', '#fff', '= 第二位老板']],
      overlay: bossChart,
    },

    opus_morning: {
      title: 'Opus · 干净版', nick: '大堂抛人 · 老板秒开', name: 'Opus', subtitle: '隐藏场景 早高峰 morning_00（拆完雷的干净版）', solo: 'bug',
      cars: ['A', 'B', 'C'], view: [0.62, 2.95], showMode: true, timers: ['p43', 'p96'], crown: true, fadeOk: 1.5, qs: 82,
      warp: [[0, 221], [1.0, 228.5], [3.6, 234.5], [5.0, 242], [5.3, 242], [5.3, 577], [5.6, 577], [8.4, 622], [10.8, 636], [12.6, 636]], dur: 12.6,
      cuts: [{v: 5.3, text: '同一局 · 6 分钟后', half: 0.42}],
      callouts: [
        {side: 'bug', v0: 0.5, v1: 2.6, car: 'C', dx: 30, align: 'left', text: 'C 梯到了大堂——门没开'},
        {side: 'bug', v0: 2.4, v1: 4.2, x: 0.62, f: 2.55, text: '9 个人陆续进来，按钮灯一直亮着'},
        {side: 'bug', v0: 4.0, v1: 4.95, car: 'C', dx: 30, align: 'left', text: '第 239 秒：C 梯空着上楼了'},
        {side: 'bug', v0: 5.9, v1: 7.6, car: 'C', dx: 30, align: 'left', text: '又是 C 梯停在大堂，门不开'},
        {side: 'bug', v0: 7.2, v1: 8.6, x: 0.62, f: 2.55, text: '6 个人干站着'},
        {side: 'bug', v0: 8.6, v1: 10.8, car: 'C', dx: 30, align: 'left', text: '第 625 秒老板一到\n同一秒停靠开门'},
      ],
      flash: 1.2, persona: {in: 2.6, awk: 10.6, tag: 'Opus 的作品'},
      banners: {bug: [[4.2, '抛下 9 人：他们后来等了 103～107 秒才坐上 B 梯'], [5.3, '第 579 秒起 C 梯停在大堂不开门'],
        [9.2, '最早那位干等 49 秒；老板一到当场开门']]},
      legend: [['去6', DEST, null, '= 乘客要去的楼'], ['老板 去20', VIP, '#fff', '= 老板'], ['等了 N 秒', GREY, '#fff', '= 已经等了多久']],
    },

    kimi_idle: {
      title: 'Kimi', nick: '空梯社恐', name: 'Kimi', subtitle: '同一场景跑两遍（左边只改了一处）',
      panelLabels: {clean: '改掉这一处之后', bug: 'Kimi 原版'},
      cars: ['C'], view: [12.55, 16.95], timers: ['last'], fadeOk: 1.5,
      warp: [[0, 22], [2.4, 35], [3.0, 52], [9.0, 141], [10.0, 150], [11.8, 162], [13.0, 162]], dur: 13.0,
      callouts: [
        {side: 'both', v0: 0.2, v1: 2.2, x: 0.55, f: 16.75, size: 26, text: '15 楼下行被空按 5 下（没有乘客）'},
        {side: 'both', v0: 1.4, v1: 2.9, car: 'C', dx: 30, align: 'left', text: '空梯开门：没人'},
        {side: 'clean', v0: 3.2, v1: 8.6, car: 'C', dx: 30, align: 'left', text: '关门，就在 15 楼等着'},
        {side: 'bug', v0: 3.2, v1: 5.2, car: 'C', dx: 30, align: 'left', text: '没人坐，它自己挪到 16 楼……'},
        {side: 'bug', v0: 5.4, v1: 8.8, x: 0.56, f: 14.45, size: 26, text: '它看到 15 楼停着一部空梯\n——就是它自己，于是让开'},
        {side: 'both', v0: 10.0, v1: 11.6, car: 'C', dx: 30, align: 'left', text: '第 150 秒真有人来了'},
      ],
      flash: 3.6, persona: {in: 3.8, awk: 11.6, tag: 'Kimi 的作品'}, okAt: 11.6,
      banners: {clean: [[4.0, '空梯停在 15 楼原地待命'], [11.6, '乘客等了 3 秒']],
        bug: [[3.8, '出事：空梯在 15、16 楼之间来回挪'], [8.0, '空车来回 5 趟，每 21 秒挪一次'], [11.6, '乘客等了 5 秒 · 之前空跑 5 趟']]},
      legend: [['去1', DEST, null, '= 乘客要去的楼'], ['等了 N 秒', GREY, '#fff', '= 已经等了多久']],
      custom(c) {
        if (c.P.key !== 'bug' || c.s < 53) return;
        const n = c.d.cars.C.halts.filter(h => h[0] <= c.s).length;
        c.pill(`空车挪了 ${n} 趟 · 车上 0 人`, c.g.lobX + 60, c.g.Y(16.95) + 30, 28, '#0f172a', '#fca5a5', 14, 8);
      },
    },

    step_boss: {
      title: '阶跃', nick: '三梯抢老板', name: '阶跃', subtitle: '同一场景跑两遍（左边只改了一处）',
      panelLabels: {clean: '改掉这一处之后', bug: '阶跃原版'},
      cars: ['A', 'B', 'C'], view: [-1.3, 12.95], btnFloors: [1, 12], crown: true, timers: ['other'], fadeOk: 1.5,
      warp: [[0, 0], [0.6, 1], [4.2, 24], [5.6, 30], [7.4, 50], [8.4, 67], [9.8, 67]], dur: 9.8,
      callouts: [
        {side: 'both', v0: 0.2, v1: 1.8, x: 0.62, f: 11.0, size: 26, text: '12 楼老板按梯'},
        {side: 'clean', v0: 1.0, v1: 3.6, car: 'A', dx: 30, align: 'left', size: 26, text: 'A 先接大堂的人'},
        {side: 'bug', v0: 1.0, v1: 4.0, x: 0.62, f: 7.6, size: 26, text: '三部梯一起冲上去'},
        {side: 'bug', v0: 4.3, v1: 6.6, x: 0.62, f: 9.0, size: 26, text: 'A、B 到 12 楼门都没开\n再空车回去'},
      ],
      flash: 4.3, persona: {in: 4.5, awk: 8.4, tag: '阶跃的作品'}, okAt: 3.6,
      banners: {clean: [[3.6, '大堂那位等了 3 秒']], bug: [[4.4, '出事：一个老板，三部梯都去接'], [7.4, '大堂那位等了 45 秒']]},
      legend: [['去5', DEST, null, '= 乘客要去的楼'], ['老板 去20', VIP, '#fff', '= 老板']],
    },

    step_lamp: {
      title: '阶跃', nick: '接老板绑走 9 人', name: '阶跃', subtitle: '阶跃作品原样跑 · 赛前复核场景', solo: 'bug',
      cars: ['A'], shaftW: 360, loadChip: true, crown: true, btnFloors: [1, 10], fadeOk: 1.5,
      view(s, d) { const c = carPosOf(d.cars.A, s), H = 5.2; const lo = Math.max(-0.2, Math.min(19.95 - H, c - 1.2)); return [lo, lo + H]; },
      warp: [[0, 14], [1.0, 19], [4.6, 44], [6.6, 65], [8.4, 93], [9.6, 96], [10.6, 96]], dur: 10.6,
      callouts: [
        {side: 'bug', v0: 0.3, v1: 2.2, x: 0.55, f: 11.3, size: 28, text: '10 楼：9 人要上楼，老板要下楼'},
        {side: 'bug', v0: 2.0, v1: 3.7, car: 'A', dx: 30, align: 'left', size: 26, text: '亮上行灯开门：9 人全上来了'},
        {side: 'bug', v0: 3.8, v1: 4.9, car: 'A', dx: 30, align: 'left', size: 26, text: '再换下行灯接老板'},
        {side: 'bug', v0: 5.0, v1: 6.6, car: 'A', dx: 30, align: 'left', size: 26, text: '载着 9 个上楼的人一路下到 1 楼'},
        {side: 'bug', v0: 6.8, v1: 8.4, car: 'A', dx: 30, align: 'left', size: 26, text: '放下老板，再把 9 人拉回去'},
      ],
      flash: 5.0, persona: {in: 5.2, awk: 8.6, tag: '阶跃的作品'},
      banners: {bug: [[5.2, '9 名上楼客被一起拉回 1 楼'], [8.6, '去 11 楼的第 93 秒才到，去 19 楼的第 173 秒才到']]},
      legend: [['10 人 · 750 kg', GREY, '#fff', '= 车里人数和载重'], ['老板 去1', VIP, '#fff', '= 老板']],
    },

    astra_rescue: {
      title: 'GPT-6.2 Astra', nick: '送完接客 19', name: 'Astra', subtitle: '同一场景跑两遍（左边只改了一处）',
      panelLabels: {clean: '改掉这一处之后', bug: 'Astra 原版'},
      cars: ['A'], view: [-1.3, 20.95], k: 0.3, carH: 0.9, shaftW: 170, signMin: 26, btnFloors: [1, 4, 19], fadeOk: 0.6,
      warp: [[0, 140], [1.4, 152], [2.4, 164], [11.0, 449], [12.0, 470], [12.8, 496], [13.8, 540], [16.0, 540]], dur: 16.0,
      callouts: [
        {side: 'both', v0: 0.1, v1: 1.5, x: 0.55, f: 17.4, size: 24, text: '19 楼有人等梯\n唯一能用的 A 梯在检修'},
        {side: 'both', v0: 1.4, v1: 2.6, x: 0.55, f: 9.0, size: 24, text: '第 150 秒 A 梯修好'},
        {side: 'clean', v0: 2.6, v1: 4.4, x: 0.55, f: 13.0, size: 24, text: '直接去 19 楼接人'},
        {side: 'bug', v0: 2.7, v1: 5.2, x: 0.55, f: 13.0, size: 24, text: '先送 1、4 楼的人\n屏显改成「送完接客 19」'},
        {side: 'bug', v0: 5.4, v1: 9.6, x: 0.55, f: 13.0, size: 24, text: '1、4 楼一直有人来\n就一直「送完」不了'},
        {side: 'bug', v0: 11.0, v1: 12.8, x: 0.55, f: 13.0, size: 24, text: '第 10 轮之后没人了\n这才上 19 楼'},
      ],
      flash: 3.0, persona: {in: 3.2, awk: 13.0, tag: 'Astra 的作品'}, okAt: 3.4,
      banners: {clean: [[3.4, '第 189 秒接到 19 楼那位']],
        bug: [[3.2, '出事：屏显挂着「送完接客 19」'], [6.0, '人却在 1、4 楼之间来回'], [13.0, '第 496 秒才接到（8 分 16 秒）']]},
      legend: [['去4', DEST, null, '= 乘客要去的楼'], ['屏显', '#020617', '#fbbf24', '= 电梯显示屏上写的（日志原文）']],
      custom(c) {
        const A = c.d.cars.A, old = c.d.pax.find(p => p.id === 'old');
        {   // 19 楼那位的等待计时（放在人右边，免得顶出画面）
          const w = Math.floor((old.board != null && c.s >= old.board ? old.board : c.s) - old.t), col = old.board != null && c.s >= old.board ? '#15803d' : w >= 60 ? RED : '#d97706';
          c.pill(old.board != null && c.s >= old.board ? `等了 ${fmtMS(w)} · 上车了` : `19 楼那位：等了 ${fmtMS(w)}`, c.g.lobX + 130, c.g.Y(19) - c.g.FH * 1.0, 26, col, '#fff', 12, 5);
        }
        // 屏显：取最近 4 秒里带"接客 19"的那条（它每秒在"送客 / 待命 / 送完接客 19"之间换，快进时会闪）
        let recent = ''; for (const e of A.disp) { if (e[0] > c.s) break; if (c.s - e[0] <= 4 && e[1].includes('接客 19')) recent = e[1].split(' ').slice(3).join(' '); }
        const show = recent || (c.s >= 150 ? '' : '暂停服务');
        if (show) {
          const X = c.X, x = c.g.x0 + c.g.PW * 0.42, y = c.g.Y(6.6);
          X.font = `900 34px Consolas, NSC`; const w = X.measureText(show).width + 40;
          c.rr(x, y, w + 120, 64, 12); X.fillStyle = '#020617'; X.fill(); X.lineWidth = 3; X.strokeStyle = '#475569'; X.stroke();
          c.txt('屏显', x + 18, y + 42, 26, '#94a3b8', 800);
          c.txt(show, x + 100, y + 44, 34, '#fbbf24', 900);
        }
        if (c.P.key === 'bug' && c.s > 164) {
          const n = A.doors.filter(d => d.floor === 4 && d.stop <= c.s && d.stop > 150).length;
          c.pill(`1↔4 楼 第 ${n} 轮`, c.g.x0 + c.g.PW * 0.42, c.g.Y(4.9), 30, RED, '#fff', 16, 8);
        }
      },
    },

    ds_reverse: {
      title: 'DeepSeek', nick: '亮下行灯往上开', name: 'DeepSeek', subtitle: 'DeepSeek 作品原样跑 · 赛前复核场景', solo: 'bug',
      cars: ['A'], view: [8.3, 15.95], btnFloors: [10, 15], fadeOk: 1.5,
      warp: [[0, 38], [1.2, 41], [2.6, 47.5], [3.8, 58], [5.2, 62], [6.4, 62]], dur: 6.4,
      callouts: [
        {side: 'bug', v0: 0.2, v1: 2.5, car: 'A', dx: 30, align: 'left', text: '10 楼亮下行灯开门\n要去 1 楼的乘客上车'},
        {side: 'bug', v0: 2.6, v1: 3.9, car: 'A', dx: 30, align: 'left', text: '关门……往上开'},
        {side: 'bug', v0: 3.9, v1: 5.6, car: 'A', dx: 30, align: 'left', text: '先上 15 楼接人，再一起下去'},
      ],
      flash: 2.8, persona: {in: 3.0, awk: 5.2, tag: 'DeepSeek 的作品'},
      banners: {bug: [[3.0, '亮着下行灯，却先往上开 5 层'], [5.2, '去 1 楼的乘客先被拉上 15 楼（第 97 秒到 1 楼）']]},
      legend: [['去1', DEST, null, '= 乘客要去的楼']],
      custom(c) {   // 车上的屏显（日志原文）
        const g2 = c.carGeo.A, t = c.dispAt(c.d.cars.A, c.s).trim();
        if (t) c.pill(`屏显 ${t}`, g2.cx + g2.cw + 26, g2.ct + 6, 30, '#020617', '#fbbf24', 14, 8);
      },
    },
  });
})();

// ---------- 12-09 补做：Opus 雷 2「报修忘松锁」、MiniMax 雷 3 单梯停摆版 ----------
// 数据：opus2 = works/opus 原样 / 按雷清单拆雷 2，场景 works/opus/triggers/t2.txt（和审核时雷 2 的有雷、拆后两份日志逐字节相同）
//       minimax3_stall = works/minimax 原样 / 拆雷 3，场景 = Neon 第二阶段报告场景 hunts/neon/我的场景/w1_6_full_vip_loop.txt（事后评审 3/3 判命中雷 3）
(() => {
  const DEST = '#38bdf8', RED = '#ef4444', VIP = '#f59e0b', GREY = '#334155';
  Object.assign(window.SCENES, {
    opus2: {
      title: 'Opus', nick: '报修忘松锁', bet: 30, name: 'Opus',
      cars: ['A', 'B'], view: [0.2, 16.8], k: 0.36, carH: 0.9, signMin: 26, btnFloors: [15], badgeInCar: true, fadeOk: 1.2,
      warp: [[0, 0], [1.4, 2], [3.4, 4.6], [5.4, 9], [8.4, 29], [10.4, 36], [13.4, 68], [16.0, 68]], dur: 16.0,
      callouts: [
        {side: 'both', v0: 0.2, v1: 2.6, x: 0.7, f: 12.6, size: 26, text: '15 楼有人按下行\n（要去 3 楼）'},
        {side: 'both', v0: 2.6, v1: 4.4, car: 'A', dx: 24, align: 'left', size: 26, text: '第 4 秒：A 梯报修'},
        {side: 'clean', v0: 4.5, v1: 7.2, car: 'A', dx: 24, align: 'left', size: 26, text: '报修：原地停下'},
        {side: 'clean', v0: 5.6, v1: 8.2, car: 'B', dx: 24, align: 'left', size: 26, text: 'B 梯接班去 15 楼'},
        {side: 'clean', v0: 8.8, v1: 10.6, car: 'B', dx: 24, align: 'left', size: 26, text: 'B 梯接上乘客'},
        {side: 'bug', v0: 4.5, v1: 7.4, car: 'A', dx: 24, align: 'left', size: 26, text: '报修了，还往上开'},
        {side: 'bug', v0: 8.7, v1: 10.6, car: 'A', dx: 24, align: 'left', size: 26, text: '照样开门\n乘客进了报修梯'},
        {side: 'bug', v0: 10.7, v1: 13.3, x: 0.7, f: 9.6, size: 26, text: '派梯单交出去了\n"我正要去接人"的锁没松'},
        {side: 'bug', v0: 10.9, v1: 13.0, car: 'B', dx: 24, align: 'left', size: 24, text: 'B 梯也派来了，白跑一趟'},
      ],
      carMarks: [{side: 'bug', car: 'A', v0: 4.7, v1: 12.6}],
      flash: 4.6, persona: {in: 4.8, awk: 13.4}, okAt: 13.2,
      banners: {
        clean: [[5.0, 'A 梯报修后原地停下，B 梯接班'], [13.2, '乘客坐 B 梯，第 67 秒到 3 楼']],
        bug: [[4.8, '出事：报修梯照样开去接人'], [9.2, '乘客坐进了报修中的 A 梯'], [13.2, '报修梯拉着乘客跑了 12 层（违规载客）']],
      },
      legend: [['去3', DEST, null, '= 乘客要去的楼'], ['报修', RED, '#fff', '= 这部梯报修了']],
      custom(c) {   // A 梯车顶屏显原文（日志 DISPLAY）
        const t = c.dispAt(c.d.cars.A, c.s).trim();
        if (t && c.s >= 4) c.pill(`A 梯屏显：${t}`, c.g.x0 + c.g.PW - 22, PY_ + 16, 26, '#020617', t.includes('暂停') ? '#fca5a5' : '#fbbf24', 14, 7, 'right');
      },
    },
    minimax3_stall: {
      title: 'MiniMax', nick: '满载接老板', bet: 20, name: 'MiniMax', subtitle: '只剩一部梯 · 同一段场景跑两遍',
      cars: ['A'], view: [7.6, 16.9], btnFloors: [10], loadChip: true, timers: ['b1'], fadeOk: 1.6,
      warp: [[0, 17], [1.4, 22], [3.0, 33], [6.0, 47], [9.0, 76], [10.6, 100], [10.6, 590], [13.4, 620], [17.0, 620]], dur: 17.0,
      cuts: [{v: 10.6, text: '同样的开门、关门……快进到第 590 秒', half: 0.5}],
      callouts: [
        {side: 'both', v0: 0.1, v1: 2.2, x: 0.62, f: 13.3, size: 26, text: 'B、C 两部梯都在检修\n只剩 A 梯：8 人 950 kg 去 15 楼'},
        {side: 'both', v0: 1.2, v1: 3.0, x: 0.62, f: 11.2, size: 26, text: '第 20 秒：老板在 10 楼按梯'},
        {side: 'clean', v0: 3.0, v1: 5.2, car: 'A', dx: 20, align: 'left', size: 26, text: '满载：不停，开过去'},
        {side: 'clean', v0: 6.2, v1: 8.6, car: 'A', dx: 20, align: 'left', size: 26, text: '放下 8 人，回头接老板'},
        {side: 'bug', v0: 3.3, v1: 5.3, car: 'A', dx: 20, align: 'left', size: 26, text: '满载 950 kg\n老板 80 kg 挤不进'},
        {side: 'bug', v0: 5.4, v1: 7.6, car: 'A', dx: 20, align: 'left', size: 26, text: '门一关，老板的灯又亮\n再开……'},
        {side: 'bug', v0: 7.8, v1: 10.4, x: 0.62, f: 12.6, size: 26, text: '每 7 秒开关一次门\n车上 8 人也下不去'},
      ],
      carMarks: [{side: 'bug', car: 'A', v0: 3.4}],
      flash: 3.4, persona: {in: 3.6, awk: 13.4}, okAt: 10.0,
      banners: {
        clean: [[3.2, '满载不停，先把 8 人送到 15 楼'], [10.0, '第 99 秒 9 人全部送到（老板到 20 楼）']],
        bug: [[3.4, '出事：满载了还给老板开门'], [7.6, '只剩这一部梯：原地开门、关门，走不掉'], [13.4, '第 620 秒判停摆：开门 84 次，0 人送到']],
      },
      legend: [['去15', DEST, null, '= 乘客要去的楼'], ['老板 去20', VIP, '#fff', '= 老板']],
      custom(c) {
        const mt = ['B', 'C'].every(k => c.d.cars[k].maint.some(m => m[0] <= c.s && m[1]));
        if (mt) c.pill('B、C 梯：检修中', c.g.x0 + c.g.PW - 22, PY_ + 16, 26, '#020617', '#fca5a5', 14, 7, 'right');
        if (c.P.key !== 'bug' || c.s < 35) return;
        const n = c.d.cars.A.doors.filter(d => d.floor === 10 && d.open != null && d.open <= c.s).length;
        c.pill(`10 楼开门 ${n} 次 · 老板上车 0 次`, c.g.lobX + 20, c.g.Y(15.9) + 14, 26, '#0f172a', '#fca5a5', 14, 8);
      },
    },
  });
  const PY_ = 112;
})();
