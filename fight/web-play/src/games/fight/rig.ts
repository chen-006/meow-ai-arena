// 体素小人装配（正片渲染器 src/rig.py 的 Fighter.apply 移植）。网格、层级、静止位置由 scripts/ep15-stage/export_stage.py 从渲染器原样导出。
// 坐标与 Blender 一致：x 向右、z 向上、y 朝里（镜头在 -y）。小人局部坐标面朝 -y。
import * as THREE from 'three';
import type { Pose } from './moves';

const D2R = Math.PI / 180, HEAD_CAM = 14, FIST_K = 0.3, LEAN_K = 0.5, HEAD_K = 0.66;
export interface Group { mat: any; pos?: { off: number; n: number }; pos16?: { off: number; n: number }; lo?: number[]; sc?: number[]; idx?: { off: number; n: number }; i16?: number; quad?: number;
  col?: { off: number; n: number }; col8?: { off: number; n: number }; uv?: { off: number; n: number } }
export interface CharData { key: string; color: string; s: number; fighter: boolean; arm_k: number; leg_k: number; leg_h: number; height: number; arm_len: number; hair_swing: number; tail_rest: number; prop_rest: number[]; U: number;
  parts: { name: string; parent: string | null; rot: 'Q' | 'E'; rest: number[]; groups: Group[]; box: number[][] }[] }

const GAMMA = Float32Array.from({ length: 256 }, (_, i) => (i / 255) ** 2.2);
export function geomFrom(buf: ArrayBuffer, g: Group): THREE.BufferGeometry {
  const geo = new THREE.BufferGeometry();
  let pos: Float32Array;
  if (g.pos16) {
    const q = new Uint16Array(buf, g.pos16.off, g.pos16.n); pos = new Float32Array(q.length);
    for (let i = 0; i < q.length; i++) pos[i] = q[i] / 65535 * g.sc![i % 3] + g.lo![i % 3];
  } else pos = new Float32Array(buf, g.pos!.off, g.pos!.n);
  geo.setAttribute('position', new THREE.BufferAttribute(pos, 3));
  if (g.col8) {
    const c = new Uint8Array(buf, g.col8.off, g.col8.n), f = new Float32Array(c.length);
    for (let i = 0; i < c.length; i++) f[i] = i % 4 === 3 ? c[i] / 255 : GAMMA[c[i]];
    geo.setAttribute('color', new THREE.BufferAttribute(f, 4));
  } else if (g.col) geo.setAttribute('color', new THREE.BufferAttribute(new Float32Array(buf, g.col.off, g.col.n), 4));
  if (g.uv) geo.setAttribute('uv', new THREE.BufferAttribute(new Float32Array(buf, g.uv.off, g.uv.n), 2));
  if (g.quad) {
    const n = pos.length / 12, ix = new Uint32Array(n * 6);
    for (let i = 0; i < n; i++) ix.set([i * 4, i * 4 + 1, i * 4 + 2, i * 4, i * 4 + 2, i * 4 + 3], i * 6);
    geo.setIndex(new THREE.BufferAttribute(ix, 1));
  } else geo.setIndex(new THREE.BufferAttribute(g.i16 ? new Uint16Array(buf, g.idx!.off, g.idx!.n) : new Uint32Array(buf, g.idx!.off, g.idx!.n), 1));
  geo.computeVertexNormals();
  geo.computeBoundingSphere();
  return geo;
}

export interface Place { x: number; y: number; z: number; face: number; vx: number; vz: number; turn: number | null; surface: number; vis: boolean }
export interface CharMats { vox(): THREE.Material; outline: THREE.Material; ghost(): THREE.Material }

const DOWN = new THREE.Vector3(0, 0, -1), AY = new THREE.Vector3(0, 1, 0), AZ = new THREE.Vector3(0, 0, 1), AX = new THREE.Vector3(1, 0, 0);
const _m = new THREE.Matrix4(), _m2 = new THREE.Matrix4(), _q = new THREE.Quaternion(), _v = new THREE.Vector3(), _w = new THREE.Matrix4();
const HEAD_KIDS = new Set(['hairback', 'tailL', 'tailR', 'face_open', 'face_tight', 'face_happy', 'face_fierce']);

