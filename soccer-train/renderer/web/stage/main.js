// 训练 AI 足球 · three.js 实时渲染（第四轮）。
// 只负责"照着画"：网格（scene.bin）和每帧变换（frames.bin）都由 Python 导演层（web/py/director.py，跑的是 src 原代码）导出。
// 坐标与 Blender 一致：Z 向上，米。镜头：传感器宽 36 毫米、横向适配（和 compose_s.project 同一套公式）。
// 画面链：RenderPass（MSAA，半浮点线性）→ 辉光 → 调色（增益、饱和度、暗角）→ sRGB → 2D 画布叠信息栏 → WebCodecs 编码。
import * as THREE from 'three';
import { EffectComposer } from 'three/addons/postprocessing/EffectComposer.js';
import { RenderPass } from 'three/addons/postprocessing/RenderPass.js';
import { UnrealBloomPass } from 'three/addons/postprocessing/UnrealBloomPass.js';
import { ShaderPass } from 'three/addons/postprocessing/ShaderPass.js';
import { BokehPass } from 'three/addons/postprocessing/BokehPass.js';
import { RectAreaLightUniformsLib } from 'three/addons/lights/RectAreaLightUniformsLib.js';
import { Overlay } from './overlay.js';

THREE.Object3D.DEFAULT_UP.set(0, 0, 1);
THREE.ColorManagement.enabled = true;

const S = {};            // 全局状态
window.S = S;
window.stageReady = true;

const deg = Math.PI / 180;
function toL(az, el) {   // Blender：指向光源的方向
  const a = az * deg, l = el * deg;
  return new THREE.Vector3(Math.cos(a) * Math.cos(l), Math.sin(a) * Math.cos(l), Math.sin(l));
}

// ------------------------------------------------------------------------------------------- 材质
function litMaterial(m, opt = {}) {
  const mat = new THREE.MeshPhysicalMaterial({
    vertexColors: true, roughness: m.rough ?? 0.8, metalness: 0.0,
    specularIntensity: Math.min(1.0, 2.0 * (m.spec ?? 0.15)), side: opt.side ?? THREE.DoubleSide,
  });
  const emis = m.emis ?? 0.0;
  const chars = opt.chars;
  mat.userData.u = { uEmis: { value: emis }, uObj: { value: new THREE.Vector4(1, 1, 1, 1) } };
  if (chars) {
    mat.userData.u.uCLdir = { value: chars.map(c => c.dir) };
    mat.userData.u.uCLcol = { value: chars.map(c => c.col) };
  }
  mat.onBeforeCompile = (sh) => {
    Object.assign(sh.uniforms, mat.userData.u);
    let pre = 'uniform float uEmis;\nuniform vec4 uObj;\n';
    if (chars) pre += 'uniform vec3 uCLdir[3];\nuniform vec3 uCLcol[3];\n';
    sh.fragmentShader = pre + sh.fragmentShader;
    sh.fragmentShader = sh.fragmentShader.replace('#include <color_fragment>', `#include <color_fragment>
      diffuseColor.rgb = mix(diffuseColor.rgb * uObj.rgb, vec3(1.0), clamp(1.0 - uObj.a, 0.0, 1.0));
      totalEmissiveRadiance += diffuseColor.rgb * uEmis;`);
    if (chars) {
      sh.fragmentShader = sh.fragmentShader.replace('#include <lights_fragment_end>', `#include <lights_fragment_end>
        for (int k = 0; k < 3; k++) {
          vec3 Lc = normalize((viewMatrix * vec4(uCLdir[k], 0.0)).xyz);
          float dc = saturate(dot(normal, Lc));
          reflectedLight.directDiffuse += dc * uCLcol[k] * BRDF_Lambert(material.diffuseColor);
        }`);
    }
  };
  mat.customProgramCacheKey = () => (chars ? 'litC' : 'lit');
  return mat;
}

