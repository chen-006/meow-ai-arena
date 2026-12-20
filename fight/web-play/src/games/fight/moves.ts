// 招式动画：(动作名, 动作进行到第几步, 上下文) → 姿势。正片渲染器 src/moves.py 的移植，姿势表原样（poses.json，scripts/ep15-stage/dump_poses.py 导出）。
// 姿势字段（角度一律用度；"前" = 角色朝向，"近" = 靠镜头那一侧）见 moves.py 开头。
import D from './poses.json';

export type T3 = [number, number, number];
export interface Pose {
  yaw: number; lean: number; spin: number; dx: number; dz: number; sx: number; sz: number; bend: number; tw: number; broll: number; bdz: number;
  head: T3; an: T3; af: T3; ln: T3; lf: T3; face: string; flash: number; glow: number; plant: boolean; clamp: boolean; hb: number; hs: number; ghost: number;
  reach?: [string, number, number];
}
export interface Ctx { dur: number; vx: number; vz: number; ph: T3 | null; prev: string | null }

const BASE = (D as any).base as Pose;
const NUM = Object.keys(BASE).filter(k => typeof (BASE as any)[k] === 'number');
const TUP = ['head', 'an', 'af', 'ln', 'lf'];
const P = (b: Partial<Pose> | null, o: Partial<Pose> = {}): Pose => ({ ...BASE, ...(b || {}), ...o });
const K: Record<string, Pose> = Object.fromEntries(Object.entries((D as any).poses).map(([k, v]) => [k, P(v as any)]));
interface Strike { B: Pose; A1: Pose; A2: Pose; H: Pose; H2: Pose; F: Pose; reach: [string, number] | null; smear: number; ghost: number }
export const ENG: Record<string, Strike> = Object.fromEntries(Object.entries((D as any).eng).map(([k, s]: any) => [k, {
  B: P(s.B), A1: P(s.A1), A2: P(s.A2), H: P(s.H), H2: P(s.H2), F: P(s.F), reach: s.reach, smear: s.smear, ghost: s.ghost }]));
const { GUARD, CROUCH, LAND, RISE, FALLP, HITP, LIE, ST2, COUNTER_ST, CTR_HIT, SLASH_A, SLASH_B, CHARGE, HIT_L, HIT_H } = K;

export function lerp(a: Pose, b: Pose, w: number): Pose {
  const out: any = { ...(w >= 0.5 ? b : a) };
  for (const k of NUM) out[k] = (a as any)[k] + ((b as any)[k] - (a as any)[k]) * w;
  for (const k of TUP) { const x = (a as any)[k], y = (b as any)[k]; out[k] = [x[0] + (y[0] - x[0]) * w, x[1] + (y[1] - x[1]) * w, x[2] + (y[2] - x[2]) * w]; }
  delete out.reach;
  return out;
}
function ease(m: string, u: number) {
  u = Math.max(0, Math.min(1, u));
  return m === 'io' ? u * u * (3 - 2 * u) : m === 'out' ? 1 - (1 - u) ** 3 : m === 'in' ? u * u : m === 'snap' ? (u > 0 ? 1 : 0) : u;
}
type Key = [number, Pose, string];
function keyed(k: Key[], t: number): Pose {
  if (t <= k[0][0]) return k[0][1];
  for (let i = 1; i < k.length; i++) if (t <= k[i][0]) return lerp(k[i - 1][1], k[i][1], ease(k[i][2], (t - k[i - 1][0]) / Math.max(1e-6, k[i][0] - k[i - 1][0])));
  return k[k.length - 1][1];
}
const air = (c: Ctx) => (c.vz > 0.02 ? RISE : FALLP);
function breath(p: Pose, t: number, amp = 1): Pose {
  const s = Math.sin(2 * Math.PI * t / 34);
  return { ...p, bdz: p.bdz - 0.18 * amp * (0.5 + 0.5 * s), an: [p.an[0] + 4 * amp * s, p.an[1], p.an[2]], hb: p.hb + 0.05 * amp * s };
}

