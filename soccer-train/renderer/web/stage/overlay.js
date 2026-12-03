// 信息栏（照 src/compose_s.py 逐项移植到 Canvas 2D；位置按 1920×1080 设计，s = 宽/1920）。
// 比分条、名牌、左上标签 / 回放、进球大字 + 进球人卡片、终场、擦屏转场、下沿说明条、判定叠加（debug）。
const NAVY = [16, 22, 40];
const GOLD = [255, 206, 72];
const SENSOR = 36.0;
const FONT = 'NotoSC';
const WGT = { Black: 900, Bold: 700, Medium: 500 };

function rgbHex(h) { h = h.replace('#', ''); return [0, 2, 4].map(i => parseInt(h.slice(i, i + 2), 16)); }
function mixc(a, b, w) { return [0, 1, 2].map(i => Math.floor(a[i] * (1 - w) + b[i] * w)); }
function css(c, a = 255) { return `rgba(${c[0]},${c[1]},${c[2]},${(a / 255).toFixed(4)})`; }

export class Overlay {
  constructor(ctx, W, H, M, base, scene) {
    this.ctx = ctx; this.W = W; this.H = H; this.M = M; this.base = base;
    this.s = W / 1920;
    this.tc = M.team_colors.map(rgbHex);
    this.av = {};
    this.layer = new OffscreenCanvas(W, H);
    this.lctx = this.layer.getContext('2d');
    this.shadow = null;
  }

  async load() {
    const ff = new FontFace(FONT, 'url(/font/NotoSansSC-VF.ttf)', { weight: '100 900' });
    await ff.load();
    document.fonts.add(ff);
    for (const w of [500, 700, 900]) await document.fonts.load(`${w} 40px ${FONT}`, '进球比分第步回放终场');
    for (const key of new Set(this.M.keys)) {
      for (const sz of [54, 78]) {
        const r = await fetch(this.base + `avatars/${key}_${sz}.png`);
        this.av[key + '_' + sz] = await createImageBitmap(await r.blob());
      }
    }
  }

  // ---------------------------------------------------------------- 画字：模仿 PIL 的 anchor（l/m/r × m/b）和描边
  font(size, w = 'Bold') { return `${WGT[w]} ${Math.max(6, Math.floor(size))}px ${FONT}`; }
  text(ctx, x, y, txt, size, w, fill, anchor = 'mm', stroke = 0, strokeFill = null) {
    ctx.font = this.font(size, w);
    ctx.textAlign = anchor[0] === 'l' ? 'left' : anchor[0] === 'r' ? 'right' : 'center';
    ctx.textBaseline = 'alphabetic';
    const m = ctx.measureText(txt);
    const A = m.fontBoundingBoxAscent, D = m.fontBoundingBoxDescent;
    let yb = y;
    if (anchor[1] === 'm') yb = y + (A - D) / 2;
    else if (anchor[1] === 'b') yb = y - D;
    if (stroke > 0) {
      ctx.lineJoin = 'round';
      ctx.lineWidth = 2 * stroke;
      ctx.strokeStyle = strokeFill;
      ctx.strokeText(txt, x, yb);
    }
    ctx.fillStyle = fill;
    ctx.fillText(txt, x, yb);
  }
  tlen(ctx, txt, size, w) { ctx.font = this.font(size, w); return ctx.measureText(txt).width; }
  rr(ctx, x0, y0, x1, y1, r, fill, stroke = null, lw = 0) {
    ctx.beginPath();
    const rad = Math.max(0, Math.min(r, (x1 - x0) / 2, (y1 - y0) / 2));
    ctx.roundRect(x0, y0, x1 - x0 + 1, y1 - y0 + 1, rad);
    if (fill) { ctx.fillStyle = fill; ctx.fill(); }
    if (stroke) { ctx.lineWidth = lw; ctx.strokeStyle = stroke; ctx.stroke(); }
  }