function basicVC(strength = 1.0, side = THREE.FrontSide) {
  const m = new THREE.MeshBasicMaterial({ vertexColors: true, side });
  m.color.setRGB(strength, strength, strength, THREE.LinearSRGBColorSpace);
  return m;
}

function imageMaterial(m, tex) {
  const mat = new THREE.MeshBasicMaterial({ map: tex, side: THREE.DoubleSide });
  mat.userData.u = { uTint: { value: new THREE.Vector3(1, 1, 1) }, uFac: { value: 0 }, uStrength: { value: m.strength }, uAlpha: { value: m.alpha || 1.0 } };
  if (m.alpha) { mat.transparent = true; mat.depthWrite = false; }
  mat.onBeforeCompile = (sh) => {
    Object.assign(sh.uniforms, mat.userData.u);
    sh.fragmentShader = 'uniform vec3 uTint;\nuniform float uFac;\nuniform float uStrength;\nuniform float uAlpha;\n' + sh.fragmentShader;
    sh.fragmentShader = sh.fragmentShader.replace('#include <map_fragment>', `#include <map_fragment>
      diffuseColor.rgb = mix(diffuseColor.rgb, uTint, uFac) * uStrength;
      ${m.alpha ? 'diffuseColor.a *= uAlpha;' : 'diffuseColor.a = 1.0;'}`);
  };
  mat.customProgramCacheKey = () => 'img' + (m.alpha ? 'a' : '');
  return mat;
}

function ringMaterial() {
  const m = new THREE.MeshBasicMaterial({ vertexColors: true, transparent: true, depthWrite: false, side: THREE.DoubleSide });
  m.userData.ring = true;
  return m;
}

function blobMaterial() {
  return new THREE.ShaderMaterial({
    uniforms: { uA: { value: 1.0 }, uCol: { value: new THREE.Color(0x22301F) } },
    vertexShader: 'varying vec2 vUv; void main(){ vUv = uv; gl_Position = projectionMatrix * modelViewMatrix * vec4(position,1.0); }',
    fragmentShader: `uniform float uA; uniform vec3 uCol; varying vec2 vUv;
      void main(){ float d = length(vUv - 0.5); float t = clamp((d - 0.5) / (0.1 - 0.5), 0.0, 1.0); float s = t*t*(3.0-2.0*t);
        gl_FragColor = vec4(uCol * 0.6, s * 0.55 * uA); }`,
    transparent: true, depthWrite: false,
  });
}

function skyMaterial(w) {
  const c = (a) => new THREE.Vector3(a[0], a[1], a[2]);
  return new THREE.ShaderMaterial({
    uniforms: {
      hor: { value: c(w.horizon) }, mid: { value: c(w.mid || w.horizon) }, top: { value: c(w.top) },
      glow: { value: c(w.glow || [0, 0, 0]) }, gdir: { value: new THREE.Vector3(...w.glow_dir).normalize() },
      gsize: { value: w.glow_size }, hasMid: { value: w.mid ? 1 : 0 }, hasGlow: { value: w.glow ? 1 : 0 },
    },
    vertexShader: 'varying vec3 vW; void main(){ vec4 p = modelMatrix * vec4(position,1.0); vW = p.xyz; gl_Position = projectionMatrix * viewMatrix * p; }',
    fragmentShader: `uniform vec3 hor, mid, top, glow, gdir; uniform float gsize; uniform int hasMid, hasGlow; varying vec3 vW;
      float ss(float a, float b, float v){ float t = clamp((v - a) / (b - a), 0.0, 1.0); return t*t*(3.0-2.0*t); }
      void main(){
        vec3 d = normalize(vW - cameraPosition);
        vec3 col;
        if (hasMid == 1) { vec3 c1 = mix(hor, mid, ss(0.0, 0.18, d.z)); col = mix(c1, top, ss(0.12, 0.5, d.z)); }
        else col = mix(hor, top, ss(0.0, 0.5, d.z));
        if (hasGlow == 1) col = mix(col, glow, ss(1.0 - gsize, 1.0, dot(d, gdir)));
        gl_FragColor = vec4(col, 1.0);
      }`,
    side: THREE.BackSide, depthWrite: false,
  });
}

