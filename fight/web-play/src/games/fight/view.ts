// 画面总管：舞台 + 小人 + 特效 + 镜头 + 信息栏 + 声音。实时对局、看程序对打、回放都用这一个。
// 打击感（照正片 src/timeline.py 的分量表，实时对局里压短）：命中那一下全场停几十毫秒、挨打的人立刻换成受击姿势并抖一下、镜头震、重击带一点径向模糊。
// 停顿是画面和裁判一起停，双方都不多得时间；程序照样一步一步出招，不受影响。
import { Stage, type Quality, type Cam } from './stage';
import { FxLayer, type Fx } from './fx';
import { linHex } from './stage';
import { pose } from './moves';
import { Model, type Visual } from './model';
import { SKILL_CN, RAW, type Ev, type Feel, type World } from './engine';
import { Fighter } from './rig';
import { sfx } from './sfx';

/** 招式号 → 分量 */
const KIND = ['light', 'light', 'kick', 'heavy', 'launcher', 'light', 'kick', 'smash', 'throw', 'kick', 'wave', 'heavy', 'heavy', 'light', 'boom', 'super', 'beam', 'super', 'super', 'super', 'boom'];
const STOP: Record<string, number> = { light: 55, kick: 80, heavy: 130, launcher: 115, smash: 145, throw: 90, wave: 85, boom: 125, super: 55, beam: 12 };
const SHAKE: Record<string, number> = { light: 0.35, kick: 0.6, heavy: 1.15, launcher: 0.9, smash: 1.5, throw: 1, wave: 0.7, boom: 1.6, super: 0.9, beam: 0.35 };
const FH = 1.7;

export interface Info { name: string; char: string; color: string; avatar?: string; tag?: string; human?: boolean }
export interface ViewOpts { quality: Quality; map: string; echoOf?: number[]; focus?: number }

export class View {
  stage!: Stage; fx!: FxLayer; model!: Model;
  private list: Fx[] = []; private clock = 0; private sec = 0;
  cam: Cam = { x: 0, z: 2.6, w: 13 }; private close: { who: number; w: number; until: number } | null = null;
  private shakeA = 0;
  /** 正放到哪一步（实时对局 = 最后一步） */
  cur = -1;
  freeze = 0; private fzT = 0; private vics = new Set<number>(); private lastHit = new Map<number, number>();
  private hud: HTMLElement; private els: any = {}; private lagHp: number[] = []; private tags: HTMLElement[] = [];
  private bubbles: { el: HTMLElement; who: number; until: number }[] = [];
  echoOn = true; feel: Feel = RAW;
  /** 停顿的长短（回放慢放时按比例收短） */
  stopK = 1;
  /** 选人面板占着左半边：镜头拉远、把人挪到右边 */
  aside = false; V: Visual[] = []; combo: { n: number; until: number; by: number }[] = [];
  infos: Info[] = [];
  private ro: ResizeObserver;
  private constructor(readonly root: HTMLElement, readonly canvas: HTMLCanvasElement, readonly o: ViewOpts) {
    this.hud = document.createElement('div'); this.hud.className = 'fg-hud'; root.append(this.hud);
    this.ro = new ResizeObserver(() => this.resize());
  }
  static async mount(root: HTMLElement, o: ViewOpts): Promise<View> {
    const c = document.createElement('canvas'); c.className = 'fg-gl'; root.prepend(c);
    const v = new View(root, c, o);
    v.stage = await Stage.load(c, o.map, o.quality);
    v.fx = new FxLayer(v.stage.fxScene, v.stage.depthU);
    v.resize(); v.ro.observe(root);
    return v;
  }
  resize() { const r = this.root.getBoundingClientRect(); if (r.width > 2) this.stage.resize(Math.round(r.width), Math.round(r.height), devicePixelRatio || 1); }