  project(cam, P) {
    const C = cam.loc, T = cam.tgt;
    let f = [T[0] - C[0], T[1] - C[1], T[2] - C[2]];
    let n = Math.hypot(...f); f = f.map(v => v / n);
    let r = [f[1], -f[0], 0];          // f × (0,0,1)
    n = Math.hypot(...r); r = r.map(v => v / n);
    const u = [r[1] * f[2] - r[2] * f[1], r[2] * f[0] - r[0] * f[2], r[0] * f[1] - r[1] * f[0]];
    const d = [P[0] - C[0], P[1] - C[1], P[2] - C[2]];
    const z = d[0] * f[0] + d[1] * f[1] + d[2] * f[2];
    if (z < 0.1) return null;
    const k = cam.lens / (SENSOR / 2);
    const x = (d[0] * r[0] + d[1] * r[1] + d[2] * r[2]) / z * k;
    const y = (d[0] * u[0] + d[1] * u[1] + d[2] * u[2]) / z * k;
    return [this.W / 2 * (1 + x), this.H / 2 - y * this.W / 2, z];
  }

  // ---------------------------------------------------------------- 比分条
  scoreboard(f) {
    const ctx = this.ctx, M = this.M, s = this.s, W = this.W;
    const cx = W / 2, y0 = 22 * s, h = 76 * s, cw = 150 * s, tw = 400 * s;
    // 阴影（高斯模糊 10）
    ctx.save();
    ctx.filter = `blur(${10 * s}px)`;
    this.rr(ctx, cx - cw / 2 - tw - 6 * s, y0 + 6 * s, cx + cw / 2 + tw + 6 * s, y0 + h + 10 * s, 18 * s, 'rgba(0,0,0,0.431)');
    ctx.restore();
    for (const side of [0, 1]) {
      const col = this.tc[side];
      const box = side === 0 ? [cx - cw / 2 - tw, y0, cx - cw / 2, y0 + h] : [cx + cw / 2, y0, cx + cw / 2 + tw, y0 + h];
      const bg = css(mixc(NAVY, col, 0.18), 236);
      this.rr(ctx, ...box, 16 * s, bg);
      const bw = 10 * s;
      if (side === 0) {
        this.rr(ctx, box[0], box[1], box[0] + bw * 2, box[3], 8 * s, css(col));
        ctx.fillStyle = bg; ctx.fillRect(box[0] + bw, box[1], bw + 1, box[3] - box[1] + 1);
      } else {
        this.rr(ctx, box[2] - bw * 2, box[1], box[2], box[3], 8 * s, css(col));
        ctx.fillStyle = bg; ctx.fillRect(box[2] - bw * 2, box[1], bw + 1, box[3] - box[1] + 1);
      }
      let keys = [M.keys[2 * side], M.keys[2 * side + 1]];
      if (keys[0] === keys[1]) keys = keys.slice(0, 1);
      const av = Math.floor(54 * s), gap = Math.floor(6 * s), n = keys.length;
      keys.forEach((key, k) => {
        const x = side === 0 ? Math.floor(box[0] + 22 * s + k * (av + gap)) : Math.floor(box[2] - 22 * s - av - k * (av + gap));
        ctx.drawImage(this.av[key + '_54'], x, Math.floor(y0 + (h - av) / 2), av, av);
      });
      const name = M.team_names[side];
      let fs = 30 * s;
      const avail = tw - 40 * s - n * (av + gap) - 14 * s;
      while (fs > 14 * s && this.tlen(ctx, name, fs, 'Bold') > avail) fs -= 1;
      if (side === 0) this.text(ctx, box[0] + 30 * s + n * (av + gap) + 4 * s, y0 + h / 2, name, fs, 'Bold', css([245, 247, 252]), 'lm');
      else this.text(ctx, box[2] - 30 * s - n * (av + gap) - 4 * s, y0 + h / 2, name, fs, 'Bold', css([245, 247, 252]), 'rm');
    }
    this.rr(ctx, cx - cw / 2 - 4 * s, y0 - 6 * s, cx + cw / 2 + 4 * s, y0 + h + 6 * s, 18 * s, css([250, 250, 252], 250));
    const [a, b] = f.score;
    let pulse = 0;
    if (f.kind === 'celeb') pulse = Math.max(0, 1 - f.sec / 1.2);
    const g = (f.goal !== undefined && f.goal !== null) ? M.goals[f.goal].team : null;
    for (const [side, v] of [[0, a], [1, b]]) {
      let col = [24, 28, 40];
      if (g === side && pulse > 0) col = mixc(col, this.tc[side], pulse);
      const x = side === 0 ? cx - cw * 0.26 : cx + cw * 0.26;
      this.text(ctx, x, y0 + h / 2 + 1 * s, String(v), 54 * s * (1 + 0.25 * pulse * (g === side ? 1 : 0)), 'Black', css(col), 'mm');
    }
    this.text(ctx, cx, y0 + h / 2 - 2 * s, ':', 40 * s, 'Black', css([120, 124, 140]), 'mm');
    const py0 = y0 + h + 14 * s, pw = 260 * s;
    const t = f.gt, frac = t / Math.max(1, M.n);
    this.rr(ctx, cx - pw / 2, py0, cx + pw / 2, py0 + 26 * s, 13 * s, css(NAVY, 210));
    this.rr(ctx, cx - pw / 2 + 4 * s, py0 + 4 * s, cx - pw / 2 + 4 * s + (pw - 8 * s) * frac, py0 + 22 * s, 9 * s, css([90, 110, 150], 200));
    this.text(ctx, cx, py0 + 13 * s, `第 ${Math.trunc(t)} 步 / ${M.n}`, 16 * s, 'Bold', css([235, 240, 250]), 'mm');
  }