export class Fighter {
  root = new THREE.Group();
  parts: Record<string, THREE.Group> = {};
  rest: Record<string, THREE.Vector3> = {};
  boxes: Record<string, THREE.Vector3[]> = {};
  mats: THREE.Material[] = [];
  s: number;
  scaleK = 1.12;
  /** 伸手的距离跟着这一局的招式参数走（真人对战出手更远，看 engine.ts 的 Feel） */
  static reachK = 1;
  hand = { near: new THREE.Vector3(), far: new THREE.Vector3() };
  private M = new THREE.Matrix4();
  constructor(readonly d: CharData, buf: ArrayBuffer, m: CharMats, readonly ghost = false) {
    this.s = d.s;
    this.root.matrixAutoUpdate = false;
    const vox = ghost ? m.ghost() : m.vox();
    this.mats.push(vox);
    for (const p of d.parts) {
      if (ghost && p.name.startsWith('face_')) continue;
      const g = new THREE.Group();
      g.name = p.name;
      g.rotation.order = 'ZYX';
      g.position.fromArray(p.rest);
      this.rest[p.name] = g.position.clone();
      const [a, b] = p.box;
      this.boxes[p.name] = [0, 1, 2, 3, 4, 5, 6, 7].map(i => new THREE.Vector3(i & 1 ? b[0] : a[0], i & 2 ? b[1] : a[1], i & 4 ? b[2] : a[2]));
      for (const gr of p.groups) {
        if (ghost && gr.mat.kind === 'outline') continue;
        const me = new THREE.Mesh(geomFrom(buf, gr), gr.mat.kind === 'outline' ? m.outline : vox);
        me.castShadow = !ghost && gr.mat.kind !== 'outline' && !p.name.startsWith('face_');
        me.receiveShadow = !ghost && gr.mat.kind !== 'outline';
        me.frustumCulled = false;
        if (ghost) me.renderOrder = 3;
        g.add(me);
      }
      this.parts[p.name] = g;
      if (p.name.startsWith('fist')) g.visible = false;
      if (p.name === 'head') g.scale.setScalar(HEAD_K);      // 网页里头要收小：原来头宽 1.2 米，比一拳的距离还宽
    }
    for (const p of d.parts) if (this.parts[p.name]) (p.parent ? this.parts[p.parent] : this.root).add(this.parts[p.name]);
    void HEAD_KIDS;
  }