const FinalShader = {
  uniforms: { tDiffuse: { value: null }, gain: { value: new THREE.Vector3(1, 1, 1) }, sat: { value: 1.0 }, vig: { value: 0.0 },
              res: { value: new THREE.Vector2(1920, 1080) } },
  vertexShader: 'varying vec2 vUv; void main(){ vUv = uv; gl_Position = projectionMatrix * modelViewMatrix * vec4(position,1.0); }',
  fragmentShader: `uniform sampler2D tDiffuse; uniform vec3 gain; uniform float sat; uniform float vig; uniform vec2 res; varying vec2 vUv;
    vec3 rgb2hsv(vec3 c){ vec4 K = vec4(0.0, -1.0/3.0, 2.0/3.0, -1.0); vec4 p = mix(vec4(c.bg, K.wz), vec4(c.gb, K.xy), step(c.b, c.g));
      vec4 q = mix(vec4(p.xyw, c.r), vec4(c.r, p.yzx), step(p.x, c.r)); float d = q.x - min(q.w, q.y); float e = 1.0e-10;
      return vec3(abs(q.z + (q.w - q.y) / (6.0*d + e)), d / (q.x + e), q.x); }
    vec3 hsv2rgb(vec3 c){ vec4 K = vec4(1.0, 2.0/3.0, 1.0/3.0, 3.0); vec3 p = abs(fract(c.xxx + K.xyz) * 6.0 - K.www);
      return c.z * mix(K.xxx, clamp(p - K.xxx, 0.0, 1.0), c.y); }
    float srgb(float x){ x = clamp(x, 0.0, 1.0); return x <= 0.0031308 ? 12.92 * x : 1.055 * pow(x, 1.0/2.4) - 0.055; }
    void main(){
      vec3 c = texture2D(tDiffuse, vUv).rgb;
      c = max(c, 0.0) * gain;
      if (sat != 1.0) { vec3 h = rgb2hsv(c); h.y = clamp(h.y * sat, 0.0, 1.0); c = hsv2rgb(h); }
      if (vig > 0.0) {
        vec2 p = (vUv - 0.5) * res;
        vec2 ax = vec2(0.46 * res.x, 0.43 * res.y);
        float r = length(p / ax);
        float edge = 260.0 / ax.x;
        float mask = 1.0 - smoothstep(1.0 - edge, 1.0 + edge, r);
        c *= mix(1.0 - vig, 1.0, mask);
      }
      gl_FragColor = vec4(srgb(c.r), srgb(c.g), srgb(c.b), 1.0);
    }`,
};

// ------------------------------------------------------------------------------------------- 搭场景
function geomFrom(buf, g) {
  const geo = new THREE.BufferGeometry();
  const f32 = (e) => new Float32Array(buf, e.off, e.n);
  geo.setAttribute('position', new THREE.BufferAttribute(f32(g.pos), 3));
  if (g.col) geo.setAttribute('color', new THREE.BufferAttribute(f32(g.col), 4));
  if (g.uv) geo.setAttribute('uv', new THREE.BufferAttribute(f32(g.uv), 2));
  geo.setIndex(new THREE.BufferAttribute(new Uint32Array(buf, g.idx.off, g.idx.n), 1));
  geo.computeVertexNormals();
  geo.computeBoundingSphere();
  return geo;
}

function m4from12(a, o, M) {
  M.set(a[o], a[o + 1], a[o + 2], a[o + 3], a[o + 4], a[o + 5], a[o + 6], a[o + 7], a[o + 8], a[o + 9], a[o + 10], a[o + 11], 0, 0, 0, 1);
  return M;
}

