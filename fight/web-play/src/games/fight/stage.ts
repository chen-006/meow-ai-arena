// 格斗舞台（three.js）：场地、灯光、调色参数都来自正片渲染器（public/gen/ep15/stage/，scripts/ep15-stage/export_stage.py 导出）。
// 一帧的画法：场景（多重采样，带深度）→ 按深度虚化背景（正片光圈 0.32，只有打斗那一层是清楚的）→ 叠特效 → 辉光 → 调色、暗角。
// 木地板的倒影是另外从地板下面看一遍场景得来的。手机走低画质：不虚化、不辉光、不倒影。
import * as THREE from 'three';
import { genUrl } from '../../common/wasm';
import { Fighter, geomFrom, type CharData, type Group } from './rig';

THREE.Object3D.DEFAULT_UP.set(0, 0, 1);
export const LENS = 38, SENSOR = 36, PITCH = 5 * Math.PI / 180;
const deg = Math.PI / 180, LIN = THREE.LinearSRGBColorSpace;
const toL = (az: number, el: number) => new THREE.Vector3(Math.cos(az * deg) * Math.cos(el * deg), Math.sin(az * deg) * Math.cos(el * deg), Math.sin(el * deg));
export const linHex = (h: string): [number, number, number] => [1, 3, 5].map(i => { const c = parseInt(h.slice(i, i + 2), 16) / 255; return c <= 0.04045 ? c / 12.92 : ((c + 0.055) / 1.055) ** 2.4; }) as any;
const v3 = (a: number[]) => new THREE.Vector3(a[0], a[1], a[2]);