  // ---------------------------------------------------------------- 名牌
  nametags(f, st) {
    const ctx = this.ctx, M = this.M, s = this.s, W = this.W, H = this.H;
    if (f.kind === 'celeb') return;
    const tags = [];
    st.pl.forEach((q, p) => {
      const top = M.heights[p] + (q.dz + 0.22) * M.kc;
      const pr = this.project(st.cam, [q.x, q.y, top]);
      if (!pr) return;
      const name = M.labels[p] + (M.dup[p >> 1] ? ' ' + '①②'[p % 2] : '');
      tags.push([pr, name, p]);
    });
    tags.sort((a, b) => a[0][2] - b[0][2]);
    const items = [];
    for (const [[px, py, z], name, p] of tags) {
      const k = Math.max(0.85, Math.min(1.25, 12.0 / z));
      const fs = 19 * s * k;
      const tw = this.tlen(ctx, name, fs, 'Bold');
      const pad = 9 * s * k, hh = fs + 9 * s * k;
      const box = [px - tw / 2 - pad, py - hh - 8 * s * k, px + tw / 2 + pad, py - 8 * s * k];
      for (let it = 0; it < 3; it++) {
        for (const ob of items) {
          const o = ob.box;
          if (box[0] < o[2] && box[2] > o[0] && box[1] < o[3] + 2 * s && box[3] > o[1] - 2 * s) {
            const dy = box[3] - (o[1] - 3 * s);
            box[1] -= dy; box[3] -= dy;
          }
        }
      }
      items.push({ px, py, z, name, box, p, k, fs, hh });
    }
    items.sort((a, b) => b.z - a.z);
    for (const it of items) {
      const { px, py, box, p, k, fs, hh, name } = it;
      if (box[2] < 0 || box[0] > W || box[3] < 0 || box[1] > H) continue;
      const col = this.tc[p >> 1];
      const lifted = box[3] < py - 8 * s * k - 1;
      if (lifted) {
        ctx.beginPath(); ctx.moveTo(px, box[3]); ctx.lineTo(px, py - 2 * s);
        ctx.lineWidth = Math.max(1, Math.floor(2 * s)); ctx.strokeStyle = css(col, 220); ctx.stroke();
      }
      this.rr(ctx, ...box, hh / 2, css(col, 235), 'rgba(255,255,255,0.784)', Math.max(1, Math.floor(2 * s)));
      ctx.beginPath(); ctx.moveTo(px - 6 * s * k, box[3] - 1); ctx.lineTo(px + 6 * s * k, box[3] - 1); ctx.lineTo(px, box[3] + 7 * s * k);
      ctx.closePath(); ctx.fillStyle = css(col, 235); ctx.fill();
      this.text(ctx, px, (box[1] + box[3]) / 2, name, fs, 'Bold', '#fff', 'mm');
    }
  }