async function loadTex(path) {
  const t = await new THREE.TextureLoader().loadAsync('/file/' + encodeURIComponent(path));
  t.colorSpace = THREE.SRGBColorSpace;
  t.wrapS = t.wrapT = THREE.RepeatWrapping;
  t.anisotropy = 8;
  return t;
}

window.setup = async (cfg) => {
  const t0 = performance.now();
  const W = cfg.width || 1920, H = cfg.height || 1080;
  S.W = W; S.H = H; S.cfg = cfg;
  const base = cfg.data.replace(/\/$/, '') + '/';
  const [sceneMeta, sceneBin, fmeta, fbin] = await Promise.all([
    fetch(base + 'scene.json').then(r => r.json()), fetch(base + 'scene.bin').then(r => r.arrayBuffer()),
    fetch(base + 'frames.json').then(r => r.json()), fetch(base + 'frames.bin').then(r => r.arrayBuffer())]);
  S.meta = sceneMeta; S.fmeta = fmeta; S.F = new Float32Array(fbin);
  const gl = document.getElementById('gl');
  const out = document.getElementById('out');
  gl.width = W; gl.height = H; out.width = W; out.height = H;
  gl.style.display = 'none';
  const R = new THREE.WebGLRenderer({ canvas: gl, antialias: false, powerPreference: 'high-performance', preserveDrawingBuffer: !!cfg.preserve });
  R.setPixelRatio(1);
  R.setSize(W, H, false);
  R.outputColorSpace = THREE.LinearSRGBColorSpace;
  R.toneMapping = THREE.NoToneMapping;
  R.shadowMap.enabled = true;
  R.shadowMap.type = THREE.PCFSoftShadowMap;
  S.R = R;
  RectAreaLightUniformsLib.init();
  const scene = new THREE.Scene();
  S.scene = scene;
  const calls = sceneMeta.calls;
  const K = cfg.light || {};
  // 环境（世界背景色，只照明不显示）：Blender 均匀环境光辐亮度 L → 漫反射 = 反照率 × L；three 的环境光要乘 π
  const amb = calls.world.amb, ambS = calls.world.amb_s * (K.amb ?? 1.0);
  scene.add(new THREE.AmbientLight(new THREE.Color().setRGB(amb[0], amb[1], amb[2], THREE.LinearSRGBColorSpace), Math.PI * ambS));
  // 太阳（投影）+ 轮廓光（不投影）：Blender 太阳强度 = 辐照度，和 three 平行光强度同一约定
  const sun = calls.sun, rim = calls.rim;
  const sunL = new THREE.DirectionalLight(new THREE.Color().setRGB(...sun.col, THREE.LinearSRGBColorSpace), sun.e * (K.sun ?? 1.0));
  const sd = toL(sun.az, sun.el);
  const ctr = new THREE.Vector3(0, 3.0, 0);
  sunL.position.copy(ctr).addScaledVector(sd, 60);
  sunL.target.position.copy(ctr);
  sunL.castShadow = true;
  const ss = cfg.shadow || 4096;
  sunL.shadow.mapSize.set(ss, ss);
  const sc = sunL.shadow.camera;
  sc.left = -24; sc.right = 24; sc.top = 20; sc.bottom = -20; sc.near = 20; sc.far = 110;
  sunL.shadow.bias = -0.0004;
  sunL.shadow.normalBias = 0.015;
  sunL.shadow.radius = 2.0;
  scene.add(sunL, sunL.target);
  const rimL = new THREE.DirectionalLight(new THREE.Color().setRGB(...rim.col, THREE.LinearSRGBColorSpace), rim.e * (K.rim ?? 1.0));
  rimL.position.copy(toL(rim.az, rim.el)).multiplyScalar(50);
  scene.add(rimL);
  // 两盏大面光（灯塔照明，不投影）：Blender 面光功率 P → 辐亮度 P / (π·面积)
  for (const fl of sceneMeta.flood) {
    const L = fl.e / (Math.PI * fl.size * fl.size) * (K.flood ?? 1.0);
    const a = new THREE.RectAreaLight(0xfff7eb, L, fl.size, fl.size);
    a.color.setRGB(1.0, 0.97, 0.92, THREE.LinearSRGBColorSpace);
    a.position.set(fl.x, fl.y, fl.z);
    a.lookAt(fl.x, fl.y, 0);
    scene.add(a);
  }
  // 人物专用灯（Blender 灯光链接：只照人）——写进人物材质的着色器里
  const chars = calls.char_lights.map(c => ({ dir: toL(c.az, c.el), col: new THREE.Vector3(...c.col).multiplyScalar(c.e * (K.char ?? 1.0)) }));
  // 天空
  const sky = new THREE.Mesh(new THREE.SphereGeometry(350, 48, 24), skyMaterial(calls.world));
  sky.renderOrder = -10;
  sky.frustumCulled = false;
  scene.add(sky);
  S.sky = sky;
  // 网格
  const texCache = {};
  S.slots = [];
  S.imgMats = [];
  const shared = {};
  for (const ob of sceneMeta.objects) {
    const meshes = [];
    for (const g of ob.groups) {
      const m = g.mat;
      let mat, lit = false;
      if (m.kind === 'vc') { const k = 'vc|' + m.rough + '|' + m.spec + '|' + m.emis; mat = shared[k] ||= litMaterial(m); lit = true; }
      else if (m.kind === 'vox') { mat = ob.dynamic ? litMaterial(m, { chars }) : litMaterial(m, { chars }); lit = true; }
      else if (m.kind === 'ball') { mat = shared.ball ||= litMaterial(m); lit = true; }
      else if (m.kind === 'outline') { mat = shared.outline ||= basicVC(1.0, THREE.FrontSide); }
      else if (m.kind === 'glow') { mat = shared['glow' + m.strength] ||= basicVC(m.strength, THREE.DoubleSide); }
      else if (m.kind === 'image') {
        texCache[m.path] ||= await loadTex(m.path);
        mat = imageMaterial(m, texCache[m.path]);
        if (m.tint) S.imgMats.push(mat);
      }
      else if (m.kind === 'ring') { mat = ringMaterial(); }
      else if (m.kind === 'blob') { mat = blobMaterial(); }
      else { console.warn('未知材质', m.kind); continue; }
      const mesh = new THREE.Mesh(geomFrom(sceneBin, g), mat);
      mesh.castShadow = lit && ob.shadow;
      mesh.receiveShadow = lit;
      mesh.userData.kind = m.kind;
      if (m.kind === 'ring' || m.kind === 'blob') mesh.renderOrder = 2;
      if (m.kind === 'image' && m.alpha) mesh.renderOrder = 1;
      mesh.matrixAutoUpdate = false;
      if (!ob.dynamic) m4from12(ob.matrix, 0, mesh.matrix);
      else mesh.frustumCulled = false;
      scene.add(mesh);
      meshes.push(mesh);
    }
    if (ob.dynamic) S.slots[ob.slot] = meshes;
  }
  // 镜头 + 后期
  const cam = new THREE.PerspectiveCamera(30, W / H, 0.2, 400);
  cam.up.set(0, 0, 1);
  S.cam = cam;
  const rt = new THREE.WebGLRenderTarget(W, H, { type: THREE.HalfFloatType, samples: cfg.msaa ?? 4 });
  const comp = new EffectComposer(R, rt);
  comp.setPixelRatio(1);
  comp.setSize(W, H);
  comp.addPass(new RenderPass(scene, cam));
  const pc = sceneMeta.pr.comp;
  if (cfg.dof !== false) {
    S.bokeh = new BokehPass(scene, cam, { focus: 10.0, aperture: 0.0, maxblur: 0.01 });
    comp.addPass(S.bokeh);
  }
  if (pc.glare > 0 && cfg.bloom !== false) {
    S.bloom = new UnrealBloomPass(new THREE.Vector2(W, H), pc.glare * (K.bloom ?? 0.3), K.bloomRadius ?? 0.35, pc.thr);
    comp.addPass(S.bloom);
  }
  const fin = new ShaderPass(FinalShader);
  fin.uniforms.gain.value.set(...pc.gain);
  fin.uniforms.sat.value = pc.sat;
  fin.uniforms.vig.value = pc.vignette;
  fin.uniforms.res.value.set(W, H);
  comp.addPass(fin);
  S.comp = comp;
  // 信息栏
  S.ctx = out.getContext('2d', { alpha: false, desynchronized: false, willReadFrequently: false });
  S.overlay = new Overlay(S.ctx, W, H, fmeta.match, base, sceneMeta);
  await S.overlay.load();
  // 预热（编译着色器）
  R.compile(scene, cam);
  return { frames: fmeta.n, ms: performance.now() - t0, objects: sceneMeta.objects.length };
};