const NOISE = `float h3(vec3 p){ p = fract(p * vec3(.1031, .1030, .0973)); p += dot(p, p.yzx + 33.33); return fract((p.x + p.y) * p.z); }
float n3(vec3 p){ vec3 i = floor(p), f = fract(p); f = f*f*(3.-2.*f);
  return mix(mix(mix(h3(i),h3(i+vec3(1,0,0)),f.x),mix(h3(i+vec3(0,1,0)),h3(i+vec3(1,1,0)),f.x),f.y),mix(mix(h3(i+vec3(0,0,1)),h3(i+vec3(1,0,1)),f.x),mix(h3(i+vec3(0,1,1)),h3(i+vec3(1,1,1)),f.x),f.y),f.z); }
`;
/** 体素环境材质（stage_kit.mat_px）：顶点色 × 像素格噪声；远处降饱和、压暗、混雾；木地板有倒影 */
function pxMaterial(m: any, refl: any) {
  const mat = new THREE.MeshLambertMaterial({ vertexColors: true, side: THREE.FrontSide });
  const u: any = { uPx: { value: new THREE.Vector4(m.texel, m.var, m.streak, m.sat) }, uDim: { value: new THREE.Vector3(m.dim, m.dim_near, m.dim_far) }, uFog: { value: new THREE.Vector3(m.near, m.far, m.amount) },
    uFogC: { value: v3(m.fog) }, uEm: { value: new THREE.Vector2(m.fog_emit, m.emis) }, uWet: { value: new THREE.Vector4(m.wet, m.wet_scale, m.wet_thr, m.wet_dark) } };
  if (refl) Object.assign(u, refl);
  mat.onBeforeCompile = sh => {
    Object.assign(sh.uniforms, u);
    sh.vertexShader = 'varying vec3 vWp; varying vec3 vWn; attribute vec3 pl; varying vec3 vPL;\n' + sh.vertexShader.replace('#include <project_vertex>', '#include <project_vertex>\n vWp = (modelMatrix * vec4(transformed,1.)).xyz; vWn = normalize(mat3(modelMatrix) * objectNormal); vPL = pl;');
    sh.fragmentShader = `varying vec3 vWp; varying vec3 vWn; uniform vec4 uPx, uWet; uniform vec3 uDim, uFog, uFogC; uniform vec2 uEm; varying vec3 vPL;
${refl ? 'uniform sampler2D tRefl; uniform mat4 uReflM; uniform float uReflK;' : ''}\n${NOISE}` + sh.fragmentShader.replace('#include <color_fragment>', `#include <color_fragment>
      { vec3 q = floor((vWp - vWn * uPx.x * .5) / uPx.x); float k = 1. - uPx.y + 2. * uPx.y * h3(q);
        if (uPx.z > 0.) { float fw = fwidth(vWp.y) * 9.; k *= 1. + uPx.z * (2. * n3(vWp * vec3(.75, 9., 9.)) - 1.) * (1. - smoothstep(.3, 1., fw)); }
        vec3 c = diffuseColor.rgb * k; float dp = smoothstep(uDim.y, uDim.z, vWp.y);
        c = mix(vec3(dot(c, vec3(.2126,.7152,.0722))), c, 1. - dp * (1. - uPx.w));
        if (uWet.x > 0.) { float pd = smoothstep(uWet.z, uWet.z + .05, n3(vec3(vWp.xy * uWet.y * 2., 0.)) * .65 + n3(vec3(vWp.xy * uWet.y * 5., 3.)) * .35) * uWet.x; c *= 1. - pd * uWet.w; }
        c *= 1. - dp * (1. - uDim.x);
        float f = smoothstep(uFog.x, uFog.y, vWp.y) * uFog.z; c = mix(c, uFogC, f);
        diffuseColor.rgb = c; totalEmissiveRadiance += c * (f * uEm.x + uEm.y + vPL);
        ${refl ? `if (vWn.z > .9) { vec4 rp = uReflM * vec4(vWp, 1.); vec2 ru = rp.xy / rp.w * .5 + .5;
          float jx = (h3(floor(vec3(vWp.xy * 40., 1.))) - .5) * .006; vec3 V = normalize(cameraPosition - vWp); float fr = uReflK * (.03 + .34 * pow(1. - max(V.z, 0.), 3.));
          vec3 rc = texture2D(tRefl, ru + vec2(jx, 0.)).rgb * .5 + texture2D(tRefl, ru + vec2(-jx, .004)).rgb * .5;
          diffuseColor.rgb *= 1. - fr * .6; totalEmissiveRadiance += rc * fr; }` : ''} }`);
  };
  mat.customProgramCacheKey = () => 'px' + (refl ? 'r' : '');
  return mat;
}
/** 小人：顶点色 + 一点自发光 + 三盏只照人的轮廓光 / 补光；uFlash 闪白 */
function voxMaterial(chars: { dir: THREE.Vector3; col: THREE.Vector3 }[], lamps: { p: THREE.Vector4[]; c: THREE.Vector3[] }) {
  const mat = new THREE.MeshLambertMaterial({ vertexColors: true, side: THREE.DoubleSide });
  const u: any = { uFlash: { value: 0 }, uCLdir: { value: chars.map(c => c.dir) }, uCLcol: { value: chars.map(c => c.col) }, uLP: { value: lamps.p }, uLC: { value: lamps.c } };
  mat.userData.u = u;
  mat.onBeforeCompile = sh => {
    Object.assign(sh.uniforms, u);
    sh.fragmentShader = 'uniform float uFlash; uniform vec3 uCLdir[3]; uniform vec3 uCLcol[3]; uniform vec4 uLP[8]; uniform vec3 uLC[8];\n' + sh.fragmentShader
      .replace('#include <color_fragment>', '#include <color_fragment>\n diffuseColor.rgb = mix(diffuseColor.rgb, vec3(1.), clamp(uFlash,0.,1.)); totalEmissiveRadiance += diffuseColor.rgb * (.16 + uFlash * .5);')
      .replace('#include <lights_fragment_end>', `#include <lights_fragment_end>
       for (int k = 0; k < 3; k++) { vec3 Lc = normalize((viewMatrix * vec4(uCLdir[k], 0.)).xyz); reflectedLight.directDiffuse += saturate(dot(normal, Lc)) * uCLcol[k] * BRDF_Lambert(material.diffuseColor); }
       for (int k = 0; k < 8; k++) { if (uLP[k].w < .5) break; vec3 dl = (viewMatrix * vec4(uLP[k].xyz, 1.)).xyz + vViewPosition; float r2 = max(dot(dl, dl), .4); reflectedLight.directDiffuse += (saturate(dot(normal, dl / sqrt(r2))) * .75 + .25) / r2 * uLC[k] * material.diffuseColor; }`);
  };
  mat.customProgramCacheKey = () => 'vox';
  return mat;
}
const basicVC = (k: number, side: THREE.Side) => { const m = new THREE.MeshBasicMaterial({ vertexColors: true, side }); m.color.setRGB(k, k, k, LIN); return m; };
function glowMaterial(m: any) {
  return new THREE.ShaderMaterial({ uniforms: { k: { value: m.strength }, fg: { value: new THREE.Vector3(m.near, m.far, m.amount) }, fc: { value: v3(m.fog) } }, vertexColors: true, side: THREE.DoubleSide,
    vertexShader: 'varying vec3 vC; varying float vY; void main(){ vC = color.rgb; vec4 p = modelMatrix*vec4(position,1.); vY = p.y; gl_Position = projectionMatrix*viewMatrix*p; }',
    fragmentShader: 'uniform float k; uniform vec3 fg, fc; varying vec3 vC; varying float vY; void main(){ float f = smoothstep(fg.x,fg.y,vY)*fg.z; gl_FragColor = vec4(mix(vC,fc,f)*k*(1.-f*.85),1.); }' });
}
const alphaMaterial = (k: number) => new THREE.ShaderMaterial({ uniforms: { k: { value: k } }, vertexColors: true, transparent: true, depthWrite: false, side: THREE.DoubleSide,
  vertexShader: 'varying vec4 vC; void main(){ vC = color; gl_Position = projectionMatrix*modelViewMatrix*vec4(position,1.); }', fragmentShader: 'uniform float k; varying vec4 vC; void main(){ gl_FragColor = vec4(vC.rgb*k, vC.a); }' });
