// 真人操控：键盘、手柄、触屏 → 每一步一行 "MX MY ACT FACE"，和程序交给裁判的是同一种东西，规则一个字没改。
// 人吃亏的地方由这一层补：
//   1) 裁判不排队按键（出招途中按的键直接丢），这里把最后一次按键记住 8 步（约 0.27 秒），轮到能接的那一步再交，连段不用掐帧；
//   2) 朝向自动对着最近的对手（往远处跑时朝跑的方向，跑得快）；
//   3) 空格一个键管两件事：平时是冲刺，挨打时是替身；按住 J 打中了自动往下接。
import { A, S, type World, type PState } from './engine';

export interface Pad { l: boolean; r: boolean; u: boolean; d: boolean; guard: boolean; light: boolean }
type Btn = 'light' | 'heavy' | 'throw' | 'skill' | 'super' | 'dash' | 'jump';
const KEYS: Record<string, keyof Pad | Btn> = {
  KeyA: 'l', KeyD: 'r', KeyW: 'jump', KeyS: 'd', ArrowLeft: 'l', ArrowRight: 'r', ArrowUp: 'jump', ArrowDown: 'd',
  KeyJ: 'light', KeyK: 'heavy', KeyL: 'guard', KeyU: 'throw', KeyI: 'skill', KeyO: 'super', Space: 'dash', ShiftLeft: 'dash',
  KeyZ: 'light', KeyX: 'heavy', KeyC: 'guard', KeyV: 'throw', KeyB: 'skill', KeyN: 'super',
};
const KEEP = 8;

export class Input {
  held = new Set<string>(); private buf: { b: Btn; t: number } | null = null; private jumpT = -99; private dropT = 0; private step = 0;
  touch: Partial<Pad> = {}; private padPrev: boolean[] = []; private pad: Partial<Pad> = {}; padOn = false;
  /** 按了但用不了的原因（能量不够、冷却中），页面拿去提示 */
  onDeny: (why: string) => void = () => {};
  onAny: () => void = () => {};
  enabled = true;
  /** 这一局出手有多远（毫米，身前），贴身辅助用 */
  reach = 950; assist = true;
  private kd = (e: KeyboardEvent) => {
    if (e.ctrlKey || e.metaKey || e.altKey || (e.target as HTMLElement)?.closest?.('input,select,textarea')) return;
    const k = KEYS[e.code]; if (!k || !this.enabled) return;
    e.preventDefault(); if (e.repeat) return;
    this.held.add(e.code); this.onAny();
    if (!['l', 'r', 'd', 'guard'].includes(k)) this.press(k as Btn);
  };
  private ku = (e: KeyboardEvent) => { this.held.delete(e.code); };
  private blur = () => { this.held.clear(); this.buf = null; };
  constructor() { addEventListener('keydown', this.kd); addEventListener('keyup', this.ku); addEventListener('blur', this.blur); }
  dispose() { removeEventListener('keydown', this.kd); removeEventListener('keyup', this.ku); removeEventListener('blur', this.blur); }
  reset() { this.buf = null; this.jumpT = -99; this.step = 0; this.dropT = 0; }
  press(b: Btn) { this.onAny(); if (b === 'jump') this.jumpT = this.step; else this.buf = { b, t: this.step }; }
  private on(k: string) { for (const c of this.held) if (KEYS[c] === k) return true; return !!(this.touch as any)[k] || !!(this.pad as any)[k]; }

  /** 手柄：每一画面帧读一次（浏览器没有手柄按键事件）。标准布局：A 跳、X 轻、Y 重、B 投、LB / LT 防、RB 冲刺、RT 技能、RT+Y 或右摇杆按下 大招 */
  poll() {
    const g = [...(navigator.getGamepads?.() || [])].find(p => p && p.connected && p.buttons.length >= 12);
    this.padOn = !!g; if (!g || !this.enabled) { this.pad = {}; return; }
    const b = g.buttons.map(x => x.pressed || x.value > 0.4), ax = g.axes[0] || 0, ay = g.axes[1] || 0, p = this.padPrev, hit = (i: number) => b[i] && !p[i];
    this.pad = { l: b[14] || ax < -0.4, r: b[15] || ax > 0.4, d: b[13] || ay > 0.55, guard: b[4] || b[6], light: b[2] };
    if (hit(0) || hit(12)) this.press('jump'); if (hit(2)) this.press('light'); if (hit(3)) this.press(b[7] ? 'super' : 'heavy'); if (hit(1)) this.press('throw'); if (hit(5)) this.press('dash'); if (hit(7)) this.press('skill'); if (hit(11) || hit(10)) this.press('super');
    this.padPrev = b;
  }

