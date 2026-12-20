// 裁判（engine.wasm = 比赛引擎 fight.hpp 原样）的外壳 + 选手程序的 Worker。
// 一步的节奏和正式比赛一样：先把这一步的观察发给每个程序，收齐回复才走这一步，所以程序算得慢只会让画面等一下，不会少算。
import { genUrl, loadModule, type EmModule } from '../../common/wasm';

export const ST = ['idle', 'guard', 'l1', 'l2', 'l3', 'heavy', 'upper', 'airl', 'airh', 'slam', 'land', 'throw', 'throwing', 'thrown', 'dash', 'hit', 'airhit', 'down', 'getup', 'gstun', 'break', 'skill', 'super', 'locked', 'pulled', 'counter', 'burst', 'ko', 'jumpsq'];
export const S = { IDLE: 0, GUARD: 1, L1: 2, L2: 3, L3: 4, HEAVY: 5, UPPER: 6, AIRL: 7, AIRH: 8, SLAM: 9, LAND: 10, THROW: 11, THROWING: 12, THROWN: 13, DASH: 14, HIT: 15, AIRHIT: 16, DOWN: 17, GETUP: 18, GSTUN: 19, BREAK: 20, SKILL: 21, SUPER: 22, LOCKED: 23, PULLED: 24, COUNTER: 25, BURST: 26, KO: 27, JUMPSQ: 28 } as const;
export const A = { NONE: 0, LIGHT: 1, HEAVY: 2, GUARD: 3, THROW: 4, DASH: 5, SKILL: 6, SUPER: 7, BURST: 8 } as const;
export const SKILL_CN = ['瞬身', '气功波', '架势反击', '突进斩', '锁链', '地雷'];
/** 招式的 起手 / 判定 / 收招（招式表 MOVE 行，正式参数）。下标 = 招式号 */
export const MV: [number, number, number][] = [[4, 2, 10], [4, 2, 11], [6, 3, 14], [10, 3, 18], [6, 4, 20], [3, 4, 6], [7, 3, 12], [5, 99, 12], [4, 1, 18], [5, 1, 6], [7, 1, 12], [2, 30, 14], [8, 10, 14], [6, 12, 14], [6, 1, 8], [10, 24, 12], [10, 18, 16], [2, 40, 16], [8, 12, 14], [8, 14, 16], [10, 18, 16]];
/** 近身招的判定框（身前 x0..x1，脚底以上 y0..y1，毫米） */
export const BOX: Record<number, [number, number, number, number]> = { 2: [200, 950, 500, 1600], 3: [200, 1000, 500, 1600], 4: [200, 1100, 300, 1600], 5: [200, 1300, 400, 1700], 6: [100, 1100, 600, 2900], 7: [100, 900, -300, 1400], 8: [100, 1100, -300, 1500], 9: [-200, 800, -700, 800], 11: [0, 1100, -300, 1800] };
/** 一局的"场上规矩"：出手远近、程序看你慢几步。画面（伸手多长、青色影子隔多久）和旧影子判定都照它来 */
export interface Feel { reach: number; delay: number }
export const RAW: Feel = { reach: 1, delay: 6 };
/** 真人上手时的手感（裁判源码没动，开局时当参数传进去，双方一样）。原参数是给程序打的：轻拳够不到一米，走路一秒六米，人玩着又慢又够不着。
 *  "快" = 走、跳、冲刺都更利索，出手远一半，气涨得快；一套连招第 4 下就倒地，不会被连到死 */
const K = 1.5, r = (n: number) => Math.round(n * K);
const FAST = `WALK_V=330 BACK_V=260 AIR_V=310 AIR_ACC=80 GRAV=44 JUMP_V=530 JUMP2_V=470 JUMP_PRE=1 JUMP_LAND=1 DASH_V=560 DASH_CD=16 EN_TICK=9 EN_HIT=140 COMBO_MAX=4 SCALE_STEP=20 ` +
  `THROW.x1=1500 SLAM.x1=1100 L1.x1=${r(950)} L2.x1=${r(1000)} L3.x1=${r(1100)} HEAVY.x1=${r(1300)} UPPER.x1=${r(1100)} AIRL.x1=${r(900)} AIRH.x1=${r(1100)}`;
