// 一局的画面状态：裁判每走一步喂进来一次（push），随时按"第几步 + 小数"取出每个人现在该是什么样（visual）。
// 动作名、帧号、三段时长的换算照正片 src/engine_replay.py：画面第 k 帧 = 第 k 步执行的那一帧，摆在这一步走完的位置，
// 所以出拳的最远点正好落在裁判的判定帧上。实时对局不能偷看下一步：动作立刻换，位置在这一步的 33 毫秒里从上一处走到这一处。
import { MV, ST_MV, type World, type Ev, type PState } from './engine';
import { pose, WIN_BY_SKILL, type Pose, type T3 } from './moves';

export interface FS { x: number; z: number; vx: number; vz: number; face: number; act: string; t: number; dur: number; ph: T3 | null; prev: string | null; prevT: number; turn: number; st: number; off: number; raw: PState }
export interface Visual { x: number; z: number; face: number; act: string; t: number; ph: T3 | null; vis: boolean; pose: Pose; vx: number; vz: number; turn: number | null; surface: number; raw: PState; hand: { near: any; far: any } | null }
export interface ObjV { kind: number; owner: number; x: number; z: number; vx: number; age: number; arg: number; x1?: number }

const ACT: Record<number, string> = {
  1: 'guard', 2: 'l1', 3: 'l2', 4: 'l3', 5: 'heavy', 6: 'launcher', 7: 'air_kick', 8: 'air_heavy', 9: 'slam', 10: 'land', 11: 'throw', 12: 'throwing', 13: 'thrown', 14: 'dash', 15: 'hit',
  17: 'down', 18: 'getup', 19: 'guard_hit', 20: 'dizzy', 23: 'locked', 24: 'pulled', 25: 'counter_strike', 26: 'sub_in', 28: 'jumpsq',
};
/** 这些状态"按下那一步就执行第 1 帧"，裁判给的下一步状态已经是第 2 帧，画面补回第 1 帧 */
const NOW = new Set([1, 2, 3, 4, 5, 6, 7, 8, 9, 11, 14, 21, 22, 26, 28]);
function skillAct(st: number, sk: number, sub: number): string {
  if (st === 21) return sk === 0 ? (sub === 0 ? 'tele_out' : 'tele_in') : ['', 'ki', 'counter_stance', 'rush', 'chain_throw', 'mine_place'][sk];
  if (sub === 0) return 'super_charge';
  return ['xblink', 'super_fire', 'counter_stance', sub === 3 ? 'xrush' : 'rush', sub === 3 ? 'xchain' : 'chain_throw', 'mine_slam'][sk];
}
const SEP = 0.85, NOSEP = new Set([12, 13, 27]);

export class Model {
  W: number; H: number;
  /** worlds[k] = 第 k 步开始时的局面；frames[k] = 第 k 步的画面。回放、拖动、"它眼里的你"都从这里取 */
  worlds: World[] = []; frames: FS[][] = []; events: Ev[][] = [];
  private j2: number[]; private bl: number[];
  now = 0;
  overAt = -1;
  fly: ({ s: number; z0: number; vx: number; vz: number } | null)[];
  constructor(w0: World, readonly plats: [number, number, number][]) {
    this.W = w0.W; this.H = w0.H;
    this.worlds.push(w0);
    this.j2 = w0.p.map(() => -99); this.bl = w0.p.map(() => -99); this.fly = w0.p.map(() => null);
  }
  X = (x: number) => x / 1000 - this.W / 2000;
  surface(x: number, z: number) {
    let b = 0;
    for (const [a, c, p] of this.plats) if (x >= a - 0.1 && x <= c + 0.1 && p <= z + 0.05 && p > b) b = p;
    return b;
  }
  get steps() { return this.frames.length; }