  async setup(w0: World, infos: Info[], alive: () => boolean = () => true, model?: Model) {
    await this.stage.setFighters(infos.map(i => i.char), infos.some(i => i.human) || (this.o.echoOf || []).length > 1 ? this.o.echoOf || [] : [], w0.mode === 2 && w0.n > 2 ? w0.boss : -1);
    if (!alive()) return;
    this.infos = infos; Fighter.reachK = this.feel.reach;
    this.fx.cols = infos.map(i => linHex(i.color));
    this.reset(w0, model);
    this.hudBuild(w0);
  }
  reset(w0: World, model?: Model) {
    this.model = model || new Model(w0, this.stage.meta.platforms); this.cur = -1;
    this.list = []; this.freeze = 0; this.vics.clear(); this.close = null; this.shakeA = 0; this.stage.punch = 0; this.stage.flashA = 0; this.stage.dim = 1;
    this.lagHp = w0.p.map(p => p.hp); this.combo = w0.p.map(() => ({ n: 0, until: 0, by: -1 }));
    this.bubbles.forEach(b => b.el.remove()); this.bubbles = [];
    const t = this.want(w0.p.map((_, i) => this.model.visual(i, 0)), 0); this.cam = { ...t };
  }

  /** 裁判走完一步：特效、声音、停顿都从事件来。返回这一步要停多少毫秒 */
  onStep(ev: Ev[], quiet = false, s = this.model.steps - 1): number {
    const m = this.model; this.cur = s; const w = m.worlds[s + 1], X = m.X, add = (t: string, x: number, z: number, o: Partial<Fx> = {}) => this.list.push({ t, s, born: this.clock, x, z, ...o });
    let stop = 0; this.vics.clear();
    const off = (i: number) => m.frames[s][i].off;
    const pan = (x: number) => Math.max(-0.8, Math.min(0.8, (X(x) - this.cam.x) / this.cam.w * 1.6));
    for (const e of ev) {
      const v = e.v;
      switch (e.k) {
        case 'HIT': {
          const [a, b, mk, dmg] = v, kind = KIND[mk] || 'light', dir = Math.sign(w.p[b].x - w.p[a].x) || w.p[a].face, x = X(v[4]) + (off(a) + off(b)) / 2;
          const vx = X(w.p[b].x) + off(b) - dir * 0.35;
          add('hit', x * 0.4 + vx * 0.6, Math.min(v[5] / 1000, w.p[b].y / 1000 + 1.5), { a, k: kind, dir });
          let f = STOP[kind]; const lh = this.lastHit.get(b); if (lh != null && s - lh < 20 && kind !== 'heavy' && kind !== 'smash') f *= 0.75; this.lastHit.set(b, s);
          stop = Math.max(stop, f); this.vics.add(b); this.shakeA = Math.max(this.shakeA, SHAKE[kind] || 0.4);
          if (['heavy', 'smash', 'boom', 'launcher'].includes(kind)) this.stage.punch = Math.max(this.stage.punch, kind === 'launcher' ? 0.5 : 0.9);
          const c = this.combo[a]; c.n = w.p[b].combo > 1 ? w.p[b].combo : 1; c.until = this.sec + 1.1; c.by = b;
          this.number(x, v[5] / 1000 + 0.5, dmg, kind); sfx.hit(kind, pan(v[4]));
          break;
        }
        case 'BLOCK': add('block', X(v[4]) + (off(v[0]) + off(v[1])) / 2, v[5] / 1000, { a: v[0], dir: Math.sign(w.p[v[1]].x - w.p[v[0]].x) || 1 }); stop = Math.max(stop, 42); this.vics.add(v[1]); this.shakeA = Math.max(this.shakeA, 0.25); sfx.block(pan(v[4])); break;
        case 'THROW': add('ring', X(v[3]), v[4] / 1000, { a: v[0], n: 1 }); stop = Math.max(stop, 85); this.number(X(v[3]), v[4] / 1000 + 0.6, v[2], 'throw'); this.shakeA = Math.max(this.shakeA, 0.6); sfx.play('catch', pan(v[3])); break;
        case 'COUNTER': add('shield', X(w.p[v[0]].x) + w.p[v[0]].face * 0.5, w.p[v[0]].y / 1000 + 0.95, { a: v[0] }); stop = Math.max(stop, 130); this.word(v[0], '反击！'); sfx.play('counter'); break;
        case 'BREAK': add('shield', X(v[1]), v[2] / 1000 + 0.9); stop = Math.max(stop, 110); this.word(v[0], '破防'); sfx.play('break'); break;
        case 'KO': add('ko', X(v[1]), v[2] / 1000 + 0.9, { a: v[3] }); stop = Math.max(stop, 260); this.shakeA = 1.8; this.stage.punch = 1.2; sfx.play('ko'); break;
        case 'DOWN': add('land', X(v[1]), v[2] / 1000, { n: 5 }); sfx.play('thud', pan(v[1])); break;
        case 'SLAMLAND': add('land', X(v[1]), v[2] / 1000, { k: 'slam', n: 9 }); this.shakeA = Math.max(this.shakeA, 0.7); sfx.play('slam', pan(v[1])); break;
        case 'LAND': add('land', X(v[1]), v[2] / 1000, { n: 3 }); break;
        case 'JUMP': add('land', X(v[1]), v[2] / 1000, { n: 3 }); sfx.play('jump', pan(v[1])); break;
        case 'JUMP2': add('jump2', X(v[1]), v[2] / 1000, { a: v[0] }); sfx.play('jump', pan(v[1])); break;
        case 'DASH': sfx.play('dash', pan(w.p[v[0]].x)); break;
        case 'BLINK': add('smoke', X(v[1]), v[2] / 1000, { a: v[0], k: 'ink' }); if (v[1] !== v[3]) add('smoke', X(v[3]), v[4] / 1000, { a: v[0], k: 'ink' }); sfx.play('blink', pan(v[3])); break;
        case 'BURST': add('smoke', X(v[1]), v[2] / 1000, { a: v[0] }); add('ring', X(v[3]), v[4] / 1000 + 0.9, { a: v[0] }); this.word(v[0], '替身'); sfx.play('blink', pan(v[3])); break;
        case 'WAVE': add('ring', X(v[1]), v[2] / 1000, { a: v[0], n: 0.8 }); sfx.play('wave', pan(v[1])); break;
        case 'WAVEEND': add('ring', X(v[1]), v[2] / 1000, { a: v[0], n: 0.9 }); break;
        case 'CLASH': add('ring', X((v[0] + v[2]) / 2), v[1] / 1000, { n: 2.2 }); stop = Math.max(stop, 70); sfx.play('counter'); break;
        case 'REFLECT': add('shield', X(v[1]), v[2] / 1000); sfx.block(0); break;
        case 'STRIKE': add('strike', X(v[1]), v[2] / 1000, { a: v[0], n: v[3] }); break;
        case 'CHAIN': sfx.play('chain', pan(v[1])); break;
        case 'CATCH': add('ring', X(v[2]), v[3] / 1000 + 1, { a: v[0] }); sfx.play('catch', pan(v[2])); break;
        case 'BOOM': add('boom', X(v[1]), v[2] / 1000, { a: v[0] }); this.shakeA = Math.max(this.shakeA, 1.4); sfx.play('boom', pan(v[1])); break;
        case 'BEAM': this.shakeA = Math.max(this.shakeA, 1); sfx.play('beam'); break;
        case 'SUPER': if (!quiet) { stop = Math.max(stop, 430); this.close = { who: v[0], w: 7.4, until: this.sec + 0.5 }; this.cutin(v[0], w.p[v[0]].skill); } sfx.play('super'); break;
        case 'SAY': if (e.text) this.say(v[0], e.text, v[1] / 30); break;
      }
    }
    if (w.over) stop = Math.max(stop, w.reason === 2 ? 0 : 260);
    stop *= this.stopK;
    if (stop > 0) { this.freeze = stop / 1000; this.fzT = 0; }
    return stop;
  }