const shaftMaterial = (k: number) => new THREE.ShaderMaterial({ uniforms: { k: { value: k }, t: { value: 0 } }, vertexColors: true, transparent: true, depthWrite: false, side: THREE.DoubleSide,
  vertexShader: 'varying vec4 vC; varying vec2 vU; void main(){ vC = color; vU = uv; gl_Position = projectionMatrix*modelViewMatrix*vec4(position,1.); }',
  fragmentShader: NOISE + 'uniform float k, t; varying vec4 vC; varying vec2 vU; void main(){ float s = pow(max(0.,1.-abs((vU.x-.5)*2.)),1.8); float d = smoothstep(0.,.12,vU.y)*pow(max(0.,1.-vU.y),1.4); float n = .65+.7*n3(vec3(vU.x*12.,vU.y*2.4,t*.15)); gl_FragColor = vec4(vC.rgb*k, s*d*n*vC.a); }' });
const waterMaterial = (m: any) => new THREE.ShaderMaterial({ uniforms: { c: { value: v3(m.col) }, f: { value: new THREE.Vector3(m.near, m.far, m.amount) }, fc: { value: v3(m.fog) }, t: { value: 0 } },
  vertexShader: 'varying vec3 vP; void main(){ vP = (modelMatrix*vec4(position,1.)).xyz; gl_Position = projectionMatrix*viewMatrix*vec4(vP,1.); }',
  fragmentShader: NOISE + 'uniform vec3 c, f, fc; uniform float t; varying vec3 vP; void main(){ float k = smoothstep(f.x,f.y,vP.y)*f.z; float g = n3(vec3(vP.x*.8, vP.y*2.5, t*.4)); gl_FragColor = vec4(mix(c*.9, fc, k)+ vec3(1.,.8,.55)*pow(g,5.)*.5, 1.); }' });
function skyMaterial(w: any) {
  return new THREE.ShaderMaterial({ uniforms: { hor: { value: v3(w.horizon) }, mid: { value: v3(w.mid || w.horizon) }, top: { value: v3(w.top) } }, side: THREE.BackSide, depthWrite: false,
    vertexShader: 'varying vec3 vW; void main(){ vec4 p = modelMatrix*vec4(position,1.); vW = p.xyz; gl_Position = projectionMatrix*viewMatrix*p; }',
    fragmentShader: 'uniform vec3 hor, mid, top; varying vec3 vW; void main(){ float z = normalize(vW-cameraPosition).z; gl_FragColor = vec4(mix(mix(hor,mid,smoothstep(0.,.18,z)),top,smoothstep(.12,.5,z)),1.); }' });
}
const FSV = 'varying vec2 vUv; void main(){ vUv = uv; gl_Position = vec4(position.xy, 0., 1.); }';
const fsMat = (u: Record<string, any>, f: string) => new THREE.ShaderMaterial({ uniforms: Object.fromEntries(Object.entries(u).map(([k, v]) => [k, { value: v }])), vertexShader: FSV, fragmentShader: 'varying vec2 vUv;\n' + f, depthTest: false, depthWrite: false });
const LZ = 'float lz(float d, vec2 nf){ return nf.x*nf.y/(nf.y-d*(nf.y-nf.x)); }\n';

export type Quality = 'high' | 'low';
/** 画面里可以省的几笔。等级从 0（全开）往上越来越省：先降分辨率，再减抗锯齿和阴影，最后才关虚化、辉光 */
export interface Cost { refl: boolean; dof: boolean; bloom: boolean; samples: number; shadow: number; px: number }
export const TIERS: Cost[] = [
  { refl: true, dof: true, bloom: true, samples: 4, shadow: 3072, px: 1.5 },
  { refl: true, dof: true, bloom: true, samples: 4, shadow: 2048, px: 1 },
  { refl: false, dof: true, bloom: true, samples: 2, shadow: 1536, px: 0.95 },
  { refl: false, dof: false, bloom: false, samples: 2, shadow: 1024, px: 0.9 },
  { refl: false, dof: false, bloom: false, samples: 0, shadow: 1024, px: 0.75 },
];
export interface Cam { x: number; z: number; w: number }
const BASE = () => genUrl('ep15/stage/').replace(/\/?$/, '/');
const charCache = new Map<string, Promise<[CharData, ArrayBuffer]>>();
export const loadChar = (key: string) => { if (!charCache.has(key)) charCache.set(key, Promise.all([fetch(BASE() + `chars/${key}.json`).then(r => r.json()), fetch(BASE() + `chars/${key}.bin`).then(r => r.arrayBuffer())]) as any); return charCache.get(key)!; };