  push(w: World, ev: Ev[]) {
    const s = this.frames.length, A = this.worlds[s], last = this.frames[s - 1], row: FS[] = [];
    for (const e of ev) { if (e.k === 'JUMP2') this.j2[e.v[0]] = s; if (e.k === 'BLINK') this.bl[e.v[0]] = s; }
    for (let i = 0; i < w.n; i++) {
      const nx = w.p[i];
      let c = A.p[i];
      if (NOW.has(nx.st) && nx.f === 2 && (c.st !== nx.st || c.f !== 1)) c = { ...c, st: nx.st, f: 1, len: nx.len, sub: 0, hit: 0, aux: nx.aux, face: nx.face };
      const air = nx.plat === -2, st = c.st;
      let act: string, t = c.f - 1, ph: T3 | null = null;
      if (st === 0) {
        act = air ? (nx.vy > 0 ? 'jump' : 'fall') : Math.abs(nx.vx) <= 20 ? 'idle' : nx.vx * c.face > 0 ? 'run' : 'backstep';
        if (air && s - this.j2[i] <= 11) { act = 'jump2'; t = Math.max(0, s - this.j2[i] - 1); }
      } else if (st === 16) act = nx.vy > 0 ? 'launched' : 'knock';
      else if (st === 21 || st === 22) {
        act = skillAct(st, c.skill, c.sub);
        ph = MV[(st === 21 ? 9 : 15) + c.skill];
        if (act === 'tele_out' && c.f > 4) act = 'hidden';
        if (act === 'tele_in') t = Math.max(0, s - this.bl[i] - 1);
      } else if (st === 27) act = 'ko';
      else { act = ACT[st] || 'idle'; if (ST_MV[st] != null) ph = MV[ST_MV[st]]; }
      const f: FS = { x: this.X(nx.x), z: nx.y / 1000, vx: nx.vx / 1000, vz: nx.vy / 1000, face: c.face, act, t, dur: c.len > 0 ? c.len : 0, ph, prev: null, prevT: 0, turn: 9, st, off: 0, raw: nx };
      const L = last?.[i];
      if (L) {
        const walk = st === 0 && !air;                          // 站 / 走在裁判那里是同一个状态，换着走时动作各自从头数
        if (L.act === act && (walk || t >= L.t)) { f.prev = L.prev; f.prevT = L.prevT; if (walk) f.t = L.t + 1; }
        else { f.prev = L.act; f.prevT = L.t; if (walk) f.t = 0; }
        f.turn = L.face !== f.face ? 0 : L.turn + 1;
      }
      row.push(f);
    }
    // 贴身时画面上各让一点（大头小人比裁判里的身体宽），平滑过去，不改判定
    for (let i = 0; i < w.n; i++) for (let j = i + 1; j < w.n; j++) {
      const a = row[i], b = row[j];
      if (NOSEP.has(a.st) || NOSEP.has(b.st) || a.act === 'hidden' || b.act === 'hidden' || Math.abs(a.z - b.z) > 1.2) continue;
      const dx = b.x - a.x;
      if (Math.abs(dx) >= SEP) continue;
      const sg = Math.abs(dx) > 1e-3 ? Math.sign(dx) : a.face, p = (SEP - Math.abs(dx)) / 2;
      a.off -= sg * p; b.off += sg * p;
    }
    if (last) row.forEach((f, i) => { f.off = last[i].off + (f.off - last[i].off) * 0.45; });
    for (const e of ev) if (e.k === 'KO') {
      const i = e.v[0], k = e.v[3], d = k >= 0 ? Math.sign(w.p[i].x - w.p[k].x) || -w.p[i].face : -w.p[i].face;
      this.fly[i] = { s, z0: row[i].z, vx: 0.11 * d, vz: 0.2 };
    }
    if (w.over && this.overAt < 0) this.overAt = s;
    this.frames.push(row); this.worlds.push(w); this.events.push(ev);
  }

