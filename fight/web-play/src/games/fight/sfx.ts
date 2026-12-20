// 音效：全部现场合成，不下载文件。拳脚、格挡、锁链的配方照正片 src/sfx13.py（低频下坠的正弦 + 低通过的噪声，厚、不尖），大招和瞬身另加。
const LS = 'ep15_sfx';
let on = (() => { try { return localStorage.getItem(LS) !== '0'; } catch { return true; } })();
let ctx: AudioContext | null = null, master: GainNode;
const bank = new Map<string, AudioBuffer>();

type Gen = (t: number, n: () => number, dt: number) => number;
/** 一段声音 = 每个采样点算一次；n() 是低通过的噪声 */
function make(name: string, dur: number, alpha: number, g: () => Gen): AudioBuffer {
  const hit = bank.get(name); if (hit) return hit;
  const sr = ctx!.sampleRate, N = Math.round(sr * dur), b = ctx!.createBuffer(1, N, sr), d = b.getChannelData(0), f = g();
  let acc = 0; const noise = () => (acc += alpha * ((Math.random() * 2 - 1) * 2.2 - acc));
  for (let i = 0; i < N; i++) { const t = i / sr; d[i] = Math.tanh(f(t, noise, 1 / sr) * 1.3) * Math.min(1, i / (0.002 * sr)) * Math.min(1, (N - i) / (0.01 * sr)); }
  bank.set(name, b); return b;
}
const ex = (t: number, tau: number) => Math.exp(-t / tau), TAU = Math.PI * 2;
/** 下坠的低频"咚" */
const drop = (f0: number, f1: number, k: number) => { let ph = 0; return (t: number, dt: number) => { ph += TAU * (f1 + (f0 - f1) * ex(t, k)) * dt; return Math.sin(ph); }; };
const punch = (f0: number, f1: number, body: number, crack: number, ck: number): (() => Gen) => () => { const d = drop(f0, f1, 0.042); return (t, n, dt) => d(t, dt) * ex(t, body) * 0.95 + n() * ex(t, crack) * ck; };
const BANK: Record<string, [number, number, () => Gen, number]> = {
  light: [0.15, 0.42, punch(190, 62, 0.04, 0.014, 0.75), 0.75],
  kick: [0.2, 0.34, punch(165, 50, 0.06, 0.02, 0.8), 0.85],
  heavy: [0.34, 0.28, punch(150, 36, 0.1, 0.032, 1), 1],
  slam: [0.45, 0.2, punch(120, 30, 0.15, 0.06, 0.8), 1],
  thud: [0.22, 0.16, punch(110, 42, 0.06, 0.03, 0.5), 0.5],
  ko: [0.9, 0.2, () => { const d = drop(140, 24, 0.1); return (t, n, dt) => d(t, dt) * ex(t, 0.28) + n() * ex(t, 0.06) * 0.9 + Math.sin(TAU * 38 * t) * ex(t, 0.4) * 0.6; }, 1],
  boom: [0.7, 0.14, () => { const d = drop(110, 28, 0.08); return (t, n, dt) => d(t, dt) * ex(t, 0.18) * 0.9 + n() * ex(t, 0.16) * 1.1; }, 0.95],
  block: [0.16, 0.5, () => (t, n) => (Math.sin(TAU * 420 * t) * 0.45 + Math.sin(TAU * 810 * t) * 0.3 + Math.sin(TAU * 1320 * t) * 0.16) * ex(t, 0.035) + n() * ex(t, 0.006) * 0.5, 0.6],
  break: [0.5, 0.5, () => (t, n) => (Math.sin(TAU * 610 * t) + Math.sin(TAU * 940 * t) * 0.6 + Math.sin(TAU * 1490 * t) * 0.4) * ex(t, 0.09) * 0.45 + n() * ex(t, 0.05) * 0.8, 0.8],
  counter: [0.5, 0.5, () => (t, n) => (Math.sin(TAU * 980 * t) * 0.5 + Math.sin(TAU * 1480 * t) * 0.4 + Math.sin(TAU * 2470 * t) * 0.2) * ex(t, 0.13) + n() * ex(t, 0.01) * 0.5, 0.65],
  dash: [0.2, 0.16, () => (t, n) => n() * Math.sin(Math.PI * t / 0.2) ** 1.6 * 1.1, 0.5],
  whiff: [0.14, 0.22, () => (t, n) => n() * Math.sin(Math.PI * t / 0.14) ** 2, 0.22],
  jump: [0.12, 0.12, () => (t, n) => n() * Math.sin(Math.PI * t / 0.12) ** 1.5, 0.3],
  blink: [0.28, 0.3, () => { const d = drop(900, 120, 0.06); return (t, n, dt) => n() * ex(t, 0.07) * 0.9 + d(t, dt) * ex(t, 0.05) * 0.25; }, 0.55],
  chain: [0.26, 0.6, () => (t, n) => (Math.sin(TAU * 1680 * t) * 0.3 + Math.sin(TAU * 2640 * t) * 0.2 + n() * 0.35) * (0.25 + 0.75 * +(Math.sin(TAU * 46 * t) > 0.6)) * ex(t, 0.12), 0.45],
  catch: [0.28, 0.5, () => (t) => (Math.sin(TAU * 740 * t) * 0.42 + Math.sin(TAU * 1420 * t) * 0.3 + Math.sin(TAU * 2380 * t) * 0.18) * ex(t, 0.08), 0.6],
  wave: [0.4, 0.3, () => { const d = drop(220, 620, 0.12); return (t, n, dt) => d(t, dt) * ex(t, 0.12) * 0.5 + n() * ex(t, 0.1) * 0.7; }, 0.6],
  beam: [0.75, 0.3, () => { let p = 0; return (t, n, dt) => { p += TAU * (95 + 30 * Math.sin(t * 40)) * dt; return (Math.sign(Math.sin(p)) * 0.25 + n() * 0.8) * Math.min(1, t / 0.03) * Math.min(1, (0.75 - t) / 0.2); }; }, 0.6],
  super: [0.75, 0.3, () => { let p = 0; return (t, n, dt) => { p += TAU * (90 + 520 * t * t) * dt; return Math.sin(p) * 0.45 * Math.min(1, t / 0.1) * ex(Math.max(0, t - 0.42), 0.08) + Math.sin(TAU * 1180 * t) * ex(t, 0.2) * 0.22 + n() * 0.25 * Math.min(1, t / 0.3) * ex(Math.max(0, t - 0.4), 0.05); }; }, 0.7],
  go: [0.9, 0.4, () => (t) => (Math.sin(TAU * 196 * t) * 0.5 + Math.sin(TAU * 294 * t) * 0.35 + Math.sin(TAU * 523 * t) * 0.2 + Math.sin(TAU * 790 * t) * 0.12) * ex(t, 0.25), 0.7],
  win: [1.1, 0.4, () => (t) => [0, 0.11, 0.22, 0.36].reduce((s, d, i) => s + (t > d ? Math.sin(TAU * [392, 494, 587, 784][i] * (t - d)) * ex(t - d, 0.22) * 0.35 : 0), 0), 0.6],
  lose: [0.9, 0.4, () => (t) => [0, 0.18, 0.36].reduce((s, d, i) => s + (t > d ? Math.sin(TAU * [330, 277, 220][i] * (t - d)) * ex(t - d, 0.25) * 0.35 : 0), 0), 0.5],
  dodge: [0.3, 0.4, () => (t) => (Math.sin(TAU * 880 * t) * 0.3 + Math.sin(TAU * 1320 * t) * 0.3) * ex(t, 0.09), 0.35],
  no: [0.12, 0.4, () => (t) => Math.sin(TAU * 160 * t) * ex(t, 0.05), 0.35],
};
const HITS: Record<string, string[]> = { light: ['light'], kick: ['kick'], heavy: ['heavy'], launcher: ['kick', 'dash'], smash: ['slam'], throw: ['heavy'], wave: ['heavy'], boom: ['boom'], super: ['kick'], beam: ['light'] };
const last = new Map<string, number>();