/** 每招六个姿势：架势 → 收势 → 蓄满 → 爆发（正好落在引擎的第一个判定帧）→ 保持 → 收势 → 架势 */
function strike(t: number, ph: T3, S: Strike): Pose {
  const s = Math.max(1, ph[0] | 0), a = Math.max(1, Math.min(ph[1] | 0, 14)), r = Math.max(1, ph[2] | 0);
  let p: Pose, wr = 0, ghost = 0;
  if (t < s) {
    const g = Math.max(0.6, s * 0.4);
    if (s <= 1) p = lerp(S.B, S.A2, ease('out', t));
    else if (t < g) p = lerp(S.B, S.A1, ease('out', t / g));
    else p = lerp(S.A1, S.A2, ease('io', (t - g) / Math.max(0.4, s - 1 - g)));
  } else if (t < s + a) {
    const v = t - s, H = S.H;
    const Hs = P(H, { sx: H.sx * (1 + S.smear), sz: H.sz * (1 - S.smear * 0.5), lean: H.lean + 4, dx: H.dx + 0.04 });
    p = v < 1 ? lerp(Hs, H, ease('out', v)) : lerp(H, S.H2, ease('io', (v - 1) / Math.max(1, a - 1)));
    wr = 1; ghost = v < 2 ? S.ghost : 0;
  } else {
    const w = (t - s - a) / r;
    if (w < 0.3) { const u = ease('out', w / 0.3); p = lerp(S.H2, S.F, u); wr = 1 - u; } else p = lerp(S.F, S.B, ease('io', (w - 0.3) / 0.7));
  }
  p = { ...p, ghost };
  if (S.reach && wr > 0.01) p.reach = [S.reach[0], S.reach[1], wr];
  return p;
}
const GUARD3 = P(GUARD, { sz: 0.95, sx: 1.03, bend: 4, an: [116, -36, 0.95], af: [128, -30, 0.95], ln: [34, 5, 1], lf: [-32, 5, 1] });
const FEET = { ln: [6, 3, 1] as T3, lf: [-6, 3, 1] as T3 };