  apply(p: Pose, st: Place) {
    if (!st.vis || p.sz < 0.05) { this.root.visible = false; return; }
    this.root.visible = true;
    const d = this.d, P = this.parts, L = this.rest, U = d.U, face = st.face;
    let phi = face * (90 - p.yaw), side = face;
    if (st.turn != null) { const old = -phi, u = st.turn * st.turn * (3 - 2 * st.turn); phi = old + (phi - old) * u; side = st.turn >= 0.5 ? face : -face; }
    const [na, fa] = side > 0 ? ['armB', 'armA'] : ['armA', 'armB'], [nl, fl] = side > 0 ? ['footB', 'footA'] : ['footA', 'footB'];
    const s = this.s * this.scaleK;
    let drop = 0;
    if (p.plant) drop = d.leg_h * (1 - Math.cos(Math.min(Math.min(Math.abs(p.ln[0]), Math.abs(p.lf[0])) * D2R, 1.4)));
    // 根：先把腰挪到原点，绕画面法线转（spin），再转向（phi）、前倾（lean）
    const cz = 0.42 * d.height * this.scaleK;
    const M = this.M.makeTranslation(st.x + face * p.dx, st.y, st.z + p.dz + cz)
      .multiply(_m.makeRotationAxis(AY, -p.spin * face * D2R)).multiply(_m.makeTranslation(0, 0, -cz))
      .multiply(_m.makeRotationAxis(AZ, phi * D2R)).multiply(_m.makeRotationAxis(AX, p.lean * LEAN_K * D2R));
    const Rq = new THREE.Quaternion().setFromRotationMatrix(M);
    M.multiply(_m.makeScale(s * p.sx, s * p.sx, s * p.sz));
    // ---- 部件
    const body = P.body, tw = p.tw * side, hipZ = -drop * U;
    body.position.copy(L.body); body.position.z += hipZ + p.bdz * U;
    body.rotation.set(p.bend * LEAN_K * D2R, -p.broll * side * D2R, tw * D2R);
    const Binv = Rq.clone().multiply(body.quaternion).invert(), Rinv = Rq.clone().invert();
    if (P.head) P.head.rotation.set(p.head[0] * D2R, p.head[2] * side * D2R, (p.head[1] * side - tw * 0.85 - (d.fighter ? HEAD_CAM : 0) * side) * D2R);
    const limb = (nm: string, q: number[], near: boolean, k: number, inv: THREE.Quaternion) => {
      const st2 = 1 + (q[2] - 1) * k, a = q[0] * D2R, b = q[1] * D2R, out = Math.sin(b);
      _v.set(face * Math.sin(a) * Math.cos(b), -(near ? out : -out), -Math.cos(a) * Math.cos(b)).applyQuaternion(inv).normalize();
      P[nm].quaternion.setFromUnitVectors(DOWN, _v);
      P[nm].scale.set(1, 1, st2);
      return st2;
    };
    for (const [nm, q, near] of [[na, p.an, true], [fa, p.af, false]] as const) this.fist(nm, limb(nm, q, near, d.arm_k, Binv));
    for (const [nm, q, near] of [[nl, p.ln, true], [fl, p.lf, false]] as const) { limb(nm, q, near, d.leg_k, Rinv); P[nm].position.copy(L[nm]); P[nm].position.z += hipZ; }
    const hb = Math.max(-0.9, Math.min(1.1, p.hb + st.vx * face * 2.2 - st.vz * 1.6)), hs = p.hs;
    if (P.hairback) P.hairback.rotation.set(-hb * 0.55 * d.hair_swing, 0, hs * 0.5);
    for (const [nm, sg] of [['tailL', 1], ['tailR', -1]] as const) if (P[nm]) P[nm].rotation.set(-hb * 0.7, sg * (0.04 + Math.max(0, hb) * 0.25), hs * 0.4);
    if (P.prop) P.prop.rotation.set(d.prop_rest[0] - hb * 0.1, d.prop_rest[1] + hs * 0.1, d.prop_rest[2]);
    if (P.tail) P.tail.rotation.set(d.tail_rest - hb * 0.35, 0, 0.075 * Math.sin(st.x * 3) + hs * 0.4);
    if (p.clamp) { const z = this.lowest(M); if (z < st.surface) M.premultiply(_m.makeTranslation(0, 0, st.surface - z)); }
    // 打出去的那只手 / 脚：长度调到尖端正好在判定框最远处（每个角色手脚长短不同，都对得上引擎）
    if (p.reach && p.reach[2] > 0.01) this.reach(p.reach, st, face, { an: na, af: fa, ln: nl, lf: fl });
    if (!this.ghost) {
      const f = p.face === 'fierce' && !P.face_fierce ? 'tight' : p.face;
      for (const nm of ['open', 'tight', 'happy', 'fierce']) if (P['face_' + nm]) P['face_' + nm].visible = nm === f;
      (this.mats[0] as any).userData.u.uFlash.value = p.flash;
    }
    this.root.matrix.copy(M);
    this.root.matrixWorldNeedsUpdate = true;
    const n = (d.arm_len - 0.3) * U;
    this.hand.near.set(0, 0, -n).applyMatrix4(this.chain(na, M)); this.hand.far.set(0, 0, -n).applyMatrix4(this.chain(fa, M));
  }
  private fist(nm: string, st: number) {
    const f = this.parts['fist' + nm.slice(-1)]; if (!f) return;
    const k = 1 + FIST_K * Math.max(0, Math.min(1, (st - 1.08) / 0.2));
    f.visible = k >= 1.04; f.scale.set(k, k, k / st);
  }
  private chain(nm: string, M: THREE.Matrix4) {
    let o: THREE.Object3D | null = this.parts[nm]; const r = new THREE.Matrix4();
    while (o && o !== this.root) { o.updateMatrix(); r.premultiply(o.matrix); o = o.parent; }
    return _w.copy(M).multiply(r);
  }
  private lowest(M: THREE.Matrix4) {
    let z = 1e9;
    for (const nm in this.parts) {
      if (nm.startsWith('face_') || nm.startsWith('fist') || nm === 'prop') continue;
      const e = _m2.copy(this.chain(nm, M)).elements;
      for (const c of this.boxes[nm]) z = Math.min(z, e[2] * c.x + e[6] * c.y + e[10] * c.z + e[14]);
    }
    return z;
  }
  private reach([key, D, w]: [string, number, number], st: Place, face: number, names: Record<string, string>) {
    const nm = names[key], arm = key[0] === 'a', n = ((arm ? this.d.arm_len : this.d.leg_h) - 0.3) * this.d.U, W = this.chain(nm, this.M).elements;
    const f0 = face * (W[12] - st.x), f1 = face * (W[12] - n * W[8] - st.x);
    if (f1 - f0 < 0.12) return;
    const far = D * Fighter.reachK, want = f1 + (far - f1) * w, k = Math.max(0.7, Math.min((arm ? 1.9 : 2.2) * Fighter.reachK, (want - f0) / (f1 - f0))), sz = this.parts[nm].scale.z * k;
    this.parts[nm].scale.set(1, 1, sz);
    if (arm) this.fist(nm, sz);
  }
  dispose() { this.root.traverse(o => { const m = o as THREE.Mesh; if (m.isMesh) m.geometry.dispose(); }); this.mats.forEach(m => m.dispose()); void _q; }
}
