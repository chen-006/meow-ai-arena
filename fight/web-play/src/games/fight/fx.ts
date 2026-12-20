// 打击特效：照正片 src/fx13.py 的词汇（尖星、细环、火花线、碎方块、刀光弧、六角盾、光束、锁链、地雷、地裂、烟），每种形状一次绘制（实例化）。
// 每帧清空、按"事件 + 年龄（30 帧 / 秒的帧数）"重新摆，所以暂停、慢放、倒着拖都对得上。
import * as THREE from 'three';
import { linHex } from './stage';
import type { Visual, Model } from './model';

type C3 = [number, number, number];
const mix = (a: C3, b: C3, w: number): C3 => [a[0] + (b[0] - a[0]) * w, a[1] + (b[1] - a[1]) * w, a[2] + (b[2] - a[2]) * w];
const WHITE: C3 = [1, 1, 1], HOT = linHex('#FFE9A0'), SHIELD = linHex('#9FE6FF'), DUST = linHex('#EADFC6'), PI = Math.PI;
const eo = (u: number) => 1 - (1 - Math.max(0, Math.min(1, u))) ** 3;
function vivid(c: C3): C3 {
  const l = c[0] * .2126 + c[1] * .7152 + c[2] * .0722, v = c.map(x => Math.max(0, l + (x - l) * 1.7)), m = Math.max(1e-4, ...v);
  return v.map(x => x / m) as C3;
}
function rng(seed: number) {
  let s = (seed * 2654435761) >>> 0;
  const f = () => { s = (s + 0x6d2b79f5) | 0; let t = Math.imul(s ^ (s >>> 15), 1 | s); t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t; return ((t ^ (t >>> 14)) >>> 0) / 4294967296; };
  return { f, u: (a: number, b: number) => a + (b - a) * f() };
}