function react(act: string, t: number, c: Ctx): Pose {
  const dur = c.dur || 10;
  switch (act) {
    case 'run': {
      const ph = 2 * Math.PI * t / 14, s = Math.sin(ph), b = Math.abs(s);
      return P(null, { yaw: 24, lean: 20, bend: 10, ln: [52 * s, 5, 1], lf: [-52 * s, 5, 1], an: [30 - 70 * s, 16, 1], af: [30 + 70 * s, 12, 1], dz: 0.07 * b, head: [-6, 0, 0],
        sz: 0.96 + 0.06 * b, sx: 1.03 - 0.03 * b, hb: 0.5, tw: -14 * s, face: 'open' });
    }
    case 'backstep': return { ...react('run', t * 0.8, c), lean: -8, bend: -2, an: [70, 14, 1], af: [56, 4, 1] };
    case 'guard': return breath(GUARD3, t, 0.3);
    case 'guard_hit': return keyed([[0, P(GUARD3, { lean: -14, bend: -10, sx: 0.94, sz: 1, hb: 0.5, dx: -0.06, face: 'tight' }), 'snap'], [2, P(GUARD3, { lean: -10, sz: 0.92, sx: 1.06 }), 'out'], [Math.max(3, dur), GUARD3, 'io']], t);
    case 'hit':
      if (dur >= 18) return keyed([[0, P(HIT_H, { flash: 0.7, sx: 0.86, sz: 1.12 }), 'snap'], [1.5, P(HIT_H, { flash: 0 }), 'out'],
        [dur * 0.45, P(HIT_H, { lean: -20, bend: -14, spin: 8, sz: 0.92, sx: 1.05, ln: [40, 8, 1], lf: [-40, 8, 1] }), 'io'], [dur * 0.8, P(ST2, { face: 'tight', sz: 0.94, lean: -4 }), 'io'], [dur, P(ST2, { face: 'tight' }), 'io']], t);
      return keyed([[0, P(HIT_L, { flash: 0.55, sx: 0.9, sz: 1.08 }), 'snap'], [1.2, P(HIT_L, { flash: 0 }), 'out'], [Math.max(3, dur * 0.5), P(HITP, { lean: -12, spin: 4, sz: 0.96 }), 'io'], [Math.max(5, dur), P(ST2, { face: 'tight' }), 'io']], t);
    case 'locked': return { ...((t | 0) % 8 < 4 ? HIT_H : HIT_L), dx: 0.03 * Math.sin(t * 3.1), flash: (t | 0) % 4 === 0 ? 0.35 : 0 };
    case 'pulled': return P(HITP, { plant: false, lean: 18, bend: 10, spin: -6, an: [-60, 40, 1], af: [-50, 40, 1], ln: [-30, 8, 1], lf: [-50, 8, 1], hb: 0.9, face: 'tight', sx: 1.08 });
    case 'dizzy': {
      const w = Math.sin(t * 0.35);
      return P(ST2, { yaw: 40, lean: -6 + 8 * w, broll: 14 * w, head: [28, 0, 16 * w], an: [-10, 34, 1], af: [-6, 30, 1], face: 'tight', bend: 18, sz: 0.92 + 0.03 * Math.sin(t * 0.7), ln: [20, 8, 1], lf: [-14, 8, 1] });
    }
    case 'jumpsq': return lerp(ST2, P(CROUCH, { sz: 0.76, sx: 1.14, an: [-40, 26, 1], af: [-34, 22, 1], lean: 10, bend: 16, head: [10, 0, 0] }), ease('out', (t + 1) / 3));
    case 'jump': {
      const a = air(c);
      if (t < 1.5) return lerp(P(RISE, { sz: 1.2, sx: 0.86, ln: [-10, 6, 1], lf: [-30, 6, 1] }), a, t / 1.5 * 0.3);
      return lerp(P(RISE, { sz: 1.12, sx: 0.92 }), a, ease('io', (t - 1.5) / 5));
    }
    case 'jump2': {
      const tuck = P(RISE, { ln: [96, 6, 1], lf: [84, 6, 1], an: [100, 26, 1], af: [94, 26, 1], sz: 0.88, sx: 1.04, head: [16, 0, 0] });
      const p = t < 1 ? lerp(P(RISE, { sz: 1.15, sx: 0.9 }), tuck, Math.max(0, t)) : t > 8 ? lerp(tuck, air(c), ease('io', (t - 8) / 4)) : tuck;
      return { ...p, spin: -360 * ease('out', t / 10) };
    }
    case 'fall': return air(c);
    case 'land': {
      if (c.prev === 'slam') {
        const SL = P(LAND, { sz: 0.6, sx: 1.3, bend: 36, lean: 24, an: [16, -12, 1.6], af: [10, -8, 1.6], ln: [74, 6, 1], lf: [-66, 8, 1], face: 'fierce', hb: 1, head: [-12, 0, 0] });
        return keyed([[0, SL, 'snap'], [Math.max(2, dur * 0.55), P(SL, { sz: 0.66, bend: 30 }), 'out'], [Math.max(4, dur), ST2, 'io']], t);
      }
      const hard = dur >= 10;
      return keyed([[0, P(LAND, { sz: hard ? 0.7 : 0.8, sx: hard ? 1.2 : 1.12, face: 'tight' }), 'snap'], [Math.max(1.5, dur * 0.5), P(CROUCH, { sz: 0.9 }), 'out'], [Math.max(3, dur), ST2, 'io']], t);
    }
    case 'dash': {
      const d = P(ST2, { yaw: 20, lean: 32, bend: 12, sx: 1.14, sz: 0.9, an: [-66, 18, 1.15], af: [-56, 8, 1.15], ln: [36, 4, 1], lf: [-52, 4, 1], dz: 0.05, plant: false, hb: 0.9, face: 'fierce', ghost: 1 });
      if (t < 1) return lerp(P(CROUCH, { lean: 22, sz: 0.84 }), d, Math.max(0, t));
      const dd = Math.max(dur, 4);
      if (t > dd - 3) return { ...lerp(d, P(ST2, { lean: -10, bend: -4, ln: [46, 4, 1], lf: [-10, 4, 1], sz: 0.9, sx: 1.06, hb: -0.3 }), ease('io', (t - (dd - 3)) / 3)), ghost: 0 };
      return { ...d, ghost: t < 4 ? 1 : 0 };
    }
    case 'throwing': return keyed([
      [0, P(ST2, { an: [100, -12, 1.45], af: [94, -10, 1.45], lean: 24, bend: 14, ln: [50, 6, 1.1], lf: [-40, 6, 1], sz: 0.9, face: 'fierce' }), 'io'],
      [0.3, P(ST2, { an: [188, 10, 1.25], af: [178, 10, 1.25], lean: -28, bend: -26, tw: 34, sz: 1.14, sx: 0.92, ln: [16, 6, 1], lf: [-30, 6, 1], face: 'fierce', head: [-22, 0, 0], hb: -0.6 }), 'io'],
      [0.5, P(ST2, { an: [52, -10, 1.75], af: [44, -8, 1.75], lean: 32, bend: 28, tw: -40, sz: 0.84, sx: 1.16, ln: [64, 6, 1.15], lf: [-54, 6, 1.06], face: 'fierce', hb: 1, dx: 0.14 }), 'out'],
      [0.72, P(ST2, { an: [46, -10, 1.5], af: [40, -8, 1.5], lean: 26, bend: 24, sz: 0.86, sx: 1.1, ln: [58, 6, 1.1], lf: [-48, 6, 1], face: 'fierce', dx: 0.1 }), 'io'], [1, ST2, 'io']], t / Math.max(1, dur));
    case 'thrown': return P(HIT_H, { plant: false, yaw: 56, spin: 10 + 160 * ease('io', t / Math.max(1, dur)), ln: [30, 8, 1], lf: [-20, 8, 1], an: [140, 42, 1], af: [120, 42, 1], flash: Math.max(0, 0.5 - t / 3) });
    case 'launched': case 'knock': return P(HIT_H, { plant: false, yaw: 46, spin: 30 + 26 * (t + (act === 'launched' ? 0 : 6)), an: [158, 54, 1], af: [132, 46, 1], ln: [44, 12, 1], lf: [-22, 12, 1], hb: -0.6, flash: act === 'launched' ? Math.max(0, 0.55 - t / 3) : 0, sz: 1.02 });
    case 'down':
      if (t < 6) { const w = Math.sin(Math.min(1, t / 6) * Math.PI); return P(LIE, { spin: 90 - 22 * w, sz: 1 - 0.08 * w, sx: 1 + 0.06 * w, dz: 0.12 * w }); }
      return P(LIE, { face: 'tight', an: [150 + 4 * Math.sin(t * 0.3), 52, 1] });
    case 'ko': return P(LIE, { face: 'tight', an: [170, 60, 1], af: [176, 40, 1] });
    case 'ko_air': return P(HIT_H, { plant: false, yaw: 46, spin: 30 + 26 * t, an: [160, 50, 1], af: [140, 46, 1], ln: [40, 10, 1], lf: [10, 10, 1], hb: -0.6, face: 'tight', flash: Math.max(0, 0.7 - t / 4) });
    case 'getup': return keyed([[0, LIE, 'io'], [3, P(LIE, { spin: 70, an: [-40, 30, 1], af: [-30, 30, 1], ln: [70, 8, 1], lf: [60, 8, 1] }), 'io'],
      [6, P(CROUCH, { plant: false, clamp: true, spin: -8, dz: 0.24, ln: [74, 6, 1], lf: [44, 6, 1], sz: 0.9 }), 'out'], [Math.max(8, dur), ST2, 'io']], t);
    case 'sub_in': return keyed([[0, P(CROUCH, { sz: 0.76, sx: 1.14, face: 'tight', an: [-40, 30, 1], af: [-40, 30, 1] }), 'snap'], [3, P(CROUCH, { sz: 0.92 }), 'io'], [6, P(ST2, { face: 'tight' }), 'io']], t);
    case 'tele_out': return keyed([[0, ST2, 'io'], [2, P(CROUCH, { an: [-56, 26, 1], af: [-56, 26, 1], lean: 26, glow: 1, sz: 0.84, face: 'fierce' }), 'io'], [4, P(CROUCH, { glow: 1, sz: 0.55, sx: 0.7 }), 'in']], t);
    case 'tele_in': return keyed([[0, P(ST2, { sz: 1.22, sx: 0.8, glow: 1, an: [-50, 20, 1], af: [-50, 20, 1], face: 'fierce' }), 'snap'], [1.5, P(CROUCH, { glow: 0.4, face: 'fierce' }), 'out'], [5, ST2, 'io']], t);
    case 'hidden': return P(ST2, { sz: 0.01, sx: 0.01 });
    case 'kneel': {
      const KN = P(ST2, { yaw: 46, sz: 0.92, bend: 34, lean: 8, an: [36, 14, 0.92], af: [28, 10, 0.92], ln: [62, 6, 1], lf: [-60, 6, 1], head: [26, 0, 0], face: 'tight', hb: -0.2 });
      const p = keyed([[0, ST2, 'io'], [4, P(ST2, { sz: 0.96, face: 'tight' }), 'io'], [10, KN, 'out']], t);
      if (t <= 10) return p;
      const s = Math.sin((t - 10) * 2 * Math.PI / 14);
      return { ...p, bdz: p.bdz - 0.3 * (0.5 + 0.5 * s), head: [p.head[0] + 4 * s, p.head[1], p.head[2]] };
    }
    default: return win(act, t) || idle(t);
  }
}
function idle(t: number): Pose {
  const b = 0.5 + 0.5 * Math.cos(2 * Math.PI * t / 24), s = Math.sin(2 * Math.PI * t / 48);
  return P(ST2, { sz: 0.96 + 0.035 * b, sx: 1.02 - 0.015 * b, bdz: -0.25 * (1 - b), an: [72 + 6 * b, 16, 1], af: [58 + 5 * b, 6, 1], head: [6 - 3 * b, 0, 0], hb: 0.04 * s, ln: [26 + 4 * (1 - b), 5, 1], lf: [-24 - 4 * (1 - b), 5, 1] });
}
function win(act: string, t: number): Pose | null {
  if (act === 'win_fist') {
    const prep = P(ST2, { yaw: 40, sz: 0.9, sx: 1.06, bend: 12, an: [30, 22, 1], af: [10, 12, 1], face: 'fierce', ln: [30, 5, 1], lf: [-30, 5, 1] });
    const up = P(ST2, { yaw: 58, dz: 0.14, plant: false, sz: 1.08, sx: 0.95, bend: -6, lean: -4, an: [14, 34, 0.95], af: [142, 8, 1.6], head: [-14, 0, 0], face: 'happy', ln: [26, 4, 1], lf: [-14, 4, 1], hb: 0.4 });
    const p = keyed([[0, ST2, 'io'], [4, prep, 'io'], [7, up, 'out'], [12, P(up, { dz: 0, plant: true, sz: 1, sx: 1, af: [138, 8, 1.55] }), 'io']], t);
    return t > 12 ? breath(p, t, 0.8) : p;
  }
  if (act === 'win_bow') {
    const hold = P(ST2, { yaw: 72, bend: 0, lean: 0, an: [76, -30, 0.78], af: [80, -30, 0.78], head: [4, 0, 0], face: 'open', ...FEET }), bow = P(hold, { bend: 13, lean: 4, head: [10, 0, 0], face: 'tight' });
    const p = keyed([[0, ST2, 'io'], [6, hold, 'io'], [12, hold, 'io'], [18, bow, 'io'], [26, bow, 'io'], [34, P(hold, { face: 'happy' }), 'io']], t);
    return t > 34 ? breath(p, t, 0.5) : p;
  }
  if (act === 'win_back') {
    const turn = P(ST2, { yaw: -70, an: [20, 18, 1], af: [14, 14, 1], head: [0, -40, 0], face: 'open', hb: 0.5, ...FEET }), wave = P(turn, { an: [150, 34, 1], head: [-6, -72, 0] });
    const p = keyed([[0, ST2, 'io'], [5, P(ST2, { yaw: 10, sz: 0.95 }), 'io'], [10, turn, 'out'], [16, turn, 'io'], [22, wave, 'io'], [28, P(wave, { an: [140, 40, 1] }), 'io'], [34, P(turn, { an: [16, 16, 1] }), 'io'],
      [44, P(ST2, { yaw: 56, bend: 0, lean: 0, an: [10, 16, 1], af: [12, 14, 1], head: [2, 0, 0], face: 'happy', hb: -0.3, ...FEET }), 'io'], [50, P(ST2, { yaw: 60, bend: 2, lean: 0, an: [8, 14, 1], af: [10, 12, 1], head: [4, 0, 0], face: 'happy', ...FEET }), 'io']], t);
    return t > 50 ? breath(p, t, 0.6) : p;
  }
  if (act === 'win_sheathe') {
    const lift = P(ST2, { yaw: 36, an: [160, -6, 1.3], af: [70, 10, 1], tw: 26, bend: -4, face: 'fierce', ln: [36, 5, 1], lf: [-34, 5, 1] });
    const cut = P(ST2, { yaw: 30, an: [-30, 10, 1.45], af: [30, 18, 1], tw: -34, lean: 14, bend: 16, face: 'fierce', ln: [44, 5, 1], lf: [-42, 5, 1], hb: 0.7 });
    const sh = P(ST2, { yaw: 48, an: [-8, 34, 0.85], af: [6, -24, 0.85], tw: -14, lean: 0, bend: 4, head: [8, 0, 0], face: 'open', ln: [14, 4, 1], lf: [-12, 4, 1] });
    const p = keyed([[0, ST2, 'io'], [4, lift, 'out'], [7, cut, 'out'], [14, cut, 'io'], [20, sh, 'io'], [23, P(sh, { sz: 0.96 }), 'out'], [26, sh, 'io']], t);
    return t > 26 ? breath(p, t, 0.5) : p;
  }
  if (act === 'win_chain') {
    if (t < 4) return lerp(ST2, P(ST2, { yaw: 42, an: [150, 20, 1.1], face: 'fierce' }), ease('io', t / 4));
    if (t < 28) { const ph = (t - 4) * 2 * Math.PI / 8, s = Math.sin(ph); return P(ST2, { yaw: 44, an: [158 + 12 * s, 22 + 26 * Math.cos(ph), 1.15], af: [26, 24, 1], tw: 8 * s, face: 'fierce', hb: 0.5 + 0.2 * s, ln: [28, 5, 1], lf: [-26, 5, 1] }); }
    const p = keyed([[28, P(ST2, { yaw: 44, an: [158, 22, 1.15], af: [26, 24, 1], face: 'fierce' }), 'io'], [32, P(ST2, { yaw: 36, an: [94, -8, 1.45], af: [20, 24, 1], lean: 12, bend: 8, face: 'fierce' }), 'out'],
      [40, P(ST2, { yaw: 58, an: [214, 12, 1.5], af: [26, 30, 0.95], head: [-10, 0, 0], face: 'happy', ...FEET }), 'io']], t);
    return t > 40 ? breath(p, t, 0.7) : p;
  }
  if (act === 'win_cheer') {
    const p = keyed([[0, ST2, 'io'], [4, P(ST2, { yaw: 55, dz: 0.22, plant: false, an: [-138, 14, 1.4], af: [124, 12, 1.3], face: 'happy', sz: 1.1, ln: [34, 4, 1], lf: [-10, 4, 1] }), 'out'],
      [8, P(ST2, { yaw: 58, an: [-142, 12, 1.45], af: [130, 10, 1.35], face: 'happy', sz: 0.94, lean: 0 }), 'in'], [12, P(ST2, { yaw: 58, an: [-140, 12, 1.42], af: [128, 10, 1.32], face: 'happy', lean: -2 }), 'io']], t);
    return t > 12 ? breath(p, t, 1.2) : p;
  }
  return null;
}
export const WIN_BY_SKILL = ['win_back', 'win_bow', 'win_bow', 'win_sheathe', 'win_chain', 'win_cheer'];

