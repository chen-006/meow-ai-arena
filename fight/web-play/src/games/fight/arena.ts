// 场子：首页背景、单挑、上山、看它们打、回放共用的壳。管三件事：换场地、主循环、画质自己调。
import './fight.css';
import { genUrl } from '../../common/wasm';
import { View } from './view';
import { TIERS, type Quality } from './stage';

export const coarse = matchMedia('(pointer: coarse)').matches;
export const hashArgs = () => Object.fromEntries(location.hash.slice(1).split('&').filter(Boolean).map(x => { const i = x.indexOf('='); return i < 0 ? [x, ''] : [x.slice(0, i), decodeURIComponent(x.slice(i + 1))]; })) as Record<string, string>;
const maps = new Map<string, Promise<string>>();
export const mapText = (id: string) => { if (!maps.has(id)) maps.set(id, fetch(genUrl(`ep15/maps/${id}.txt`)).then(r => r.text())); return maps.get(id)!; };

export class Arena {
  view!: View; map = ''; fps = 0;
  /** 每一画面帧调一次；返回 false = 这一帧没在动（不拿来算帧率） */
  frame: (dt: number) => boolean = () => false;
  /** 背景用：画面稳了以后只跑 30 帧，别白占显卡 */
  lazy = false; visible = true;
  private tier = -1; private busy: Promise<void> = Promise.resolve();
  constructor(readonly el: HTMLElement, readonly o: { echoOf?: number[]; focus?: number } = {}) { requestAnimationFrame(this.loop); }

  /** 换场地：同一张图什么都不做；换图就整个舞台重建 */
  async use(map: string) {
    const job = this.busy.then(async () => {
      if (this.map === map && this.view) return;
      const h = hashArgs(), old = this.view, q: Quality = (h.q as Quality) || (coarse ? 'low' : 'high');
      if (old) { this.tier = old.stage.tier; (this as any).view = undefined; old.dispose(); }
      const v = await View.mount(this.el, { quality: q, map, ...this.o });
      if (h.tier != null) v.stage.setTier(+h.tier); else if (this.tier > v.stage.tier) v.stage.setTier(this.tier);
      this.map = map; this.view = v; this.good = 0;
    });
    this.busy = job.catch(() => {});
    return job;
  }

  private last = performance.now(); private n = 0; private t0 = 0; private good = 0; private bad = 0; private ups = 0; private skip = false;
  private loop = (now: number) => {
    requestAnimationFrame(this.loop);
    if (!this.view || document.hidden || !this.visible) { this.last = now; this.n = 0; this.t0 = now; return; }
    if (this.lazy && this.good >= 3) { this.skip = !this.skip; if (this.skip) return; }
    const dt = (now - this.last) / 1000; this.last = now;
    const live = this.frame(Math.min(dt, 0.1));
    if (dt > 0.25 || !live) { this.n = 0; this.t0 = now; return; }
    if (++this.n < 36) return;
    const f = 36000 / (now - this.t0); this.n = 0; this.t0 = now; this.fps = f;
    if (this.lazy && this.good >= 3) return;
    // 连着两回（各大半秒）不到 50 帧才降一档画质，降到顺为止；后来一直很顺就试着升回一档，最多试两次（别的程序抢完显卡，画面能回来）
    const S = this.view.stage; if (hashArgs().tier != null) return;
    if (f >= 50) { this.good++; this.bad = 0; if (this.good > 24 && this.ups < 2 && S.tier > S.tier0) { this.ups++; this.good = 0; S.setTier(S.tier - 1); this.t0 = performance.now(); } }
    else { this.good = 0; if (++this.bad >= 2 && S.tier < TIERS.length - 1) { this.bad = 0; S.setTier(S.tier + 1); this.t0 = performance.now(); } }
  };
}

/** 盖在画面上的"正在载入 / 出错" */
export function veil(box: HTMLElement) {
  const e = document.createElement('div'); e.className = 'fg-veil'; box.append(e);
  return { show(t: string, spin = true) { e.hidden = false; e.innerHTML = (spin ? '<span class="spinner"></span>' : '') + `<span>${t}</span>`; }, hide() { e.hidden = true; }, el: e };
}