// ------------------------------------------------------------------------------------------- 一帧
const _M = new THREE.Matrix4();
function applyFrame(r) {
  const fm = S.fmeta, A = S.F, st = fm.stride, o0 = r * st;
  const cam = S.cam;
  // 镜头
  cam.position.set(A[o0], A[o0 + 1], A[o0 + 2]);
  cam.lookAt(A[o0 + 3], A[o0 + 4], A[o0 + 5]);
  const lens = A[o0 + 6];
  const hf = 2 * Math.atan(36.0 / 2 / lens);
  cam.fov = 2 * Math.atan(Math.tan(hf / 2) * S.H / S.W) / deg;
  cam.updateProjectionMatrix();
  cam.updateMatrixWorld();
  S.sky.position.copy(cam.position);
  S.sky.updateMatrix();
  // 景深：Blender 光圈 f/N、焦距 lens（毫米）→ BokehPass 的 aperture（经验换算，只在庆祝 / 回放明显）
  if (S.bokeh) {
    const fst = A[o0 + 7], foc = A[o0 + 8];
    const u = S.bokeh.uniforms;
    u.focus.value = foc;
    u.aperture.value = fst < 10 ? (S.cfg.dofK ?? 0.0015) * (lens / 30) / fst : 0.0;
    u.maxblur.value = 0.012;
    S.bokeh.enabled = fst < 10;
  }
  // 围板闪色
  for (const m of S.imgMats) {
    m.userData.u.uTint.value.set(A[o0 + 9], A[o0 + 10], A[o0 + 11]);
    m.userData.u.uFac.value = A[o0 + 12];
    m.userData.u.uStrength.value = A[o0 + 13];
  }
  // 会动的物体
  let o = o0 + fm.hdr;
  for (let k = 0; k < fm.ndyn; k++) {
    const meshes = S.slots[k];
    const vis = A[o + 16] > 0.5;
    if (meshes) {
      m4from12(A, o, _M);
      for (const me of meshes) {
        me.visible = vis;
        if (!vis) continue;
        me.matrix.copy(_M);
        me.matrixWorldNeedsUpdate = true;
        const kind = me.userData.kind;
        if (kind === 'ring') {
          me.material.color.setRGB(A[o + 12] * 2.2, A[o + 13] * 2.2, A[o + 14] * 2.2, THREE.LinearSRGBColorSpace);
          me.material.opacity = A[o + 15];
        } else if (kind === 'blob') {
          me.material.uniforms.uA.value = A[o + 15];
        } else if (kind === 'vox') {
          me.material.userData.u.uObj.value.set(A[o + 12], A[o + 13], A[o + 14], A[o + 15]);
        }
      }
    }
    o += 17;
  }
  const pl = [];
  for (let p = 0; p < 4; p++) {
    pl.push({ x: A[o], y: A[o + 1], dz: A[o + 2], phys: [A[o + 3], A[o + 4]], toe: { footA: [A[o + 5], A[o + 6], A[o + 7]], footB: [A[o + 8], A[o + 9], A[o + 10]] },
              exact: { footA: A[o + 11] > 0.5, footB: A[o + 12] > 0.5 } });
    o += fm.pl;
  }
  const c = { loc: [A[o0], A[o0 + 1], A[o0 + 2]], tgt: [A[o0 + 3], A[o0 + 4], A[o0 + 5]], lens };
  return { cam: c, pl, ball: [A[o0 + 14], A[o0 + 15]] };
}