export class Stage {
  R: THREE.WebGLRenderer; scene = new THREE.Scene(); fxScene = new THREE.Scene(); cam = new THREE.PerspectiveCamera(30, 16 / 9, 0.5, 420); private mcam = new THREE.PerspectiveCamera(30, 16 / 9, 0.5, 420);
  meta: any; W = 960; H = 540; dpr = 1; disposed = false;
  /** 分辨率上限（相对 CSS 像素）；帧率上不去时页面会往下调 */
  maxDpr: number;
  cost: Cost; tier = 0;
  /** 起步档：自动升回去时最多到这儿 */
  tier0 = 0;
  fighters: Fighter[] = []; echo: (Fighter | null)[] = []; trail: Fighter[][] = []; blobs: THREE.Mesh[] = [];
  private lamps = { p: Array.from({ length: 8 }, () => new THREE.Vector4()), c: Array.from({ length: 8 }, () => new THREE.Vector3()) };
  private chars: { dir: THREE.Vector3; col: THREE.Vector3 }[] = [];
  private outline = basicVC(1, THREE.FrontSide);
  private rt0!: THREE.WebGLRenderTarget; private rtH!: THREE.WebGLRenderTarget; private rtC!: THREE.WebGLRenderTarget; private rtB: THREE.WebGLRenderTarget[] = []; private rtR!: THREE.WebGLRenderTarget;
  private quad = new THREE.Mesh(new THREE.PlaneGeometry(2, 2)); private qs = new THREE.Scene(); private qc = new THREE.OrthographicCamera(-1, 1, 1, -1, 0, 1);
  private refl = { tRefl: { value: null as any }, uReflM: { value: new THREE.Matrix4() }, uReflK: { value: 1 } };
  private sun!: THREE.DirectionalLight; private rim!: THREE.DirectionalLight; private amb!: THREE.AmbientLight; private base = { sun: 1, rim: 1, amb: 1 };
  private fall: { me: THREE.Object3D; p: any }[] = []; private ticks: ((s: number) => void)[] = [];
  depthU = { tDepth: { value: null as any }, uRes: { value: new THREE.Vector2() } };
  private mDof!: THREE.ShaderMaterial; private mComp!: THREE.ShaderMaterial; private mThr!: THREE.ShaderMaterial; private mBlur!: THREE.ShaderMaterial; private mFin!: THREE.ShaderMaterial;
  /** 画面调子：dim 压暗（大招切入），wall 结界左右边（米），zoomBlur 重击时的径向模糊 */
  dim = 1; wall: [number, number, number] = [-99, 99, 0]; punch = 0; flashA = 0;
  private sky!: THREE.Mesh;
  castNo = 0;

  constructor(readonly canvas: HTMLCanvasElement, public quality: Quality) {
    this.cost = { ...TIERS[0] }; this.maxDpr = 1.5;
    this.R = new THREE.WebGLRenderer({ canvas, antialias: false, powerPreference: 'high-performance' });
    this.R.outputColorSpace = LIN; this.R.toneMapping = THREE.NoToneMapping;
    this.R.shadowMap.enabled = true; this.R.shadowMap.type = THREE.PCFSoftShadowMap; this.R.autoClear = true;
    this.quad.frustumCulled = false; this.qs.add(this.quad);
    // 起步档：手机从省的开始；集成显卡从 1 倍分辨率开始；独立显卡全开。之后按实际帧率往下调
    const g = this.R.getContext(), ext = g.getExtension('WEBGL_debug_renderer_info'), gpu = ext ? String(g.getParameter(ext.UNMASKED_RENDERER_WEBGL)) : '';
    this.tier = quality === 'low' ? 3 : /Intel(?!.*Arc)|UHD|Iris|Radeon\(TM\) (Graphics|Vega)|Microsoft Basic|SwiftShader/i.test(gpu) ? 1 : 0;
    this.tier0 = this.tier; this.cost = { ...TIERS[this.tier] }; this.maxDpr = quality === 'low' ? 1.25 : this.cost.px;
  }
  static async load(canvas: HTMLCanvasElement, map: string, q: Quality) { const S = new Stage(canvas, q); await S.init(map); return S; }