  /** 拖到别处：场上的火花、气泡、停顿都清掉 */
  jump(g: number) {
    this.list = []; this.freeze = 0; this.vics.clear(); this.close = null; this.shakeA = 0; this.cur = Math.floor(g) - 1; this.stage.dim = 1;
    this.bubbles.forEach(b => b.el.remove()); this.bubbles = []; if (this.els.float) this.els.float.querySelectorAll('.fg-num,.fg-word').forEach((e: Element) => e.remove());
    this.combo.forEach(c => { c.n = 0; }); const w = this.model.worlds[Math.max(0, Math.min(this.model.worlds.length - 1, Math.ceil(g)))]; this.lagHp = w.p.map(p => p.hp);
    this.cam = { ...this.want(w.p.map((_, i) => this.model.visual(i, g)), g) };
  }

  /** 镜头想去哪：框住所有还站着的人，人少了推近（正片 _want_all 的算法） */
  private want(V: Visual[], g: number): Cam {
    const m = this.model, al = V.filter(v => V.length < 3 || v.act !== 'ko' || v.t < 24), on = al.length ? al : V, xs = on.map(v => v.x), zs = on.map(v => v.z), boss = m.worlds[0].boss >= 0, hr = V.length > 2 ? 0.2 : 0.12, asp = this.stage.W / this.stage.H;
    const span = Math.max(...xs) - Math.min(...xs), pad = 2.1 - 1.1 * Math.min(1, Math.max(0, (span - 8) / 8)), bot = Math.min(...zs) - 0.75, top = Math.max(...zs) + FH + 0.8;
    let W = Math.max(asp < 1.2 ? 6.4 : V.length > 2 ? 9.4 : 8.6, span + 2 * pad); const need = (top - bot) / (1 - hr);
    if (need > W / asp) W = need * asp;
    const [lo, hi, k] = m.wall(g), half = Math.min(m.W / 2000 + 1, k > 0 ? Math.max(hi, -lo) + 1.4 : 99);
    W = Math.min(W, 2 * half + 4);
    const H = W / asp, cx = (Math.max(...xs) + Math.min(...xs)) / 2, x = W / 2 < half ? Math.max(-half + W / 2, Math.min(half - W / 2, cx)) : 0, z = Math.max((bot + top) / 2 + hr * H / 2, H / 2 - 0.95);
    return { x, z, w: W };
  }