type Shape = { v: number[][]; f: number[][]; a: number[] };
const ringShape = (ri: number, n: number, fn: (c: number, s: number, r: number) => number[], ao: number, ai: number): Shape => {
  const v: number[][] = [], f: number[][] = [], a: number[] = [];
  for (let k = 0; k < n; k++) {
    const t = 2 * PI * k / n, j = (k + 1) % n;
    v.push(fn(Math.cos(t), Math.sin(t), 1), fn(Math.cos(t), Math.sin(t), ri)); a.push(ao, ai); f.push([2 * k, 2 * j, 2 * j + 1, 2 * k + 1]);
  }
  return { v, f, a };
};
const disc = (): Shape => {
  const v = [[0, 0, 0]], f: number[][] = [], a = [1];
  for (let k = 0; k < 28; k++) { const t = 2 * PI * k / 28; v.push([Math.cos(t), 0, Math.sin(t)]); a.push(0); f.push([0, 1 + k, 1 + (k + 1) % 28]); }
  return { v, f, a };
};
const SHAPES: Record<string, () => Shape> = {
  star: () => {
    const r = rng(10), v = [[0, 0, 0]], f: number[][] = [], a = [1];
    for (let k = 0; k < 20; k++) { const t = PI * k / 10, q = k % 2 ? 0.28 : r.u(0.75, 1); v.push([q * Math.cos(t), 0, q * Math.sin(t)]); a.push(k % 2 ? 1 : 0.95); f.push([0, 1 + k, 1 + (k + 1) % 20]); }
    return { v, f, a };
  },
  ring: () => ringShape(0.82, 40, (c, s, r) => [r * c, 0, r * s], 0.2, 1),
  ringt: () => ringShape(0.93, 48, (c, s, r) => [r * c, 0, r * s], 0.4, 1),
  ringf: () => ringShape(0.8, 40, (c, s, r) => [r * c, r * s, 0], 1, 0.2),
  ringx: () => ringShape(0.86, 28, (c, s, r) => [0, r * c, r * s], 1, 0.3),
  disc,
  streak: () => ({ v: [[0, 0, 0], [0.25, 0, 0.5], [1, 0, 0], [0.25, 0, -0.5]], f: [[0, 1, 2, 3]], a: [0, 1, 0.9, 1] }),
  arc: () => {
    const v: number[][] = [], f: number[][] = [], a: number[] = [];
    for (let k = 0; k <= 30; k++) {
      const u = k / 30, t = -200 * PI / 180 * u, i = 1 - 0.28 * (1 - u) ** 0.8, al = (1 - u) ** 1.4;
      v.push([Math.cos(t), 0, Math.sin(t)], [i * Math.cos(t), 0, i * Math.sin(t)]); a.push(al, al * 0.4);
      if (k < 30) f.push([2 * k, 2 * k + 2, 2 * k + 3, 2 * k + 1]);
    }
    return { v, f, a };
  },
  hex: () => {
    const s = ringShape(0.83, 6, (c, q, r) => [1.08 * r * (c * 0.866 - q * 0.5), -0.001, 1.08 * r * (c * 0.5 + q * 0.866)], 1, 1), b = s.v.length;
    s.v.push([0, 0, 0]); s.a.push(0.22);
    for (let k = 0; k < 6; k++) { const t = PI / 6 + PI / 3 * k; s.v.push([Math.cos(t), 0, Math.sin(t)]); s.a.push(0.5); }
    for (let k = 0; k < 6; k++) s.f.push([b, b + 1 + k, b + 1 + (k + 1) % 6]);
    return s;
  },
  cube: () => ({ v: [[-.5, -.5, -.5], [.5, -.5, -.5], [.5, .5, -.5], [-.5, .5, -.5], [-.5, -.5, .5], [.5, -.5, .5], [.5, .5, .5], [-.5, .5, .5]],
    f: [[0, 1, 5, 4], [1, 2, 6, 5], [2, 3, 7, 6], [3, 0, 4, 7], [4, 5, 6, 7], [3, 2, 1, 0]], a: [1, 1, 1, 1, 1, 1, 1, 1] }),
  orb: () => {
    const p = new THREE.IcosahedronGeometry(1, 2).getAttribute('position'), v: number[][] = [], f: number[][] = [];
    for (let i = 0; i < p.count; i++) { v.push([p.getX(i), p.getY(i), p.getZ(i)]); if (i % 3 === 2) f.push([i - 2, i - 1, i]); }
    return { v, f, a: v.map(() => 1) };
  },
  cyl: () => {
    const v: number[][] = [], f: number[][] = [];
    for (const x of [0, 1]) for (let k = 0; k < 20; k++) v.push([x, Math.cos(2 * PI * k / 20), Math.sin(2 * PI * k / 20)]);
    for (let k = 0; k < 20; k++) f.push([k, (k + 1) % 20, 20 + (k + 1) % 20, 20 + k]);
    return { v, f, a: v.map(() => 1) };
  },
  smoke: () => { const s = disc(); s.a = s.a.map(() => 1); return s; },
};
const COUNT: Record<string, number> = { star: 40, ring: 40, ringt: 40, ringf: 24, ringx: 24, disc: 90, streak: 160, arc: 12, hex: 16, cube: 420, orb: 60, cyl: 16, smoke: 120 };
const _m = new THREE.Matrix4(), _e = new THREE.Euler(0, 0, 0, 'ZYX'), _q = new THREE.Quaternion(), _p = new THREE.Vector3(), _s = new THREE.Vector3();