  /** 第 i 个人在时刻 g（步）的样子。g 可以超过最后一步：终局之后倒下、获胜动作接着演 */
  visual(i: number, g: number): Visual {
    const N = this.frames.length;
    if (!N) {
      const p = this.worlds[0].p[i], x = this.X(p.x), z = p.y / 1000;
      return { x, z, face: p.face, act: 'idle', t: 0, ph: null, vis: true, pose: pose('idle', Math.abs(g), { dur: 0, vx: 0, vz: 0, ph: null, prev: null }, 0), vx: 0, vz: 0, turn: null, surface: this.surface(x, z), raw: p, hand: null };
    }
    const gc = Math.max(0, Math.min(N - 0.0001, g)), k = Math.floor(gc), fr = gc - k, b = this.frames[k][i], a = this.frames[k - 1]?.[i], after = g - N;
    const w0 = this.worlds[0].p[i], ax = a ? a.x + a.off : this.X(w0.x), az = a ? a.z : w0.y / 1000, bx = b.x + b.off;
    const u = Math.abs(bx - ax) > 1.4 || Math.abs(b.z - az) > 1.6 ? 1 : fr;          // 瞬移不插值
    let x = ax + (bx - ax) * u, z = az + (b.z - az) * u, act = b.act, t = b.t + fr, prev = b.prev, prevT = b.prevT, vx = b.vx, vz = b.vz;
    const fl = this.fly[i];
    if (fl && g >= fl.s) {                         // 倒下：被打飞、落地弹一下、躺平
      const f0 = this.frames[fl.s][i], q = g - fl.s, G = 0.022, X0 = f0.x + f0.off, lim = this.W / 2000 - 0.5, xe = X0 + fl.vx * 24;
      const sf = this.surface(Math.max(-lim, Math.min(lim, xe)), fl.z0 + 0.05), T = (fl.vz + Math.sqrt(fl.vz * fl.vz + 2 * G * Math.max(0, fl.z0 - sf + 0.001))) / G;
      x = Math.max(-lim, Math.min(lim, X0 + fl.vx * Math.min(q, T) + (q > T ? fl.vx * 0.4 * Math.min(8, q - T) : 0)));
      z = q < T ? fl.z0 + fl.vz * q - G / 2 * q * q : sf;
      prev = null; vx = vz = 0;
      if (q < T) { act = 'ko_air'; t = q; } else { act = q - T < 7 ? 'down' : 'ko'; t = q - T; }
    } else if (this.overAt >= 0 && after > 0) {
      const w = this.worlds[N], win = w.mode === 2 ? w.p[i].team === w.winnerTeam : i === w.winner, sf = this.surface(x, z);
      vx = vz = 0;
      z = Math.max(sf, z - 0.011 * after * after - 0.05 * after);
      if (z > sf + 0.02) { act = 'fall'; t = after; }
      else if (win && after > 34) { act = WIN_BY_SKILL[w.p[i].skill]; t = after - 34; prev = null; }
      else if (!win && w.reason === 2 && after > 20 && w.winner >= 0) { act = 'kneel'; t = after - 20; prev = null; }
      else { act = 'idle'; t = after; prev = b.act === 'idle' ? null : b.act; prevT = b.t; }
    }
    const p = pose(act, t, { dur: b.dur, vx, vz, ph: b.ph, prev }, prevT);
    return { x, z, face: b.face, act, t, ph: b.ph, vis: act !== 'hidden', pose: p, vx, vz, turn: b.turn < 4 && !fl ? (b.turn + fr) / 4 : null, surface: this.surface(x, z + 0.05), raw: b.raw, hand: null };
  }

  objectsNow(): ObjV[] {
    const N = this.frames.length, g = Math.max(0, Math.min(N - 0.0001, this.now)), k = Math.floor(g), fr = g - k;
    if (!N || (this.overAt >= 0 && this.now > N + 10)) return [];
    const A = this.worlds[k], B = this.worlds[k + 1];
    return B.o.map(o => {
      const r: ObjV = { kind: o.kind, owner: o.owner, x: this.X(o.x), z: o.y / 1000, vx: o.vx, age: o.age + fr, arg: o.arg };
      if (o.kind === 1) r.x -= o.vx / 1000 * (1 - fr);
      else if (o.kind === 4) {
        const p = A.o.find(q => q.kind === 4 && q.owner === o.owner);
        if (p) { r.x = this.X(p.x) + (r.x - this.X(p.x)) * fr; r.z = p.y / 1000 + (r.z - p.y / 1000) * fr; }
      } else if (o.kind === 2) r.x1 = this.X(o.arg);
      return r;
    });
  }
  /** 结界：左墙、右墙（米）、显示强度 */
  wall(g: number): [number, number, number] {
    const N = this.worlds.length - 1, k = Math.max(0, Math.min(N, Math.floor(g))), w = this.worlds[k], w2 = this.worlds[Math.min(N, k + 1)], fr = Math.min(1, Math.max(0, g - k));
    return [this.X(w.lo + (w2.lo - w.lo) * fr), this.X(w.hi + (w2.hi - w.hi) * fr), Math.max(0, Math.min(1, (g - 555) / 45))];
  }
}