  private async init(map: string) {
    const [meta, bin] = await Promise.all([fetch(BASE() + map + '.json').then(r => r.json()), fetch(BASE() + map + '.bin').then(r => r.arrayBuffer())]);
    this.meta = meta;
    const { world, sun, rim, comp } = meta.calls, scene = this.scene;
    const col = (c: number[]) => new THREE.Color().setRGB(c[0], c[1], c[2], LIN);
    this.amb = new THREE.AmbientLight(col(world.amb), Math.PI * world.amb_s); scene.add(this.amb);
    const sl = this.sun = new THREE.DirectionalLight(col(sun.col), sun.e);
    sl.position.copy(toL(sun.az, sun.el)).multiplyScalar(50); sl.target.position.set(0, 2, 2); sl.castShadow = true;
    const hw = meta.width / 2; sl.shadow.mapSize.set(this.cost.shadow, this.cost.shadow / 2);
    Object.assign(sl.shadow.camera, { left: -hw - 2, right: hw + 2, top: 13, bottom: -8, near: 15, far: 90 }); sl.shadow.bias = -0.0006; sl.shadow.normalBias = 0.02; sl.shadow.radius = 3;
    const rl = this.rim = new THREE.DirectionalLight(col(rim.col), rim.e); rl.position.copy(toL(rim.az, rim.el)).multiplyScalar(50);
    scene.add(sl, sl.target, rl);
    this.base = { sun: sun.e, rim: rim.e, amb: this.amb.intensity };
    this.chars = meta.calls.char_lights.map((c: any) => ({ dir: toL(c.az, c.el), col: v3(c.col).multiplyScalar(c.e) }));
    this.sky = new THREE.Mesh(new THREE.SphereGeometry(380, 24, 12), skyMaterial(world)); this.sky.renderOrder = -10; this.sky.frustumCulled = false; scene.add(this.sky);
    // 灯笼、路灯：离打斗那一层最近的八盏照小人；全部灯照场地，开场算进每个顶点
    const L = (meta.lights as any[]).filter(l => l.e > 0), near = [...L].sort((a, b) => Math.abs(a.loc[1]) - a.e / 400 - (Math.abs(b.loc[1]) - b.e / 400)).slice(0, 8), K4 = 4 * Math.PI * Math.PI;
    near.forEach((l, i) => { this.lamps.p[i].set(l.loc[0], l.loc[1], l.loc[2], 1); this.lamps.c[i].set(l.col[0], l.col[1], l.col[2]).multiplyScalar(l.e / K4); });
    const bake = (geo: THREE.BufferGeometry) => {
      const P = geo.getAttribute('position') as THREE.BufferAttribute, N = geo.getAttribute('normal') as THREE.BufferAttribute, out = new Float32Array(P.count * 3);
      for (const l of L) { const [lx, ly, lz] = l.loc, R2 = l.e * 1.2; for (let i = 0; i < P.count; i++) { const dx = lx - P.getX(i), dy = ly - P.getY(i), dz = lz - P.getZ(i), r2 = dx * dx + dy * dy + dz * dz; if (r2 > R2) continue; const d = Math.sqrt(r2) + 1e-3, c = Math.max(0, (dx * N.getX(i) + dy * N.getY(i) + dz * N.getZ(i)) / d) * l.e / K4 / Math.max(r2, 0.35) * (1 - r2 / R2); if (c > 0.002) { out[i * 3] += c * l.col[0]; out[i * 3 + 1] += c * l.col[1]; out[i * 3 + 2] += c * l.col[2]; } } }
      geo.setAttribute('pl', new THREE.BufferAttribute(out, 3));
    };
    const cache: Record<string, THREE.Material> = {};
    const matOf = (m: any, name: string): THREE.Material => cache[m.kind + m.name + m.strength] ||= m.kind === 'px' ? pxMaterial(m, /floor/.test(name) ? this.refl : null) : m.kind === 'glow' ? glowMaterial(m)
      : m.kind === 'alpha' ? alphaMaterial(m.strength) : m.kind === 'shaft' ? shaftMaterial(m.strength) : m.kind === 'water' ? waterMaterial(m) : basicVC(1, THREE.DoubleSide);
    const mesh = (g: Group, name: string, shadow: boolean) => {
      const px = g.mat.kind === 'px', geo = geomFrom(bin, g); if (px) bake(geo);
      const me = new THREE.Mesh(geo, matOf(g.mat, name));
      me.castShadow = px && shadow && !/garden|far|palace|city|rock|floor/.test(name); me.receiveShadow = px && !/garden|far|palace|city|rock/.test(name);
      if (g.mat.kind === 'alpha' || g.mat.kind === 'shaft') me.renderOrder = 1;
      if (/floor/.test(name)) me.layers.set(1);        // 地板不进倒影
      me.updateMatrix(); me.matrixAutoUpdate = false;
      return me;
    };
    for (const ob of meta.objects) for (const g of ob.groups) {
      const me = mesh(g, ob.name, ob.shadow); scene.add(me);
      const fallL = ({ drain: [14, 22], dsnow: [0.9, 18], rain_far: [14, 22], rain_mid: [15, 22], rain_near: [17, 22] } as any)[ob.name];          // 雨、雪：一层整块往下循环
      if (fallL) { me.matrixAutoUpdate = true; me.frustumCulled = false; this.ticks.push(s => me.position.set(ob.name === 'dsnow' ? 0.25 * s % 6 + Math.sin(s * 0.7) : 0, 0, -((s * fallL[0]) % fallL[1]))); }
      if (ob.name === 'ddust') { me.matrixAutoUpdate = true; this.ticks.push(s => me.position.set(0.06 * s % 4 + 0.5 * Math.sin(s * 0.7), 0, -((s * 0.1) % 12))); }
      const t = (me.material as any).uniforms?.t; if (t) this.ticks.push(s => { t.value = s; });
    }
    if (meta.fall) meta.fall.params.forEach((p: any, i: number) => { const g = meta.fall.protos[i % meta.fall.protos.length][0], me = mesh(g, 'fall', false); me.matrixAutoUpdate = true; scene.add(me); this.fall.push({ me, p }); });
    this.cam.layers.enable(1); this.cam.up.set(0, 0, 1); this.mcam.up.set(0, 0, -1);
    const nf = new THREE.Vector2(this.cam.near, this.cam.far), px = new THREE.Vector2();
    this.mDof = fsMat({ t: null, d: null, nf, px, foc: 10, ap: 0.01 }, LZ + `uniform sampler2D t, d; uniform vec2 nf, px; uniform float foc, ap;
      float coc(float z){ return ap * max(0., z - foc - 1.2) / z; }
      void main(){ float z = lz(texture2D(d, vUv).r, nf), c = max(coc(z), .0012); vec3 s = texture2D(t, vUv).rgb; float w = 1.;
        for (int i = 1; i < 30; i++) { float a = float(i) * 2.39996, r = sqrt(float(i) / 30.) * c; vec2 o = vec2(cos(a), sin(a)) * vec2(r, r * px.y / px.x); vec2 uv2 = clamp(vUv + o, 0.001, .999);
          float z2 = lz(texture2D(d, uv2).r, nf); float k = z2 > foc + 1.2 ? smoothstep(0., r, coc(z2) + .0006) : 0.; s += min(texture2D(t, uv2).rgb, vec3(6.)) * k; w += k; }
        gl_FragColor = vec4(s / w, 1.); }`);
    this.mComp = fsMat({ t: null, h: null, d: null, nf, foc: 10, ap: 0.01, on: 1 }, LZ + `uniform sampler2D t, h, d; uniform vec2 nf; uniform float foc, ap, on;
      void main(){ vec3 c = texture2D(t, vUv).rgb; if (on > .5) { float z = lz(texture2D(d, vUv).r, nf), k = ap * max(0., z - foc - 1.2) / z; c = mix(c, texture2D(h, vUv).rgb, smoothstep(.0004, .0018, k)); } gl_FragColor = vec4(c, 1.); }`);
    this.mThr = fsMat({ t: null, thr: comp.thr }, 'uniform sampler2D t; uniform float thr; void main(){ vec3 c = min(texture2D(t, vUv).rgb, vec3(8.)); float l = max(c.r, max(c.g, c.b)); gl_FragColor = vec4(c * max(0., l - thr) / max(l, 1e-4), 1.); }');
    this.mBlur = fsMat({ t: null, o: new THREE.Vector2() }, 'uniform sampler2D t; uniform vec2 o; void main(){ vec3 c = texture2D(t, vUv).rgb * .2; for (int i = 1; i < 6; i++) { float w = .2 * exp(-float(i*i) / 11.); c += (texture2D(t, vUv + o * float(i)).rgb + texture2D(t, vUv - o * float(i)).rgb) * w; } gl_FragColor = vec4(c / 1.36, 1.); }');
    this.mFin = fsMat({ t: null, b1: null, b2: null, gl: comp.glare, gain: v3(comp.gain), sat: comp.sat, vig: comp.vignette, wall: new THREE.Vector3(-9, 9, 0), wc: v3(linHex(meta.barrier || '#46E6FF')), punch: 0, fl: 0, res: px, dim: 1, sec: 0 }, `
      uniform sampler2D t, b1, b2; uniform float gl, sat, vig, punch, fl, dim, sec; uniform vec3 gain, wall, wc; uniform vec2 res;
      float s(float x){ x = clamp(x, 0., 1.); return x <= .0031308 ? 12.92 * x : 1.055 * pow(x, 1./2.4) - .055; }
      void main(){ vec3 c = texture2D(t, vUv).rgb;
        if (punch > .002) { vec2 d = (vUv - .5) * punch * .06; float e = smoothstep(.15, .7, length(vUv - .5)); for (int i = 1; i < 6; i++) c += texture2D(t, vUv - d * float(i) / 5. * e).rgb; c /= 6.; }
        c += (texture2D(b1, vUv).rgb * .7 + texture2D(b2, vUv).rgb) * gl * .5;
        if (wall.z > .001) { float out_ = max(wall.x - vUv.x, vUv.x - wall.y); float o = smoothstep(-.002, .004, out_); vec2 g = vUv * vec2(res.x / res.y, 1.) * 26.; g.x += step(1., mod(g.y, 2.)) * .5; vec2 q = abs(fract(g) - .5);
            float hx = smoothstep(.42, .5, max(q.x, q.y)); c = mix(c, c * vec3(.42,.46,.58) + wc * (.05 + .10 * hx * (.6 + .4 * sin(sec * 2. + vUv.y * 9.))), o * wall.z);
            float e = abs(out_); c += wc * wall.z * (exp(-e * res.x / 5.) * 1.1 + exp(-e * 38.) * .16); }
        c *= gain * dim; float l = dot(c, vec3(.2126,.7152,.0722)); c = max(mix(vec3(l), c, sat), 0.);
        vec2 p = (vUv - .5) / vec2(.5 * .98, .5 * .94); c *= 1. - vig * smoothstep(.75, 1.5, length(p)); c = mix(c, vec3(1.), fl);
        gl_FragColor = vec4(s(c.r), s(c.g), s(c.b), 1.); }`);
  }