class Pool {
  me: THREE.InstancedMesh; col: THREE.InstancedBufferAttribute; n = 0;
  constructor(name: string, depthU: any) {
    const s = SHAPES[name](), g = new THREE.BufferGeometry(), ix: number[] = [];
    for (const f of s.f) for (let k = 1; k + 1 < f.length; k++) ix.push(f[0], f[k], f[k + 1]);
    g.setAttribute('position', new THREE.Float32BufferAttribute(s.v.flat(), 3));
    g.setAttribute('va', new THREE.Float32BufferAttribute(s.a, 1));
    g.setIndex(ix);
    const N = COUNT[name], solid = name === 'cube', smoke = name === 'smoke';
    this.col = new THREE.InstancedBufferAttribute(new Float32Array(N * 4), 4);
    g.setAttribute('ic', this.col);
    const body = smoke ? 'float a = vC.a * pow(max(0., 1. - length(vL.xz)), .7) * 1.6; gl_FragColor = vec4(vC.rgb * k * (.8 + .25 * vL.z), min(a, 1.));'
      : solid ? 'float sh = vL.z > .49 ? 1. : vL.y < -.49 ? .75 : .55; gl_FragColor = vec4(vC.rgb * k * sh, vC.a);' : 'gl_FragColor = vec4(vC.rgb * k, vC.a);';
    const m = new THREE.ShaderMaterial({ uniforms: { ...depthU, k: { value: smoke ? 0.9 : 2.2 } }, transparent: true, depthWrite: false, depthTest: false, side: THREE.DoubleSide,
      vertexShader: 'attribute float va; attribute vec4 ic; varying vec4 vC; varying vec3 vL; void main(){ vC = vec4(ic.rgb, ic.a * va); vL = position; gl_Position = projectionMatrix * viewMatrix * modelMatrix * instanceMatrix * vec4(position, 1.); }',
      fragmentShader: `uniform sampler2D tDepth; uniform vec2 uRes; uniform float k; varying vec4 vC; varying vec3 vL; void main(){ if (texture2D(tDepth, gl_FragCoord.xy / uRes).r < gl_FragCoord.z) discard; ${body} }` });
    this.me = new THREE.InstancedMesh(g, m, N);
    this.me.frustumCulled = false; this.me.count = 0; this.me.renderOrder = smoke ? 1 : solid ? 2 : 4;
  }
}

export interface Fx { t: string; s: number; born: number; x: number; z: number; a?: number; k?: string; dir?: number; n?: number }
/** 命中的分量 → 火花大小 */
export const SIZE: Record<string, number> = { light: 0.42, kick: 0.5, heavy: 0.72, launcher: 0.62, smash: 0.72, throw: 0.5, wave: 0.6, boom: 0.8, super: 0.6, beam: 0.36 };
const BIG = new Set(['heavy', 'launcher', 'smash', 'throw', 'boom', 'wave']);

export class FxLayer {
  private P: Record<string, Pool> = {};
  cols: C3[] = [];
  constructor(scene: THREE.Scene, depthU: any) { for (const k in SHAPES) { this.P[k] = new Pool(k, depthU); scene.add(this.P[k].me); } }
  put(sh: string, x: number, y: number, z: number, ry: number, sx: number, c: C3, a: number, o: { sz?: number; sy?: number; rot?: number[] } = {}) {
    const p = this.P[sh];
    if (p.n >= COUNT[sh] || a <= 0.003) return;
    const r = o.rot;
    _e.set(r ? r[0] : 0, r ? r[1] : ry, r ? r[2] : 0); _q.setFromEuler(_e);
    p.me.setMatrixAt(p.n, _m.compose(_p.set(x, y, z), _q, _s.set(sx, o.sy ?? sx, o.sz ?? sx)));
    p.col.setXYZW(p.n, c[0], c[1], c[2], Math.min(1, a));
    p.n++;
  }
  puffs(x: number, z: number, n: number, size: number, age: number, life: number, seed: number, spread = 0.6, rise = 0.25, col = DUST, al = 0.55) {
    if (age >= life) return;
    const r = rng(seed), u = age / life;
    for (let k = 0; k < n; k++) {
      const dx = r.u(-1, 1), s = size * r.u(0.7, 1.2);
      this.put('smoke', x + dx * spread * (0.25 + 0.75 * eo(u)), r.u(-0.5, 0.1), z + s * 0.45 + r.u(0, rise) * eo(u), 0, s * (0.6 + 0.8 * u), col, al * (1 - u) ** 1.3);
    }
  }

  draw(m: Model, V: Visual[], list: Fx[], f: number) {
    for (const k in this.P) this.P[k].n = 0;
    for (const e of list) { const age = f - e.born; if (age >= 0) this.event(e, age, m); }
    V.forEach((v, i) => { if (v.vis) { this.slash(v, i); this.glow(v, i, f); this.dizzy(v, f); } });
    this.objects(m, V, f);
    for (const k in this.P) { const p = this.P[k]; p.me.count = p.n; p.me.instanceMatrix.needsUpdate = true; p.col.needsUpdate = true; }
  }