  /** 这一步交给裁判的一行 */
  line(w: World, me: number): string {
    const p = w.p[me]; this.step = w.t; let foe: PState | null = null, bd = 1e9;
    for (const [j, q] of w.p.entries()) if (j !== me && q.team !== p.team && q.hp > 0) { const d = Math.abs(q.x - p.x) + Math.abs(q.y - p.y); if (d < bd) { bd = d; foe = q; } }
    const mx = (this.on('r') ? 1 : 0) - (this.on('l') ? 1 : 0), down = this.on('d'), ground = p.plat >= -1, idle = p.st === S.IDLE || p.st === S.GUARD;
    const to = foe ? Math.sign(foe.x - p.x) || p.face : p.face;
    const face = mx && mx !== to && bd > 4500 ? mx : to;
    if (this.buf && w.t - this.buf.t > KEEP) this.buf = null;
    const out = (act: number, my = 0, x = mx, f = face) => `${x} ${my} ${act} ${f}`;
    let b = this.buf?.b;
    const hurt = p.st === S.HIT || p.st === S.AIRHIT || p.st === S.PULLED;
    if (!b && this.on('light') && (p.st === S.L1 || p.st === S.L2) && p.hit) b = 'light';          // 按住 J：打中 / 被挡了就接着打
    if (b === 'dash' && hurt) { if (p.en < 1000) { this.deny('替身要 1 格能量'); return out(0); } return out(A.BURST); }
    if (b === 'skill' || b === 'super') {
      const need = b === 'skill' ? 1000 : 3000, air = !ground && !(b === 'skill' ? [0, 1, 4, 5] : [0, 4]).includes(p.skill);
      if (p.en < need) { this.deny(b === 'skill' ? '技能要 1 格能量' : '大招要攒满 3 格能量'); b = undefined; } else if (air && (idle || p.jt > 8)) { this.deny('这一招只能站在地上放'); b = undefined; } else if (b === 'skill' && p.scd > KEEP) { this.deny('技能还在冷却'); b = undefined; }
    }
    if (b === 'dash' && p.dcd > KEEP) { this.deny('冲刺还在冷却'); b = undefined; }
    if (b === 'dash' && !ground) b = undefined;
    if (this.assist && foe && idle && ground && (b === 'light' || b === 'heavy')) {
      const far = Math.abs(foe.x - p.x) - 350, up = foe.y - p.y, r = b === 'light' ? this.reach : this.reach * 1.35;
      if (up > 900 && up < 2600 && far < this.reach * 1.1) return `${mx} 1 ${A.HEAVY} ${to}`;                      // 人在头顶：上勾拳
      if (Math.abs(up) < 900 && far > r - 80 && far < r + 1500 && mx !== -to) { if (this.buf) this.buf.t = Math.max(this.buf.t, w.t - KEEP + 2); return out(0, 0, to, to); }       // 差一步：先迈过去
    }
    if (b) {
      const act = { light: A.LIGHT, heavy: A.HEAVY, throw: A.THROW, skill: A.SKILL, super: A.SUPER, dash: A.DASH, jump: 0 }[b];
      if (b === 'heavy') return out(act, ground ? (down || w.t - this.jumpT <= 1 ? 1 : 0) : down ? -1 : 0);
      return out(act);
    }
    if (w.t - this.jumpT <= 6) { if (p.st === S.GUARD || (p.st === S.IDLE && (ground || !p.jumps)) || p.st === S.UPPER) return out(0, 1); }
    if (this.on('guard') && ground) return out(A.GUARD);
    this.dropT = down && p.plat >= 0 && idle ? this.dropT + 1 : 0;                                   // 平台上按住"下"两步才落，给"下 + 重"留时间
    return out(0, this.dropT > 2 ? -1 : 0);
  }
  private deny(why: string) { this.buf = null; this.onDeny(why); }
  /** 这一步走完：按键已经变成动作了就从记忆里划掉 */
  after(a: PState, b: PState) {
    const started = b.f === 2 && (b.st !== a.st || a.f > 2) && b.st !== S.HIT && b.st !== S.AIRHIT;
    if (this.buf && started && [S.L1, S.L2, S.L3, S.HEAVY, S.UPPER, S.AIRL, S.AIRH, S.SLAM, S.THROW, S.DASH, S.SKILL, S.SUPER, S.BURST].includes(b.st as any)) this.buf = null;
    if (b.st === S.JUMPSQ || (b.jumps && !a.jumps) || (a.st === S.UPPER && b.st !== S.UPPER && b.plat === -2)) this.jumpT = -99;
  }
}