  /** 画一帧。g = 正在显示的时刻（步，带小数）；dt 秒（真实时间） */
  render(g: number, dt: number) {
    const m = this.model, S = this.stage;
    m.now = g; this.sec += dt; this.clock += dt * 30;
    const fz = this.freeze > 0; if (fz) this.fzT += dt;
    const V = this.V = m.worlds[0].p.map((_, i) => m.visual(i, g)), N = this.cur + 1;
    if (fz && N) for (const i of this.vics) {                  // 停顿里挨打的人：立刻换成下一步的受击姿势，原地抖
      const st = m.worlds[N].p[i].st, act = ({ 15: 'hit', 16: 'launched', 19: 'guard_hit', 23: 'locked', 13: 'thrown', 20: 'dizzy' } as any)[st];
      const fl = m.fly[i]; if (!act || (fl && g >= fl.s)) continue;
      const v = V[i], k = Math.max(0, 1 - this.fzT / 0.16);
      v.act = act; v.t = 0.4; v.pose = { ...pose(act, 0.4, { dur: m.worlds[N].p[i].len || 14, vx: 0, vz: 0.1, ph: null, prev: null }, 0) };
      v.pose.dx += (Math.floor(this.fzT * 45) % 2 ? 1 : -1) * 0.07 * k; v.pose.flash = this.fzT < 0.045 && act !== 'guard_hit' ? 0.3 : 0;
    }
    const dep = [-0.16, 0.16, -0.06, 0.06, -0.11, 0.11];
    V.forEach((v, i) => {
      const F = S.fighters[i]; if (!F) return;
      F.apply(v.pose, { x: v.x, y: dep[i], z: v.z, face: v.face, vx: v.vx, vz: v.vz, turn: v.turn, surface: v.surface, vis: v.vis });
      v.hand = F.hand;
      const b = S.blobs[i], h = v.z - v.surface, k = Math.max(0.35, 1 - h * 0.22); b.visible = v.vis; b.position.set(v.x, 0.05, v.surface + 0.015); b.scale.set(1.35 * k, 0.95 * k, 1); (b.material as any).uniforms.a.value = Math.max(0.15, 1 - h * 0.25);
      const gh = v.pose.ghost > 0.4 || (v.act === 'dash' && v.t < 4);            // 冲刺、突进的残影
      S.trail[i].forEach((T, j) => {
        const q = gh ? m.visual(i, Math.max(0, g - 1.5 * (j + 1))) : null;
        if (!q || !q.vis) { T.root.visible = false; return; }
        T.apply(q.pose, { x: q.x, y: dep[i] + 0.03, z: q.z, face: q.face, vx: q.vx, vz: q.vz, turn: null, surface: q.surface, vis: true }); (T.mats[0] as any).uniforms.a.value = 0.34 - 0.12 * j;
      });
      const E = S.echo[i];
      if (E) {                                                                  // 几步以前的样子（比赛里是 6 步 = 0.2 秒） = 对手现在看到的
        const over = m.overAt >= 0 && g > m.overAt + 0.98, q = this.echoOn && !over && v.act !== 'ko' && N > this.feel.delay ? m.visual(i, g - this.feel.delay) : null, d = q ? Math.hypot(q.x - v.x, q.z - v.z) : 0, a = Math.max(0, Math.min(1, (d - 0.25) / 0.5));
        if (!q || !q.vis || a <= 0.01) E.root.visible = false;
        else { E.apply(q.pose, { x: q.x, y: 0.22, z: q.z, face: q.face, vx: q.vx, vz: q.vz, turn: null, surface: q.surface, vis: true }); (E.mats[0] as any).uniforms.a.value = 0.5 * a; }
      }
    });
    // 镜头
    let T = this.want(V, g);
    if (this.aside && this.stage.W > 820) { const k = Math.max(1.35, Math.min(1.75, 30 / T.w)); T = { x: T.x - T.w * k * 0.23, z: Math.max(T.z, T.w * k / (this.stage.W / this.stage.H) / 2 - 0.95), w: T.w * k }; } const c = this.cam, over = m.overAt >= 0 && g > m.overAt + 0.98;
    if (over) { const E = m.steps, w = m.worlds[E], after = g - E, win = w.mode === 2 ? V.findIndex((_, i) => w.p[i].team === w.winnerTeam && w.p[i].hp > 0) : w.winner, f = after < 30 ? m.fly.findIndex(q => q && q.s >= E - 1) : win; if (f >= 0) { const v = V[f]; const wd = after < 30 ? 7.2 : 6.6; T = { x: v.x - (after < 30 || this.o.focus == null ? 0 : wd * 0.24), z: v.z + 1.35, w: wd }; } }
    else if (this.close && this.sec < this.close.until) { const v = V[this.close.who]; T = { x: v.x + v.face * 0.8, z: v.z + 1.35, w: this.close.w }; }
    const fast = this.close && this.sec < this.close.until + 0.35, r = (k: number) => 1 - Math.exp(-k * dt);
    c.x += (T.x - c.x) * r(fast ? 14 : over ? 3.5 : 6); c.z += (T.z - c.z) * r(fast ? 14 : over ? 3.5 : 7); c.w += (T.w - c.w) * r(fast ? 13 : T.w > c.w ? 8 : over ? 3 : 1.7);
    this.shakeA *= Math.exp(-dt * 9); S.punch *= Math.exp(-dt * 11);
    const sh = this.shakeA * c.w * 0.0085, q = this.sec * 60;
    S.dim += ((this.close && this.sec < this.close.until ? 0.42 : 1) - S.dim) * r(16);
    S.wall = m.wall(g);
    this.list = this.list.filter(e => this.clock - e.born < 30);
    S.place(c, [0, 0]);
    this.fx.draw(m, V, this.list, this.clock);
    S.draw(c, this.sec, [Math.sin(q * 1.9) * sh, Math.cos(q * 2.3) * sh]);
    this.hudTick(g, dt);
  }