  private event(e: Fx, age: number, m: Model) {
    const r = rng(e.s * 7 + 1), ac = e.a != null && e.a >= 0 ? this.cols[e.a] : WHITE, y = -0.55, x = e.x, z = e.z, put = this.put.bind(this);
    switch (e.t) {
      case 'hit': {
        const kd = e.k || 'light', S = SIZE[kd] ?? 0.42, big = BIG.has(kd), vc = vivid(ac);
        const up = ({ launcher: 0.9, smash: -0.7, throw: 0.3 } as any)[kd] ?? r.u(-0.15, 0.25), dg = Math.atan2(up, e.dir || 1);
        if (age < 2.4 && kd !== 'throw') {
          const k = age < 1 ? 1 : 0.5, s = S * (big ? 1.35 : 1.05);
          put('star', x, y, z, -dg, s * 1.35, mix(vc, HOT, 0.25), 0.9 * k, { sz: s * 0.5 });
          put('star', x, y - 0.02, z, -dg + 0.2, s * 0.6, WHITE, 0.9 * k, { sz: s * 0.24 });
          put('disc', x, y - 0.03, z, 0, s * 0.3, mix(HOT, vc, 0.4), 0.8 * k);
          put('disc', x, 0.5, z, 0, S * 1.4, vc, 0.3 * k);
        }
        const L = big ? 7 : 5;
        if (age < L) {
          const u = age / L;
          put('ringt', x, y - 0.03, z, 0, S * (0.28 + (big ? 0.95 : 0.75) * eo(u)), mix(vc, WHITE, 0.15), 0.95 * (1 - u) ** 1.3);
          if (big) put('ringt', x, y - 0.04, z, 0, S * (0.2 + 1.4 * eo(u * 0.85)), vc, 0.5 * (1 - u) ** 1.2);
        }
        if (age < 7) {
          const u = age / 7, n = big ? 11 : 6;
          for (let k = 0; k < n; k++) {
            const an = dg + r.u(-0.85, 0.85) * (k % 3 ? 1 : 0.4), d = S * (0.3 + (big ? 2.5 : 1.8) * eo(u)) * r.u(0.8, 1.15), ln = S * ((big ? 1.4 : 1) * (1 - u) ** 1.3 + 0.08) * r.u(0.7, 1.2);
            put('streak', x + Math.cos(an) * d, y - 0.01, z + Math.sin(an) * d, -an, ln, mix(vc, HOT, k % 2 ? 0.35 : 0.1), 0.95 * (1 - u), { sz: 0.055 * S });
          }
        }
        if (age < 16) {
          const n = big ? 12 : 5;
          for (let k = 0; k < n; k++) {
            const an = dg + r.u(-1.1, 1.1), sp = r.u(0.08, 0.2) * S * 1.5;
            put('cube', x + Math.cos(an) * sp * age, y + r.u(-0.3, 0.3), z + (Math.sin(an) * sp + 0.05) * age - 0.006 * age * age, 0, r.u(0.05, 0.09) * S * 1.3 * (1 - age / 18), [vc, HOT, vc][k % 3], 1, { rot: [age * 0.4 + k, age * 0.3, k] });
          }
        }
        if (big && age < 22) {
          const sf = m.surface(x, z - 0.6);
          if (z - 1.1 - sf < 0.7) {
            if (age < 12) { const u = age / 12; put('ringf', x, 0, sf + 0.04, 0, 0.3 + 1.9 * eo(u), mix(vc, WHITE, 0.2), 0.5 * (1 - u) ** 1.8, { rot: [0, 0, 0] }); }
            this.puffs(x, sf, 6, 0.34, age, 22, e.s * 3 + 1, 1.1, 0.32, DUST, 0.4);
          }
        }
        break;
      }
      case 'block': {
        const sg = -(e.dir || 1);
        if (age < 2) { put('star', x, -0.66, z, r.u(0, 3), 0.32, WHITE, age < 1 ? 1 : 0.5, { sz: 0.44 }); put('disc', x, -0.6, z, 0, 0.45, mix(SHIELD, WHITE, 0.5), 0.7); }
        if (age < 8) { const u = age / 8, s = 0.55 * (0.9 + 0.2 * eo(u)); put('hex', x, -0.6, z, 0, s * 0.4, mix(SHIELD, WHITE, age < 2 ? 0.6 : 0.1), 0.8 * (1 - u) ** 1.6, { sz: s * 1.05 }); }
        if (age < 12) for (let k = 0; k < 9; k++) {
          const an = sg > 0 ? r.u(-0.25, 1.1) : PI - r.u(-0.25, 1.1), sp = r.u(0.09, 0.17), vz = Math.sin(an) * sp - 0.014 * age;
          put('streak', x + Math.cos(an) * sp * age, -0.65, z + Math.sin(an) * sp * age - 0.007 * age * age, -Math.atan2(vz, Math.cos(an) * sp) + PI, 0.16 * (1 - age / 12) + 0.04, mix(WHITE, k % 2 ? SHIELD : HOT, 0.35), 1 - age / 12, { sz: 0.03 });
        }
        break;
      }
      case 'ko':
        if (age < 12) { const u = age / 12; put('ringt', x, -0.7, z, 0, 0.4 + 2.4 * eo(u), mix(vivid(ac), WHITE, 0.2), 0.9 * (1 - u)); put('ringt', x, -0.72, z, 0, 0.3 + 1.5 * eo(u), mix(vivid(ac), HOT, 0.4), 0.6 * (1 - u)); }
        break;
      case 'ring':
        if (age < 10) { const u = age / 10; put('ring', x, -0.7, z, 0, 0.35 + (e.n || 1.2) * eo(u), mix(ac, WHITE, 0.45), 0.9 * (1 - u)); put('star', x, -0.72, z, 0.4, 0.45 * (1 - u), WHITE, 1 - u); }
        break;
      case 'shield':
        if (age < 12) {
          const u = age / 12;
          put('hex', x, -0.6, z, 0, 0.45 + 0.3 * u, SHIELD, 0.9 * (1 - u), { sz: 1 + 0.4 * u });
          for (let q = 0; q < 8; q++) { const an = q * 0.785 + 0.2, d = 0.3 + eo(u); put('cube', x + Math.cos(an) * d, -0.6, z + Math.sin(an) * d, 0, 0.09 * (1 - u), SHIELD, 1, { rot: [age * 0.3, q, 0] }); }
        }
        break;
      case 'land': {
        const slam = e.k === 'slam';
        this.puffs(x, z, e.n || 4, slam ? 0.5 : 0.28, age, slam ? 22 : 14, e.s * 9 + 2, slam ? 1.5 : 0.6, 0.2, DUST, 0.45);
        if (slam && age < 12) put('ringf', x, 0, z + 0.04, 0, 0.4 + 2.4 * eo(age / 12), mix(WHITE, DUST, 0.4), 0.7 * (1 - age / 12), { rot: [0, 0, 0] });
        break;
      }
      case 'jump2': if (age < 10) { const u = age / 10; put('ringf', x, 0, z, 0, 0.25 + 0.8 * eo(u), mix(WHITE, ac, 0.3), 0.8 * (1 - u), { rot: [0, 0, 0] }); } break;
      case 'smoke':
        this.puffs(x, z + 0.5, 9, 0.5, age, 20, e.s * 5 + 3, 0.7, 1.2, e.k === 'ink' ? [0.35, 0.33, 0.42] : DUST, 0.75);
        if (age < 8) for (let k = 0; k < 8; k++) { const u = age / 8, an = k * PI / 4, d = 0.9 * eo(u); put('streak', x + Math.cos(an) * d, -0.4, z + 0.9 + Math.sin(an) * d, -an, 0.5 * (1 - u), mix(ac, WHITE, 0.4), 1 - u, { sz: 0.05 }); }
        break;
      case 'strike':
        if (age < 7) {
          const u = age / 7, an = r.u(-0.9, 0.9) + ((e.n || 0) % 2 ? 0 : PI / 2), L = 2.8 * (0.5 + 0.5 * eo(u * 2)), px = x - Math.cos(an) * L / 2, pz = z - Math.sin(an) * L / 2;
          put('streak', px, -0.7, pz, -an, L, mix(ac, WHITE, 0.45), 1 - u, { sz: 0.14 * (1 - u) + 0.02 });
          put('streak', px, -0.69, pz, -an, L, WHITE, 1 - u, { sz: 0.045 });
        }
        break;
      case 'boom': {
        if (age < 14) {
          const u = age / 14;
          put('orb', x, -0.1, z + 0.5 + 0.4 * u, 0, 0.3 + 1.1 * eo(u), mix(HOT, linHex('#FF7A3A'), u), 0.85 * (1 - u));
          put('orb', x, -0.12, z + 0.5, 0, 0.2 + 0.5 * eo(u), WHITE, 1 - u);
          put('ring', x, -0.7, z + 0.5, 0, 0.4 + 2.6 * eo(u), mix(HOT, ac, 0.3), 0.8 * (1 - u));
          put('ringf', x, 0, z + 0.05, 0, 0.5 + 2.6 * eo(u), mix(WHITE, DUST, 0.4), 0.7 * (1 - u), { rot: [0, 0, 0] });
        }
        if (age < 20) for (let q = 0; q < 12; q++) {
          const an = r.u(0.2, PI - 0.2), sp = r.u(0.08, 0.2);
          put('cube', x + Math.cos(an) * sp * age, r.u(-0.5, 0.4), z + 0.3 + Math.sin(an) * sp * age - 0.008 * age * age, 0, r.u(0.06, 0.12) * (1 - age / 22), [linHex('#5A4A44'), HOT, ac][q % 3], 1, { rot: [age * 0.3, q, 0] });
        }
        this.puffs(x, z, 8, 0.55, age, 26, e.s * 7 + 5, 1.4, 1.1, linHex('#B8AFA2'), 0.55);
        break;
      }
    }
  }