function drawFrame(r) {
  const st = applyFrame(r);
  S.comp.render();
  const ctx = S.ctx;
  ctx.drawImage(S.R.domElement, 0, 0);
  const f = S.fmeta.frames[r];
  S.overlay.draw(f, st, S.fmeta.idx[r]);
}
window.drawFrame = (r) => { drawFrame(r); return true; };

window.still = async (r, type = 'image/png', q = 0.95) => {
  drawFrame(r);
  const out = document.getElementById('out');
  return out.toDataURL(type, q);
};

// 只要 3D 层（对比用）：不叠信息栏
window.still3d = async (r) => {
  const st = applyFrame(r);
  S.comp.render();
  S.ctx.drawImage(S.R.domElement, 0, 0);
  return document.getElementById('out').toDataURL('image/png');
};

// ------------------------------------------------------------------------------------------- 编码（WebCodecs H.264）
function b64(u8) {
  let s = '';
  const CH = 0x8000;
  for (let i = 0; i < u8.length; i += CH) s += String.fromCharCode.apply(null, u8.subarray(i, i + CH));
  return btoa(s);
}

window.encStart = async (opt) => {
  S.chunks = [];
  S.encErr = null;
  S.encT = { render: 0, encode: 0, n: 0 };
  S.maxFps = opt.maxFps || 0;
  S.encStart = performance.now();
  S.encCount = 0;
  const config = {
    codec: opt.codec || 'avc1.640033', width: S.W, height: S.H, bitrate: opt.bitrate || 20e6, framerate: 30,
    hardwareAcceleration: opt.hw || 'prefer-hardware', avc: { format: 'annexb' }, latencyMode: 'quality', bitrateMode: 'variable',
  };
  const sup = await VideoEncoder.isConfigSupported(config);
  if (!sup.supported) throw new Error('编码配置不支持 ' + JSON.stringify(config));
  S.enc = new VideoEncoder({
    output: (chunk) => { const b = new Uint8Array(chunk.byteLength); chunk.copyTo(b); S.chunks.push(b); },
    error: (e) => { S.encErr = String(e); },
  });
  S.enc.configure(config);
  return sup.config;
};