  async setFighters(keys: string[], echoOf: number[], bossSeat = -1) {
    const tk = ++this.castNo, data = await Promise.all(keys.map(loadChar));
    if (this.disposed || tk !== this.castNo) return;      // 又换了一拨人：这一拨作废
    for (const f of [...this.fighters, ...this.trail.flat()]) { this.scene.remove(f.root); this.fxScene.remove(f.root); f.dispose(); }
    for (const f of this.echo) if (f) { this.fxScene.remove(f.root); f.dispose(); }
    for (const b of this.blobs) { this.scene.remove(b); b.geometry.dispose(); (b.material as THREE.Material).dispose(); }
    const ghostMat = (hex: string, k: number) => () => new THREE.ShaderMaterial({ uniforms: { c: { value: v3(linHex(hex)) }, a: { value: k }, ...this.depthU }, vertexColors: true, transparent: true, depthWrite: false,
      vertexShader: 'varying vec3 vC; varying vec3 vN; void main(){ vC = color.rgb; vN = normalize(normalMatrix * normal); gl_Position = projectionMatrix*modelViewMatrix*vec4(position,1.); }',
      fragmentShader: 'uniform vec3 c; uniform float a; uniform sampler2D tDepth; uniform vec2 uRes; varying vec3 vC; varying vec3 vN; void main(){ if (a < .004 || texture2D(tDepth, gl_FragCoord.xy / uRes).r < gl_FragCoord.z - .00002) discard; float e = pow(1. - abs(vN.z), 1.5); gl_FragColor = vec4(mix(c, vC, .25) * (.8 + e * 1.6), a * (.35 + .65 * e)); }' });
    const mk = (i: number, g: null | (() => THREE.Material)) => { const f = new Fighter(data[i][0], data[i][1], { vox: () => voxMaterial(this.chars, this.lamps), outline: this.outline, ghost: g || (() => this.outline) }, !!g); if (i === bossSeat) f.scaleK = 1.15; return f; };
    this.fighters = keys.map((_, i) => { const f = mk(i, null); this.scene.add(f.root); return f; });
    this.trail = keys.map((_, i) => [0, 1].map(() => { const f = mk(i, ghostMat(data[i][0].color, 0.3)); f.root.visible = false; this.fxScene.add(f.root); return f; }));
    this.echo = keys.map((_, i) => { if (!echoOf.includes(i)) return null; const f = mk(i, ghostMat('#7FE9FF', 0.55)); f.root.visible = false; this.fxScene.add(f.root); return f; });
    this.blobs = keys.map(() => {
      const b = new THREE.Mesh(new THREE.PlaneGeometry(1, 1), new THREE.ShaderMaterial({ uniforms: { a: { value: 1 } }, transparent: true, depthWrite: false, polygonOffset: true, polygonOffsetFactor: -2, polygonOffsetUnits: -2, vertexShader: 'varying vec2 u_; void main(){ u_ = uv - .5; gl_Position = projectionMatrix*modelViewMatrix*vec4(position,1.); }',
        fragmentShader: 'uniform float a; varying vec2 u_; void main(){ gl_FragColor = vec4(.03,.02,.02, smoothstep(.5,.08,length(u_))*.62*a); }' }));
      b.layers.set(1); this.scene.add(b); return b;
    });
    this.R.compile(this.scene, this.cam);
  }