  // 动作: [圆心前, 圆心上, 半径, 起角, 终角, 是否直线拳风]
  private static ARC: Record<string, [number, number, number, number, number, boolean]> = {
    l1: [0.55, 1, 0, 0, 0, true], l2: [0.55, 0.98, 0, 0, 0, true], heavy: [0.6, 0.95, 0, 0, 0, true], counter_strike: [0.6, 1, 0, 0, 0, true],
    l3: [0.15, 0.7, 0.95, -70, 55, false], launcher: [0.35, 0.8, 1.05, -95, 100, false], air_kick: [0.2, 0.5, 0.95, -60, 40, false], air_heavy: [0.25, 0.75, 1.05, 120, -60, false],
    rush: [0.4, 0.95, 1.3, 40, -25, false], xblink: [0.3, 0.9, 1.2, -60, 80, false], xrush: [0.3, 0.9, 1.3, 70, -60, false],
  };
  private slash(v: Visual, i: number) {
    const A = FxLayer.ARC[v.act];
    if (!A) return;
    const [cf, cu, r, a0, a1, punch] = A;
    let [s, a] = v.ph || [4, 2, 0], t = v.t;
    if (v.act === 'xblink' || v.act === 'xrush') { s = 0.6; a = 1; t = t % (v.act === 'xblink' ? 4 : 5); }
    const ctr = v.act === 'counter_strike', t0 = ctr ? 0.5 : s - 0.6, t1 = ctr ? 6 : s + Math.min(a, 6) + 3;
    if (t < t0 || t > t1) return;
    const u = (t - t0) / (t1 - t0), F = v.face, big = ['heavy', 'rush', 'counter_strike', 'launcher'].includes(v.act), c = mix(WHITE, this.cols[i], 0.4);
    if (punch) {
      const x = v.x + F * (cf + 0.3 * eo(u)), z = v.z + cu, ln = (big ? 1.4 : 1) * (1 - u) + 0.2;
      for (let k = 0; k < (big ? 2 : 1); k++) this.put('streak', x - F * ln * (k ? 0.6 : 0.4), -0.75, z + k * 0.2, F > 0 ? 0 : PI, ln * (k ? 0.6 : 1), c, (1 - u) * (k ? 0.55 : 1), { sz: k ? 0.035 : big ? 0.1 : 0.08 });
      if (big && u < 0.5) this.put('ring', x + F * 0.2, -0.76, z, 0, 0.2 + 0.5 * u, c, 0.8 * (1 - 2 * u), { sz: 0.35 + 0.9 * u });
      return;
    }
    const hd = a0 + (a1 - a0) * eo(u * 1.6), H = F > 0 ? hd : 180 - hd, ccw = (a1 > a0) === (F > 0);
    this.put('arc', v.x + F * cf, -0.7, v.z + cu, -H * PI / 180, r, c, 0.75 * (1 - u) ** 0.9, { sz: ccw ? r : -r });
  }
  private glow(v: Visual, i: number, f: number) {
    const g = v.pose.glow;
    if (g <= 0.01 || !v.hand) return;
    const c = this.cols[i], h = v.hand, x = (h.near.x + h.far.x) / 2, y = (h.near.y + h.far.y) / 2, z = (h.near.z + h.far.z) / 2, fl = 0.85 + 0.15 * Math.sin(f * 1.7);
    this.put('orb', x, y - 0.25, z, 0, 0.1 * g * fl, WHITE, 1);
    this.put('disc', x, y - 0.3, z, 0, 0.4 * g * fl, mix(c, HOT, 0.4), 0.7 * g);
    if (v.act === 'super_charge') {
      const r = rng(i + 5);
      this.put('disc', v.x, 0.6, v.z + 0.9, 0, 1.6, mix(c, HOT, 0.3), 0.35, { sz: 2 });
      for (let k = 0; k < 16; k++) { const ph = (f * 0.06 + r.f()) % 1; this.put('cube', v.x + r.u(-0.8, 0.8), r.u(-0.6, 0.4), v.z + ph * 2.2, 0, 0.08 * (1 - ph), mix(c, HOT, 0.5), 1, { rot: [f * 0.2 + k, k, 0] }); }
      for (let k = 0; k < 2; k++) { const ph = (f / 14 + k * 0.5) % 1; this.put('ringf', v.x, 0, v.z + 0.03, 0, 0.4 + 1.1 * ph, mix(c, HOT, 0.4), (1 - ph) * 0.8, { rot: [0, 0, 0] }); }
    }
  }
  private dizzy(v: Visual, f: number) {
    if (v.act !== 'dizzy') return;
    for (let q = 0; q < 3; q++) { const a = f * 0.22 + q * 2.094; this.put('star', v.x + 0.45 * Math.cos(a), -0.3 + 0.3 * Math.sin(a), v.z + 2 + 0.12 * Math.sin(a), f * 0.2, 0.14, linHex('#FFE070'), 1); }
  }
  private objects(m: Model, V: Visual[], f: number) {
    const put = this.put.bind(this);
    for (const o of m.objectsNow()) {
      const c = this.cols[o.owner] || WHITE, x = o.x, z = o.z;
      if (o.kind === 1) {                                     // 气功波
        const d = o.vx > 0 ? 1 : -1, fl = 0.9 + 0.1 * Math.sin(f * 2.3);
        put('orb', x, -0.05, z, 0, 0.2 * fl, WHITE, 1); put('orb', x, -0.02, z, 0, 0.33 * fl, mix(c, HOT, 0.35), 0.7); put('disc', x, -0.4, z, 0, 0.9 * fl, mix(c, HOT, 0.3), 0.7);
        for (let q = 0; q < 7; q++) { const u = (q + 1) / 8; put('disc', x - d * u * 1.8, -0.38, z, 0, 0.46 * (1 - u) + 0.06, mix(c, HOT, 0.2), 0.5 * (1 - u)); }
        for (let q = 0; q < 5; q++) { const a = f * 0.5 + q * 1.256; put('cube', x + 0.4 * Math.cos(a) - d * 0.12 * q, -0.1, z + 0.4 * Math.sin(a), 0, 0.07, mix(c, HOT, 0.5), 1, { rot: [f * 0.3, q, f * 0.2] }); }
      } else if (o.kind === 2) {                              // 光束
        const x1 = o.x1!, d = x1 < x ? -1 : 1, L = Math.abs(x1 - x), w = Math.min(1, (o.age + 1) / 2) * (1 + 0.08 * Math.sin(f * 2.7) + 0.05 * Math.sin(f * 5.1));
        for (const [r, cc, al] of [[0.15, WHITE, 1], [0.28, mix(HOT, WHITE, 0.3), 0.7], [0.48, mix(c, HOT, 0.35), 0.35], [0.74, c, 0.16]] as [number, C3, number][]) put('cyl', x, 0, z, 0, L, cc, al, { sz: r * w, sy: r * w, rot: [0, 0, d < 0 ? PI : 0] });
        for (let k = 0; k < 5; k++) { const ph = (f * 0.07 + k / 5) % 1, q = 0.7 * w * (1 - 0.3 * ph); put('ringx', x + d * L * ph, 0, z, 0, 1, mix(c, HOT, 0.5), 0.6 * (1 - ph), { sz: q, sy: q }); }
        put('star', x, -0.95, z, f * 0.3, 0.5 * w + 0.15, mix(HOT, WHITE, 0.4), 0.85); put('star', x1, -0.95, z, -f * 0.3, 1.4 * w, HOT, 1); put('disc', x1, -0.9, z, 0, 2.4 * w, mix(c, HOT, 0.4), 0.8);
      } else if (o.kind === 3) {                              // 地雷
        const bl = o.arg === 1 && Math.floor(f / 6) % 2 === 0, lc = o.arg === 1 ? linHex('#FF4A3A') : mix(c, WHITE, 0.4);
        put('orb', x, -0.1, z + 0.06, 0, 0.2, mix(linHex('#3A3440'), c, 0.25), 1, { sz: 0.09 }); put('cube', x, -0.1, z + 0.14, 0, 0.08, c, 1, { rot: [0, 0, 0.785] });
        put('orb', x, -0.2, z + 0.17, 0, bl ? 0.07 : 0.05, lc, 1); if (bl) put('disc', x, -0.25, z + 0.17, 0, 0.4, lc, 0.7);
      } else if (o.kind === 4) {                              // 锁链：从手到链头
        const h = V[o.owner]?.hand?.near;
        if (!h) continue;
        const x0 = h.x, z0 = h.z, L = Math.hypot(x - x0, z - z0), n = Math.max(2, Math.min(70, Math.round(L / 0.16))), sag = o.arg === 1 ? 0 : 0.03 * L, met = mix(linHex('#9AA4B4'), c, 0.25);
        for (let q = 0; q <= n; q++) { const u = q / n; put('cube', x0 + (x - x0) * u, -0.05, z0 + (z - z0) * u - sag * 4 * u * (1 - u), 0, 0.12, met, 1, { sz: 0.055, sy: 0.055, rot: [q % 2 ? 0.785 : 0, -Math.atan2(z - z0, x - x0), 0] }); }
        put('star', x, -0.3, z, f * 0.5, 0.26, mix(c, WHITE, 0.4), 0.9); put('disc', x, -0.25, z, 0, 0.5, c, 0.5);
      } else if (o.kind === 5) {                              // 地裂
        const r = rng(o.owner * 31 + Math.round(x * 7)), u = Math.min(1, o.age / 8), hh = 1.7 * Math.sin(Math.min(1, o.age / 3) * PI / 2) * (1 - Math.max(0, (o.age - 4) / 4));
        for (let q = 0; q < 8; q++) put('cube', x + r.u(-0.55, 0.55), r.u(-0.5, 0.4), z + hh * r.u(0.3, 1), 0, r.u(0.16, 0.3), [linHex('#8A6A50'), linHex('#B08460'), mix(c, HOT, 0.5)][q % 3], 1, { rot: [q, o.age * 0.2, q * 0.7] });
        put('disc', x, -0.3, z + 0.5, 0, 1.1 * (1 - u) + 0.2, mix(c, HOT, 0.6), 0.6 * (1 - u), { sz: 1.7 * (1 - u) + 0.2 });
      }
    }
  }
}