export type Level = 'easy' | 'normal' | 'raw';
export const LEVELS: { id: Level; name: string; note: string; team: string }[] = [
  { id: 'easy', name: '轻松', note: '你当 Boss，血厚一大截，它反应慢半拍', team: '你们三个血都厚一倍，它反应慢半拍' },
  { id: 'normal', name: '正常', note: '你血厚，它反应慢半拍', team: '你们三个血厚一点，它反应慢半拍' },
  { id: 'raw', name: '硬碰硬', note: '跟比赛一模一样，谁也不让谁', team: '跟片里一模一样，谁也不让谁' },
];
// 最多 15：有几份程序的历史只开了十六步的格子（gptfish），Helium 慢到 18 步会越界崩掉
const DELAY: Record<Level, number> = { easy: 15, normal: 14, raw: 6 };
export const feelOf = (l: Level): Feel => (l === 'raw' ? RAW : { reach: K, delay: DELAY[l] });
/** 单挑时你的血是它的百分之几。关卡顺序跟片子走（GPT-6.3 压轴），可 DeepSeek 比它更克乱按的人，所以这两关单独调，打起来一关比一关难 */
const PCT: Record<string, [easy: number, normal: number]> = { deepseek: [500, 430], gptnormal: [240, 160] };
/** 单挑：你坐 0 号 */
export const duelCfg = (l: Level, opp = '') => l === 'raw' ? 'MODE=0 N=2' : `MODE=2 N=2 TEAMS=0,1 BOSS=0 BOSS_PCT=${(PCT[opp] || [300, 250])[l === 'easy' ? 0 : 1]} DELAY=${DELAY[l]} ${FAST}`;
/** 上山：三个人打一个 Boss，Boss 三千血；轻松、正常档给你们三个加血 */
export const climbCfg = (l: Level, boss: number) => { const hp = l === 'raw' ? 1000 : l === 'easy' ? 2000 : 1500; return `MODE=2 N=4 BOSS=${boss} HP=${hp} BOSS_PCT=${300000 / hp} ` + (l === 'raw' ? '' : `DELAY=${DELAY[l]} ${FAST}`); };
export const ST_MV: Record<number, number> = { 2: 0, 3: 1, 4: 2, 5: 3, 6: 4, 7: 5, 8: 6, 9: 7, 11: 8 };

export interface PState { x: number; y: number; vx: number; vy: number; face: number; st: number; f: number; len: number; hp: number; en: number; gd: number; dcd: number; scd: number; inv: number; plat: number; combo: number; jumps: number; sub: number; hit: number; tprot: number; jt: number; kd: number; aux: number; aux2: number; skill: number; lk: number; tg: number; invul: number; maxhp: number; team: number }
export interface OState { kind: number; owner: number; x: number; y: number; vx: number; vy: number; age: number; arg: number }
export interface World { t: number; n: number; over: boolean; winner: number; winnerTeam: number; reason: number; lo: number; hi: number; W: number; H: number; mode: number; boss: number; p: PState[]; o: OState[] }
const PF = ['x', 'y', 'vx', 'vy', 'face', 'st', 'f', 'len', 'hp', 'en', 'gd', 'dcd', 'scd', 'inv', 'plat', 'combo', 'jumps', 'sub', 'hit', 'tprot', 'jt', 'dropk', 'dropt', 'kd', 'aux', 'aux2', 'skill', 'lk', 'tg', 'invul', 'maxhp', 'team'];
export interface Ev { t: number; k: string; v: number[]; text?: string }