  // ---------------------------------------------------------------- 左上标签 / 回放
  corner(f, i) {
    const ctx = this.ctx, s = this.s;
    const x = 28 * s, y = 26 * s;
    if (f.kind === 'replay') {
      const txt = '回放';
      const tw = this.tlen(ctx, txt, 30 * s, 'Black');
      const box = [x, y, x + tw + 70 * s, y + 52 * s];
      this.rr(ctx, ...box, 14 * s, css([20, 20, 26], 220));
      if (Math.floor(i / 15) % 2 === 0) {
        ctx.beginPath(); ctx.ellipse(x + 26 * s, y + 26 * s, 8 * s, 8 * s, 0, 0, Math.PI * 2); ctx.fillStyle = css([255, 64, 64]); ctx.fill();
      }
      this.text(ctx, x + 46 * s, y + 26 * s, txt, 30 * s, 'Black', '#fff', 'lm');
      this.text(ctx, box[2] + 12 * s, y + 26 * s, `慢动作 × ${this.M.replay_speed.toFixed(1)}`, 20 * s, 'Bold', '#fff', 'lm', Math.floor(3 * s), '#000');
      return;
    }
    const tag = this.M.tag;
    if (tag) {
      const tw = this.tlen(ctx, tag, 24 * s, 'Bold');
      this.rr(ctx, x, y, x + tw + 36 * s, y + 46 * s, 12 * s, css(NAVY, 215));
      this.text(ctx, x + 18 * s, y + 23 * s, tag, 24 * s, 'Bold', css([240, 244, 252]), 'lm');
    }
  }

  caption() {
    const cap = this.M.caption;
    if (!cap) return;
    const ctx = this.ctx, s = this.s, W = this.W, H = this.H;
    const tw = this.tlen(ctx, cap, 30 * s, 'Bold');
    const box = [W / 2 - tw / 2 - 30 * s, H - 96 * s, W / 2 + tw / 2 + 30 * s, H - 44 * s];
    this.rr(ctx, ...box, 14 * s, css(NAVY, 215));
    this.text(ctx, W / 2, (box[1] + box[3]) / 2, cap, 30 * s, 'Bold', css([245, 247, 252]), 'mm');
  }