export const sfx = {
  get on() { return on; },
  /** 选人、首屏背景那种没人在看的对局：不出声 */
  hush: false,
  set(v: boolean) { on = v; try { localStorage.setItem(LS, v ? '1' : '0'); } catch { /* 无痕模式 */ } if (v) this.resume(); },
  /** 浏览器要先有一次按键 / 点击才让出声：开打那一下调 */
  resume() {
    try {
      if (!ctx) {
        ctx = new AudioContext({ latencyHint: 'interactive' }); master = ctx.createGain(); master.gain.value = 0.5;
        const c = ctx.createDynamicsCompressor(); c.threshold.value = -14; c.ratio.value = 4; c.attack.value = 0.002; c.release.value = 0.12; master.connect(c); c.connect(ctx.destination);
        for (const k in BANK) make(k, BANK[k][0], BANK[k][1], BANK[k][2]);
      }
      if (ctx.state === 'suspended') void ctx.resume();
    } catch { ctx = null; }
  },
  play(name: string, pan = 0, vol = 1) {
    if (!on || sfx.hush || !ctx || ctx.state !== 'running' || !BANK[name]) return;
    const now = ctx.currentTime; if (now - (last.get(name) || 0) < 0.03) return; last.set(name, now);
    const s = ctx.createBufferSource(); s.buffer = bank.get(name)!; s.playbackRate.value = 0.94 + Math.random() * 0.12;
    const g = ctx.createGain(); g.gain.value = BANK[name][3] * vol; const p = ctx.createStereoPanner(); p.pan.value = pan; s.connect(g); g.connect(p); p.connect(master); s.start();
  },
  hit(kind: string, pan = 0) { for (const k of HITS[kind] || ['light']) this.play(k, pan); },
  block(pan = 0) { this.play('block', pan); },
};