export class Engine {
  private constructor(private M: EmModule) {}
  static async load() { return new Engine(await loadModule(genUrl('ep15/wasm/engine.mjs'))); }
  private s(fn: string, ...a: (string | number)[]): string {
    const ps: number[] = [];
    const r = this.M['_' + fn](...a.map(x => { if (typeof x === 'number') return x; const p = this.M.stringToNewUTF8(x); ps.push(p); return p; }));
    ps.forEach(p => this.M._free(p));
    return typeof r === 'number' && r ? this.M.UTF8ToString(r) : '';
  }
  start(cfg: string, map: string, names: string[], seed: number) { const e = this.s('fe_new', cfg, map, names.join('\n'), seed); if (e) throw new Error(e); }
  header(seat: number) { return this.s('fe_header', seat, 10, 1000); }
  skills(sk: number[]) { const a = [...sk]; while (a.length < 6) a.push(0); return this.s('fe_skills', ...a); }
  obs(seat: number) { return this.s('fe_obs', seat); }
  act(seat: number, line: string) { const p = this.M.stringToNewUTF8(line); this.M._fe_act(seat, p); this.M._free(p); }
  step(): Ev[] {
    this.M._fe_step();
    const out: Ev[] = [];
    for (const l of this.s('fe_events').split('\n')) {
      const q = l.split(' ');
      if (q[0] === 'E') out.push({ t: +q[1], k: q[2], v: q.slice(3).map(Number) });
      else if (q[0] === 'X_SAY') out.push({ t: +q[1], k: 'SAY', v: [+q[2], +q[4]], text: q.slice(5).join(' ') });
    }
    return out;
  }
  world(): World {
    const h = (this.M.HEAP32 as Int32Array), b = this.M._fe_state() >> 2, g = (i: number) => h[b + i], n = g(1), no = g(2);
    const p: PState[] = [];
    for (let i = 0; i < n; i++) { const q: any = {}; for (let k = 0; k < 32; k++) q[PF[k]] = g(16 + i * 32 + k); p.push(q); }
    const o: OState[] = [];
    for (let i = 0; i < no; i++) { const c = 16 + 6 * 32 + i * 8; o.push({ kind: g(c), owner: g(c + 1), x: g(c + 2), y: g(c + 3), vx: g(c + 4), vy: g(c + 5), age: g(c + 6), arg: g(c + 7) }); }
    return { t: g(0), n, over: !!g(3), winner: g(4), winnerTeam: g(5), reason: g(6), lo: g(7), hi: g(8), W: g(9), H: g(10), mode: g(11), boss: g(12), p, o };
  }
  digest() { return this.s('fe_digest'); }
}

/** 一个选手程序 = 一个 Worker，每局新开（全局变量从头开始，和比赛时每局重新启动程序一样） */
export class Bot {
  private w = new Worker(new URL('./bot-worker.ts', import.meta.url), { type: 'module' });
  private wait: ((v: any) => void) | null = null;
  ms = 0; dead = false;
  constructor(readonly id: string) {
    this.w.onmessage = e => { const f = this.wait; this.wait = null; f?.(e.data); };
    this.w.onerror = e => { this.dead = true; const f = this.wait; this.wait = null; f?.({ err: e.message }); };
  }
  private ask(m: any): Promise<any> { return new Promise(r => { this.wait = r; this.w.postMessage(m); }); }
  async hello(header: string): Promise<number> { const r = await this.ask({ k: 'hello', url: genUrl(`ep15/wasm/${this.id}.mjs`), text: header }); if (r.err) throw new Error(r.err); return r.v; }
  async ready(sk: string) { const r = await this.ask({ k: 'ready', text: sk }); if (r.err) throw new Error(r.err); }
  async step(obs: string): Promise<string> { if (this.dead) return '0 0 0 0'; const r = await this.ask({ k: 'step', text: obs }); if (r.err) { this.dead = true; return '0 0 0 0'; } this.ms = r.ms; return r.v; }
  stop() { this.w.terminate(); this.dead = true; this.wait?.({ err: 'stopped' }); this.wait = null; }
}