  // ---------------------------------------------------------------- 进球
  goalBanner(f) {
    const ctx = this.ctx, M = this.M, s = this.s, W = this.W, H = this.H;
    const g = M.goals[f.goal];
    const sec = f.sec;
    const sc = g.scorer;
    const own = !(g.last !== null && g.last >= 0 && Math.floor(g.last / 2) === g.team);
    const col = this.tc[g.team];
    const a = sec < 0.95 ? 1.0 : Math.max(0, 1 - (sec - 0.95) / 0.25);
    const L = this.lctx;
    if (a > 0) {
      const u = Math.min(1, sec / 0.25);
      const k = 1.0 + 0.35 * (1 - u) + 0.08 * Math.sin(Math.min(1, sec / 0.6) * Math.PI) * (sec > 0.25 ? 1 : 0);
      const txt = own ? '乌龙球！' : '进球！';
      const fs = Math.floor(150 * s * k);
      L.clearRect(0, 0, W, H);
      const cy = H * 0.40;
      this.text(L, W / 2 + 6 * s, cy + 8 * s, txt, fs, 'Black', 'rgba(0,0,0,0.47)', 'mm');
      this.text(L, W / 2, cy, txt, fs, 'Black', css(GOLD), 'mm', Math.floor(9 * s * k), css([70, 34, 8]));
      ctx.globalAlpha = a; ctx.drawImage(this.layer, 0, 0); ctx.globalAlpha = 1;
    }
    if (sec > 0.85) {
      const u = Math.min(1, (sec - 0.85) / 0.3);
      const e = 1 - Math.pow(1 - u, 3);
      const out = sec < 2.3 ? 1.0 : Math.max(0, 1 - (sec - 2.3) / 0.3);
      const cw = 560 * s, ch = 104 * s;
      const x0 = W / 2 - cw / 2;
      const y0 = H - 40 * s - ch + (1 - e) * 160 * s + (1 - out) * 160 * s;
      L.clearRect(0, 0, W, H);
      this.rr(L, x0, y0, x0 + cw, y0 + ch, 22 * s, css(NAVY, 235));
      this.rr(L, x0, y0, x0 + 16 * s, y0 + ch, 8 * s, css(col));
      const av = Math.floor(78 * s);
      L.drawImage(this.av[M.keys[sc] + '_78'], Math.floor(x0 + 32 * s), Math.floor(y0 + (ch - av) / 2), av, av);
      const name = M.labels[sc] + (M.dup[sc >> 1] ? ' ' + '①②'[sc % 2] : '');
      const line1 = (own && g.last !== null && g.last >= 0) ? `${M.labels[g.last]} 碰进了自家球门` : `${name} 进球`;
      this.text(L, x0 + 130 * s, y0 + 36 * s, line1, 34 * s, 'Black', '#fff', 'lm');
      this.text(L, x0 + 130 * s, y0 + 74 * s, `${M.team_names[g.team]}  ${g.sA} : ${g.sB}`, 22 * s, 'Bold', css(mixc([255, 255, 255], col, 0.35)), 'lm');
      ctx.globalAlpha = out; ctx.drawImage(this.layer, 0, 0); ctx.globalAlpha = 1;
    }
  }

  finalBanner(f) {
    const ctx = this.ctx, M = this.M, s = this.s, W = this.W, H = this.H;
    const [a, b] = M.final;
    const u = Math.min(1, f.sec / 0.3);
    const cy = H * 0.5;
    ctx.fillStyle = css(NAVY, Math.floor(200 * u));
    ctx.fillRect(0, cy - 80 * s, W, 160 * s + 1);
    this.text(ctx, W / 2, cy - 30 * s, '终场', 44 * s, 'Black', css([255, 255, 255], Math.floor(255 * u)), 'mm');
    const txt = a !== b ? `${M.team_names[0]}  ${a} : ${b}  ${M.team_names[1]}` : `${M.team_names[0]}  ${a} : ${b}  ${M.team_names[1]}（平局）`;
    this.text(ctx, W / 2, cy + 30 * s, txt, 36 * s, 'Bold', css(GOLD, Math.floor(255 * u)), 'mm');
  }

  // ---------------------------------------------------------------- 擦屏
  wipe(f) {
    const ctx = this.ctx, s = this.s, W = this.W, H = this.H;
    const w = f.wipe;
    const g = (f.goal !== undefined && f.goal !== null) ? this.M.goals[f.goal] : null;
    const col = g ? this.tc[g.team] : [80, 90, 120];
    const pos = (w + 1) / 2;
    const slant = H * 0.45, span = W + slant;
    const lead = -slant + pos * 2 * span * 0.62;
    const band = W;
    for (const [off, c, wd] of [[0, [255, 255, 255], 0.06], [0.06, col, 1.0], [1.06, [255, 255, 255], 0.05]]) {
      const x1 = lead - off * band, x0 = x1 - wd * band;
      ctx.beginPath(); ctx.moveTo(x0, H); ctx.lineTo(x1, H); ctx.lineTo(x1 + slant, 0); ctx.lineTo(x0 + slant, 0); ctx.closePath();
      ctx.fillStyle = css(c); ctx.fill();
    }
    if (Math.abs(w) < 0.6) {
      this.text(ctx, W / 2, H / 2, f.wipe_tag === 'in' ? '回放' : '回到比赛', 90 * s, 'Black', '#fff', 'mm', Math.floor(5 * s), css(mixc(col, [0, 0, 0], 0.5)));
    }
  }