window.encRange = async (a, b) => {
  const out = document.getElementById('out');
  for (let r = a; r < b; r++) {
    const t0 = performance.now();
    drawFrame(r);
    const t1 = performance.now();
    const vf = new VideoFrame(out, { timestamp: Math.round(r * 1e6 / 30), duration: Math.round(1e6 / 30) });
    S.enc.encode(vf, { keyFrame: r % 60 === 0 });
    vf.close();
    while (S.enc.encodeQueueSize > 6) await new Promise(res => setTimeout(res, 1));
    S.encT.render += t1 - t0; S.encT.encode += performance.now() - t1; S.encT.n++;
    S.encCount++;
    if (S.maxFps > 0) {        // 限速：给用户留显卡
      const ahead = S.encStart + S.encCount * 1000 / S.maxFps - performance.now();
      if (ahead > 1) await new Promise(res => setTimeout(res, ahead));
    }
    if (S.encErr) throw new Error(S.encErr);
  }
  return window.encTake();
};

window.encTake = () => {
  if (!S.chunks.length) return '';
  let n = 0;
  for (const c of S.chunks) n += c.length;
  const u = new Uint8Array(n);
  let o = 0;
  for (const c of S.chunks) { u.set(c, o); o += c.length; }
  S.chunks = [];
  return b64(u);
};

window.encFinish = async () => {
  await S.enc.flush();
  const s = window.encTake();
  S.enc.close();
  return { data: s, t: S.encT };
};