  // ---------------------------------------------------------------- 信息栏（画法照正片：白底卡片、血条、三格能量、中间的钟）
  private hudBuild(w0: World) {
    const boss = w0.boss >= 0 && w0.n > 2, side = (i: number) => boss ? (i === w0.boss ? 1 : 0) : i < w0.n / 2 ? 0 : 1;
    const card = (i: number) => { const f = this.infos[i]; return `<div class="fg-card" data-i="${i}" style="--c:${f.color}">${f.avatar ? `<img src="${f.avatar}" alt="">` : '<i class="fg-noav"></i>'}<div class="fg-cb"><div class="fg-nm"><b>${f.name}</b><em>${SKILL_CN[w0.p[i].skill]}</em>${f.tag ? `<small>${f.tag}</small>` : ''}</div><div class="fg-hp"><u></u><s></s><span></span></div><div class="fg-en"><i></i><i></i><i></i><q></q></div></div></div>`; };
    const L: number[] = [], R: number[] = []; w0.p.forEach((_, i) => (side(i) ? R : L).push(i));
    this.hud.classList.toggle('many', w0.n > 2);
    this.hud.innerHTML = `<div class="fg-top"><div class="fg-side">${L.map(card).join('')}</div><div class="fg-clock"><b>60</b></div><div class="fg-side r">${R.map(card).join('')}</div></div><div class="fg-float"></div><div class="fg-cut"></div><div class="fg-big"></div>`;
    const q = (s: string) => this.hud.querySelector(s) as HTMLElement;
    this.els = { clock: q('.fg-clock'), float: q('.fg-float'), cut: q('.fg-cut'), big: q('.fg-big'), cards: w0.p.map((_, i) => { const c = q(`.fg-card[data-i="${i}"]`); return { c, hp: c.querySelector('s') as HTMLElement, lag: c.querySelector('u') as HTMLElement, num: c.querySelector('.fg-hp span') as HTMLElement, en: [...c.querySelectorAll('.fg-en i')] as HTMLElement[], gd: c.querySelector('q') as HTMLElement }; }) };
    this.tags = this.infos.map((f, i) => { const t = document.createElement('div'); t.className = 'fg-tag' + (f.human ? ' me' : ''); t.style.setProperty('--c', f.color); t.innerHTML = `<span class="cb"></span><b>${f.human ? '你' : f.name}</b>`; t.dataset.i = String(i); this.els.float.append(t); return t; });
  }
  private hudTick(g: number, dt: number) {
    const m = this.model, N = m.worlds.length - 1, w = m.worlds[Math.max(0, Math.min(N, Math.ceil(g)))], left = Math.max(0, Math.ceil((1800 - Math.min(g, N)) / 30));
    const ck = this.els.clock; if (ck.firstChild.textContent !== String(left)) ck.firstChild.textContent = String(left); ck.classList.toggle('shrink', g > 600);
    w.p.forEach((p, i) => {
      const E = this.els.cards[i]; this.lagHp[i] = p.hp > this.lagHp[i] ? p.hp : this.freeze > 0 ? this.lagHp[i] : this.lagHp[i] + (p.hp - this.lagHp[i]) * (1 - Math.exp(-dt * 3.2));
      E.hp.style.transform = `scaleX(${Math.max(0, p.hp / p.maxhp)})`; E.lag.style.transform = `scaleX(${Math.max(0, this.lagHp[i] / p.maxhp)})`; E.num.textContent = String(Math.max(0, p.hp)); E.c.classList.toggle('low', p.hp > 0 && p.hp < p.maxhp * 0.25); E.c.classList.toggle('out', p.hp <= 0);
      E.en.forEach((b: HTMLElement, k: number) => { const f = Math.max(0, Math.min(1, p.en / 1000 - k)); b.style.setProperty('--f', String(f)); b.classList.toggle('full', f >= 1); }); E.c.classList.toggle('max', p.en >= 3000);
      E.gd.style.transform = `scaleX(${p.gd / 1000})`; E.gd.classList.toggle('on', p.gd < 990);
      const t = this.tags[i], v = this.V[i]; if (!v) return;
      const [x, y] = this.stage.project(v.x, v.z + (v.act === 'ko' || v.act === 'down' ? 0.9 : 2.15) * (i === w.boss ? 1.12 : 1)); t.style.transform = `translate(${x}cqw,${y * this.stage.H / this.stage.W}cqw) translate(-50%,-100%)`; t.style.opacity = v.vis && !(w.n > 2 && p.hp <= 0) ? '1' : '0';
      const c = this.combo[i], cb = t.firstElementChild as HTMLElement, on = c && c.n > 1 && this.sec < c.until; cb.textContent = on ? `${c.n} 连击` : '';
    });
    for (const b of [...this.bubbles]) { if (this.sec > b.until) { b.el.remove(); this.bubbles.splice(this.bubbles.indexOf(b), 1); continue; } const v = this.V[b.who]; if (v) { const [x, y] = this.stage.project(v.x, v.z + 2.75); b.el.style.transform = `translate(${Math.max(12, Math.min(88, x))}cqw,${y * this.stage.H / this.stage.W}cqw) translate(-50%,-100%)`; } }
  }
  private pop(cls: string, x: number, z: number, text: string, ms: number, c = '') { const e = document.createElement('div'); e.className = cls; const [px, py] = this.stage.project(x, z); e.style.left = px + '%'; e.style.top = py + '%'; if (c) e.style.setProperty('--c', c); e.textContent = text; this.els.float?.append(e); setTimeout(() => e.remove(), ms); }
  private number(x: number, z: number, n: number, kind: string) { this.pop('fg-num' + (['heavy', 'smash', 'throw', 'boom', 'launcher', 'wave'].includes(kind) ? ' big' : ''), x + (Math.random() - 0.5) * 0.4, z, String(n), 700); }
  word(i: number, text: string) { const v = this.V[i]; if (v) this.pop('fg-word', v.x, v.z + 2.3, text, 1000, this.infos[i].color); }
  say(i: number, text: string, s = 2) { const e = document.createElement('div'); e.className = 'fg-say'; e.style.setProperty('--c', this.infos[i].color); e.textContent = text; this.els.float?.append(e); this.bubbles.filter(b => b.who === i).forEach(b => { b.until = 0; }); this.bubbles.push({ el: e, who: i, until: this.sec + s }); }
  private cutin(i: number, sk: number) { const e = this.els.cut; e.style.setProperty('--c', this.infos[i].color); e.innerHTML = `<span>${this.infos[i].human ? '你' : this.infos[i].name}</span><b>${SKILL_CN[sk]} · 大招</b>`; e.classList.remove('on'); void e.offsetWidth; e.classList.add('on'); }
  big(text: string, sub = '', cls = '') { const e = this.els.big; if (!e) return; e.className = 'fg-big ' + cls; e.innerHTML = text ? `<b>${text}</b>${sub ? `<span>${sub}</span>` : ''}` : ''; void e.offsetWidth; if (text) e.classList.add('on'); }
  dispose() { this.ro.disconnect(); this.stage.dispose(); this.hud.remove(); this.canvas.remove(); }
}