  // ---------------------------------------------------------------- 判定叠加（job.debug）
  debug(f, st, i) {
    const D = this.M.dbg;
    if (!D || !['live', 'replay', 'kickoff'].includes(f.kind)) return;
    const ctx = this.ctx, s = this.s, W = this.W, H = this.H, M = this.M, cam = st.cam;
    const S_ = 1 / 700;
    const gt = f.gt, t0 = Math.floor(gt);
    const circle = (cx, cy, r, z, col, wd, dash = false, n = 64) => {
      const pts = [];
      for (let k = 0; k <= n; k++) { const a = 2 * Math.PI * k / n; const pr = this.project(cam, [cx + r * Math.cos(a), cy + r * Math.sin(a), z]); pts.push(pr); }
      ctx.lineWidth = wd; ctx.strokeStyle = col; ctx.lineCap = 'butt';
      for (let k = 0; k < n; k++) {
        if (!pts[k] || !pts[k + 1] || (dash && k % 4 >= 2)) continue;
        ctx.beginPath(); ctx.moveTo(pts[k][0], pts[k][1]); ctx.lineTo(pts[k + 1][0], pts[k + 1][1]); ctx.stroke();
      }
    };
    const label = (P3, txt, col, size = 20) => {
      const pr = this.project(cam, P3);
      if (!pr) return;
      this.text(ctx, pr[0], pr[1], txt, size * s, 'Bold', col, 'mm', Math.max(1, Math.floor(3 * s)), '#000');
    };
    const ball = D.ball, pos = D.pos;
    // 球（判定圆 RB）
    const bt = f.kind === 'replay' || f.kind === 'live' ? null : null;
    const b = st.ball;
    if (b) {
      circle(b[0], b[1], D.RB * S_, 0.02, '#fff', Math.max(2, Math.floor(3 * s)));
    }
    const reach = D.reach * S_;
    st.pl.forEach((q, p) => {
      const col = css(this.tc[p >> 1]);
      const [x, y] = q.phys;
      circle(x, y, D.RP * S_, 0.02, '#fff', Math.max(4, Math.floor(6 * s)));
      circle(x, y, D.RP * S_, 0.02, col, Math.max(2, Math.floor(4 * s)));
      const cd = D.cd[Math.min(t0, M.n)][p];
      if (cd === 0) circle(x, y, reach, 0.02, 'rgb(60,255,110)', Math.max(3, Math.floor(4 * s)));
      else { circle(x, y, reach, 0.02, 'rgb(235,235,235)', Math.max(3, Math.floor(4 * s)), true); label([x, y + reach, 0.05], `冷却${cd}`, 'rgb(200,200,200)', 16); }
    });
    // 脚的触球点（青点；IK 贴球那几帧加品红圈）
    st.pl.forEach((q) => {
      for (const leg of ['footA', 'footB']) {
        const P3 = q.toe[leg];
        if (P3[2] < -5) continue;
        const pr = this.project(cam, P3);
        if (!pr) continue;
        const r = 5 * s;
        if (q.exact[leg]) { ctx.beginPath(); ctx.ellipse(pr[0], pr[1], 2 * r, 2 * r, 0, 0, Math.PI * 2); ctx.lineWidth = Math.max(2, Math.floor(3 * s)); ctx.strokeStyle = 'rgb(255,60,220)'; ctx.stroke(); }
        ctx.beginPath(); ctx.ellipse(pr[0], pr[1], r, r, 0, 0, Math.PI * 2); ctx.fillStyle = 'rgb(60,240,255)'; ctx.fill();
      }
    });
    const lines = [];
    const tag = (p) => M.labels[p] + '①②'[p % 2];
    for (const k of D.kicks) {
      const u = gt - k.t;
      if (u >= -0.6 && u <= 1.2) {
        const [px, py] = pos[k.t][k.p];
        const b0 = ball[k.t];
        const dd = Math.hypot(b0[0] - px, b0[1] - py) / S_;
        label([b0[0], b0[1], 0.55], `踢 ${tag(k.p)} ${Math.round(k.power * 800)} ${k.kind}`, 'rgb(255,230,60)', 22);
        lines.push(`第 ${k.t} 步 踢球：${tag(k.p)} 距离 ${Math.round(dd)} ≤ 500，力度 ${Math.round(k.power * 800)}（${k.kind}）`);
      }
    }
    for (const e of D.touches) {
      const u = gt - (e.t + 1);
      if (u >= -0.8 && u <= 0.8) {
        const q = e.p;
        label([pos[e.t + 1][q][0], pos[e.t + 1][q][1], 1.0], e.bounce ? '撞球' : '贴球', 'rgb(255,150,60)', 18);
        lines.push(`第 ${e.t} 步 球撞身体：${tag(q)}${e.bounce ? '（反弹）' : '（只推开）'}`);
      }
    }
    for (const e of D.bumps) {
      const u = gt - (e.t + 1);
      if (u >= -0.6 && u <= 0.8) {
        const tt = Math.min(M.n, e.t + 1);
        const a_ = pos[tt][e.a], b_ = pos[tt][e.b];
        label([(a_[0] + b_[0]) / 2, (a_[1] + b_[1]) / 2, 1.3], '相撞', 'rgb(230,120,255)', 18);
      }
    }
    for (const e of D.nokicks) {
      if (e.t === t0) {
        if (e.why === 'cooldown') lines.push(`第 ${t0} 步 ${tag(e.p)} 想踢但冷却中（还剩 ${e.val}）→ 不出脚`);
        else if (e.val <= 700) lines.push(`第 ${t0} 步 ${tag(e.p)} 想踢但够不着（距离 ${e.val} > 500）→ 不出脚`);
      }
    }
    const y = H - 40 * s - 30 * s * Math.min(8, lines.length);
    this.rr(ctx, 16 * s, y - 50 * s, 1000 * s, H - 20 * s, 12 * s, 'rgba(0,0,0,0.667)');
    this.text(ctx, 30 * s, y - 28 * s, `判定叠加（three.js）  帧 ${i}  第 ${gt.toFixed(2)} 步  ${f.kind}`, 22 * s, 'Bold', '#fff', 'lm');
    lines.slice(0, 8).forEach((ln, k) => this.text(ctx, 30 * s, y + 30 * s * k, ln, 20 * s, 'Medium', 'rgb(255,240,200)', 'lm'));
  }

  // ---------------------------------------------------------------- 一帧
  draw(f, st, i) {
    const ctx = this.ctx, s = this.s, M = this.M;
    if (f.kind === 'replay') {
      const bh = Math.floor(36 * s);
      ctx.fillStyle = '#000';
      ctx.fillRect(0, 0, this.W, bh + 1);
      ctx.fillRect(0, this.H - bh, this.W, bh + 1);
    }
    if (M.names_on) this.nametags(f, st);
    if (M.hud) this.scoreboard(f);
    this.corner(f, i);
    if (f.kind === 'celeb') this.goalBanner(f);
    if (f.kind === 'final') this.finalBanner(f);
    this.caption();
    if (M.debug) this.debug(f, st, i);
    if (f.wipe !== undefined && f.wipe !== null) this.wipe(f);
  }
}