  resize(w: number, h: number, dpr: number) {
    const C = this.cost; this.W = w; this.H = h; this.dpr = Math.min(dpr, this.maxDpr);
    this.R.setPixelRatio(this.dpr); this.R.setSize(w, h, false);
    const pw = Math.max(2, Math.round(w * this.dpr)), ph = Math.max(2, Math.round(h * this.dpr));
    for (const r of [this.rt0, this.rtH, this.rtC, this.rtR, ...this.rtB]) { r?.depthTexture?.dispose(); r?.dispose(); }
    const T = { type: THREE.HalfFloatType, minFilter: THREE.LinearFilter, magFilter: THREE.LinearFilter } as const;
    this.rt0 = new THREE.WebGLRenderTarget(pw, ph, { ...T, samples: C.samples }); this.rt0.depthTexture = new THREE.DepthTexture(pw, ph, THREE.UnsignedIntType);
    this.rtC = new THREE.WebGLRenderTarget(pw, ph, { ...T, depthBuffer: false });
    this.rtH = new THREE.WebGLRenderTarget(pw >> 1, ph >> 1, { ...T, depthBuffer: false });
    this.rtB = [2, 2, 3, 3].map(k => new THREE.WebGLRenderTarget(Math.max(2, pw >> k), Math.max(2, ph >> k), { ...T, depthBuffer: false }));
    this.rtR = new THREE.WebGLRenderTarget(C.refl ? pw >> 1 : 2, C.refl ? ph >> 1 : 2, T);
    this.refl.tRefl.value = this.rtR.texture; this.depthU.tDepth.value = this.rt0.depthTexture; this.depthU.uRes.value.set(pw, ph);
    this.mFin.uniforms.res.value.set(pw, ph); this.cam.aspect = this.mcam.aspect = w / h;
  }