function raw(act: string, t: number, c: Ctx): Pose {
  const ph: T3 = c.ph || [4, 2, 8];
  if (ENG[act]) {
    let S = ENG[act];
    if (act === 'air_kick' || act === 'air_heavy' || act === 'slam') S = { ...S, B: air(c) };
    if (act === 'slam' && t >= ph[0]) return { ...lerp(P(S.H, { sz: 1.24, sx: 0.84 }), S.H, ease('out', Math.min(1, (t - ph[0]) / 2))), reach: [S.reach![0], S.reach![1], 1], ghost: 0 };
    return strike(t, ph, S);
  }
  switch (act) {
    case 'counter_stance': { let q = breath(COUNTER_ST, t, 0.3); if (t < 3) q = lerp(ST2, q, ease('out', t / 3)); return { ...q, dx: q.dx + 0.012 * Math.sin(t * 1.7) }; }
    case 'counter_strike': return { ...keyed([[0, P(COUNTER_ST, { dx: -0.25, sz: 0.86, flash: 0.5 }), 'snap'], [2, P(CTR_HIT, { sx: 1.18, sz: 0.9 }), 'out'], [4, CTR_HIT, 'out'], [Math.max(8, c.dur * 0.6), P(CTR_HIT, { lean: 12 }), 'io'], [Math.max(12, c.dur), ST2, 'io']], t), ghost: 0 };
    case 'xblink': { const u = (t % 4) / 4, [A, B] = Math.floor(t / 4) % 2 === 0 ? [SLASH_A, SLASH_B] : [SLASH_B, SLASH_A]; return { ...lerp(A, B, ease('out', u)), ghost: u < 0.5 ? 1 : 0 }; }
    case 'xrush': { const u = (t % 5) / 5; return { ...lerp(ENG.rush.H, SLASH_A, ease('out', u)), ghost: u < 0.4 ? 1 : 0 }; }
    case 'xchain': { const u = (t % 5) / 5; return { ...lerp(Math.floor(t / 5) % 2 === 0 ? ENG.l1.H : ENG.l2.H, ST2, ease('in', u) * 0.6), ghost: 0 }; }
    case 'super_charge': { const p = keyed([[0, ST2, 'io'], [3, P(CHARGE, { sz: 0.84, sx: 1.1 }), 'out'], [6, CHARGE, 'io'], [Math.max(8, ph[0]), P(CHARGE, { sz: 0.94 }), 'io']], t); return { ...p, dx: p.dx + 0.014 * Math.sin(t * 2.9) }; }
    case 'super_fire': {
      const H = P(ENG.ki.H, { an: [90, -10, 1.75], af: [90, -8, 1.75], glow: 1, hb: 0.9 }), q = t - ph[0];
      const p = q >= 0 ? keyed([[0, P(H, { sx: 1.1, sz: 0.92, dx: 0.18 }), 'snap'], [2, H, 'out'], [Math.max(4, ph[1] - 2), P(H, { an: [88, -10, 1.6] }), 'lin'], [ph[1] + 4, ST2, 'io']], q) : CHARGE;
      return { ...p, dx: p.dx - 0.03 * Math.sin(t * 3.7) * (q < ph[1] ? 1 : 0), reach: ['an', 0.55, q >= 0 && q < ph[1] ? 1 : 0] };
    }
  }
  return react(act, t, c);
}
const NO_BLEND = new Set(['hit', 'launched', 'thrown', 'knock', 'guard_hit', 'land', 'sub_in', 'tele_in', 'hidden', 'down', 'ko_air', 'locked', 'counter_strike', 'jumpsq', 'jump']);

/** 前几步和上一个动作交叉过渡；出招、挨打不过渡（第一帧就要对上引擎） */
export function pose(act: string, t: number, c: Ctx, prevT: number): Pose {
  const p = raw(act, t, c), bl = NO_BLEND.has(act) ? 0 : ENG[act] ? 1 : 3;
  if (bl > 0 && c.prev && t < bl && c.prev !== 'hidden') {
    const q = lerp(raw(c.prev, prevT + 1 + t, c), p, ease('io', t / bl));
    if (p.reach) q.reach = p.reach;
    return q;
  }
  return p;
}
