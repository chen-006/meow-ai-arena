// 放映：一局的逐步局面（回放 = 把按键原样喂给裁判重算；看程序对打 = 当场算，边算边放）按时间轴放，能慢放、能拖、能一步一步走。
import { Engine, Bot, RAW, type World, type Ev } from './engine';
import { Model } from './model';
import type { Arena } from './arena';
import type { Info } from './view';

/** 回放文件（scripts/data/ep15.mjs 从比赛回放转来）：开局条件 + 每步按键 + 台词 */
export interface ReplayFile { id: string; map: string; cfg: string; seed: number; ids: string[]; skills: number[]; acts: string[]; says: [number, number, number, string][]; digest: string }
const NUL = '0 0 0 0';
/** 一步按键压成两位十六进制：左右、上下、朝向各三种，动作九种 */
export const unpack = (h: string) => { const v = parseInt(h, 16); return `${v % 3 - 1} ${Math.floor(v / 3) % 3 - 1} ${Math.floor(v / 27)} ${Math.floor(v / 9) % 3 - 1}`; };

export class Show {
  model!: Model; w0!: World; done = false; dead = false; infos: Info[] = [];
  private bots: Bot[] = [];
  constructor(private eng: Engine) {}
  /** 回放：一口气重算完（一千八百步几十毫秒） */
  replay(f: ReplayFile, map: string, infos: Info[], plats: [number, number, number][]) {
    const E = this.eng, n = f.ids.length; this.infos = infos;
    E.start(f.cfg, map, f.ids, f.seed); E.skills(f.skills); this.w0 = E.world(); this.model = new Model(this.w0, plats);
    const T = f.acts[0].length / 2;
    for (let t = 0; t < T; t++) {
      for (let i = 0; i < n; i++) E.act(i, unpack(f.acts[i].substr(t * 2, 2)));
      const ev = E.step(); for (const s of f.says) if (s[0] === t) ev.push({ t, k: 'SAY', v: [s[1], s[2]], text: s[3] });
      this.model.push(E.world(), ev);
    }
    this.done = true;
    return E.digest() === f.digest;
  }
  /** 当场算：每家一个 Worker，能算多快算多快；model 一步步变长，放映那边跟着放 */
  async live(ids: string[], cfg: string, map: string, seed: number, infos: Info[], plats: [number, number, number][]) {
    const E = this.eng; this.infos = infos; E.start(cfg, map, infos.map(i => i.name), seed);
    const heads = ids.map((_, i) => E.header(i)); this.bots = ids.map(id => new Bot(id));
    const sk = await Promise.all(this.bots.map((b, i) => b.hello(heads[i]))); if (this.dead) return;
    const line = E.skills(sk); await Promise.all(this.bots.map(b => b.ready(line))); if (this.dead) return;
    this.w0 = E.world(); this.model = new Model(this.w0, plats);
    void (async () => {
      let w = this.w0;
      while (!w.over && !this.dead) {
        const L = await Promise.all(this.bots.map((b, i) => (w.p[i].hp > 0 ? b.step(E.obs(i)) : NUL))); if (this.dead) return;
        L.forEach((l, i) => E.act(i, l)); const ev = E.step(); w = E.world(); this.model.push(w, ev);
      }
      this.done = true; this.bots.forEach(b => b.stop());
    })();
  }
  stop() { this.dead = true; this.bots.forEach(b => b.stop()); }
  /** 时间轴上的记号：倒下、大招、重的一下 */
  marks(): { s: number; k: string; who: number }[] {
    const out: { s: number; k: string; who: number }[] = [];
    this.model.events.forEach((ev: Ev[], s) => { for (const e of ev) if (e.k === 'KO') out.push({ s, k: 'ko', who: e.v[0] }); else if (e.k === 'SUPER') out.push({ s, k: 'super', who: e.v[0] }); });
    return out;
  }
}

/** 放映机 */
export class Projector {
  show: Show | null = null; g = 0; speed = 1; playing = false; onTick: () => void = () => {}; onEnd: () => void = () => {}; private ended = false;
  static readonly TAIL = 78;
  constructor(readonly a: Arena) { a.frame = dt => this.tick(dt); }
  async load(s: Show, at = 0) {
    const V = this.a.view; V.feel = RAW; this.playing = false;
    await V.setup(s.w0, s.infos, () => !s.dead, s.model); if (s.dead) return false;
    this.show = s; this.seek(at); return true;
  }
  get len() { return this.show?.model ? this.show.model.steps : 0; }
  get end() { return this.len + (this.show?.done ? Projector.TAIL : 0); }
  seek(g: number) { if (!this.show) return; this.g = Math.max(0, Math.min(g, this.end - 0.01)); this.ended = false; this.a.view.jump(this.g); this.a.view.render(this.g, 0); this.onTick(); }
  private tick(dt: number) {
    const s = this.show, V = this.a.view; if (!s || !V.model || V.model !== s.model) return false;
    if (!this.playing) { V.render(this.g, 0); return false; }
    V.stopK = this.speed >= 1 ? 1 / this.speed : 1;
    if (V.freeze > 0) V.freeze -= dt * Math.max(this.speed, 0.35);
    else {
      let left = dt * 30 * this.speed; const N = s.model.steps; if (this.g > N) left *= this.g < N + 16 && s.model.worlds[N].reason !== 2 ? 0.35 : 1;
      while (left > 0) {
        const lim = s.done ? this.end : N - 1.01; if (this.g >= lim) { if (s.done && !this.ended) { this.ended = true; this.playing = false; this.onEnd(); } break; }
        const next = Math.floor(this.g) + 1, d = Math.min(left, next - this.g, lim - this.g); this.g += d; left -= d;
        if (this.g >= next - 1e-6 || V.cur < Math.floor(this.g)) { const k = Math.floor(this.g + 1e-6); if (k < N && V.cur < k) { V.onStep(s.model.events[k], false, k); if (V.freeze > 0) { this.g = k + Math.min(0.5, 0.5); break; } } }
      }
    }
    V.render(this.g, dt * (this.speed < 1 ? Math.max(0.35, this.speed) : 1)); this.onTick(); return true;
  }
}