  /** 换一档画质，不用重新载入 */
  setTier(n: number) {
    this.tier = Math.max(0, Math.min(TIERS.length - 1, n)); this.cost = { ...TIERS[this.tier] }; this.maxDpr = this.cost.px;
    const sh = this.sun.shadow; sh.mapSize.set(this.cost.shadow, this.cost.shadow / 2); sh.map?.dispose(); sh.map = null;
    this.resize(this.W, this.H, devicePixelRatio || 1);
  }

  private pass(m: THREE.ShaderMaterial, to: THREE.WebGLRenderTarget | null, u: Record<string, any> = {}) {
    for (const k in u) m.uniforms[k].value = u[k];
    this.quad.material = m; this.R.setRenderTarget(to); this.R.render(this.qs, this.qc);
  }

  place(c: Cam, shake: [number, number]) {
    const D = c.w * LENS / SENSOR, cam = this.cam, cx = c.x + shake[0], cz = c.z + shake[1];
    for (const [k, sg] of [[cam, 1], [this.mcam, -1]] as const) {
      k.position.set(cx, -D, (cz + D * Math.tan(PITCH)) * sg); k.lookAt(cx, 0, cz * sg);
      k.fov = 2 * Math.atan(SENSOR / 2 / LENS / k.aspect) / deg; k.updateProjectionMatrix(); k.updateMatrixWorld();
    }
    return D;
  }

  draw(c: Cam, sec: number, shake: [number, number] = [0, 0]) {
    const C = this.cost, D = this.place(c, shake), R = this.R;
    for (const f of this.ticks) f(sec);
    for (const { me, p } of this.fall) {
      const t = (sec + p.ph) * p.sp;
      me.position.set(p.x + p.sw * Math.sin(t * 2.1) + 0.8 * Math.sin(t * 0.37), p.y, p.top - (t % (p.top + 1))); me.rotation.set(Math.sin(t * 3.1) * 1.2, Math.cos(t * 2.3) * 0.8, t * 1.7);
    }
    this.sky.position.copy(this.cam.position);
    const k = 0.55 + 0.45 * this.dim; this.sun.intensity = this.base.sun * k; this.rim.intensity = this.base.rim * k; this.amb.intensity = this.base.amb * k;
    R.shadowMap.autoUpdate = false; R.shadowMap.needsUpdate = true;
    this.refl.uReflK.value = C.refl ? 1 : 0;
    if (C.refl) {
      this.refl.uReflM.value.multiplyMatrices(this.mcam.projectionMatrix, this.mcam.matrixWorldInverse);
      R.setRenderTarget(this.rtR); R.render(this.scene, this.mcam);
    }
    R.setRenderTarget(this.rt0); R.render(this.scene, this.cam);
    const ap = 0.06 / c.w, t0 = this.rt0.texture, d = this.rt0.depthTexture;
    this.mComp.uniforms.on.value = C.dof ? 1 : 0; this.mFin.uniforms.gl.value = C.bloom ? this.meta.calls.comp.glare : 0;
    if (C.dof) this.pass(this.mDof, this.rtH, { t: t0, d, foc: D, ap, px: new THREE.Vector2(this.W, this.H) });
    this.pass(this.mComp, this.rtC, { t: t0, h: this.rtH.texture, d, foc: D, ap });
    R.autoClear = false; R.render(this.fxScene, this.cam); R.autoClear = true;
    if (C.bloom) {
      const B = this.rtB, o = new THREE.Vector2();
      this.pass(this.mThr, B[0], { t: this.rtC.texture });
      this.pass(this.mBlur, B[1], { t: B[0].texture, o: o.set(1.2 / B[0].width, 0) }); this.pass(this.mBlur, B[0], { t: B[1].texture, o: o.set(0, 1.2 / B[0].height) });
      this.pass(this.mBlur, B[2], { t: B[0].texture, o: o.set(2.2 / B[2].width, 0) }); this.pass(this.mBlur, B[3], { t: B[2].texture, o: o.set(0, 2.2 / B[2].height) });
    }
    const u = (x: number) => 0.5 + (x - c.x - shake[0]) / c.w;
    this.mFin.uniforms.wall.value.set(u(this.wall[0]), u(this.wall[1]), this.wall[2]);
    this.pass(this.mFin, null, { t: this.rtC.texture, b1: this.rtB[0].texture, b2: this.rtB[3].texture, punch: this.punch, fl: this.flashA, dim: this.dim, sec });
  }

  /** 世界坐标（打斗平面 y = 0）→ 画布上的百分比 */
  project(x: number, z: number): [number, number] { const v = new THREE.Vector3(x, 0, z).project(this.cam); return [(v.x + 1) * 50, (1 - v.y) * 50]; }

  dispose() {
    this.disposed = true; this.scene.traverse(o => { const m = o as THREE.Mesh; if (m.isMesh) m.geometry.dispose(); });
    this.R.dispose(); this.R.forceContextLoss();
  }
}
