// 一局实时对局：座位可以是真人，也可以是任何一份参赛程序。裁判每秒 30 步，画面跟屏幕刷新率走。
// 节奏：第 k 步一走完，马上把第 k+1 步的观察发给各家程序（各自在 Worker 里算，通常不到 1 毫秒）；到了下一步的时间点再读真人的按键、一起交给裁判。
// 所以真人的按键总是"最后一刻"才读，从按下到生效平均半步（17 毫秒），最多一步。
import { Bot, Engine, type World } from './engine';
import type { View, Info } from './view';
import type { Input } from './input';
import { BOX, S, RAW, type Feel } from './engine';

export interface Seat { bot?: string; skill?: number; info: Info }
export interface Tally { dealt: number; hits: number; combo: number; dodged: number; blocked: number }

export class Match {
  world!: World; private lines: string[] = []; private pending = 0; private bots: (Bot | null)[] = []; private acc = 0; private tail = 0; private dead = false;
  running = false; paused = false; speed = 1; me = -1; tally: Tally = { dealt: 0, hits: 0, combo: 0, dodged: 0, blocked: 0 };
  onOver: (w: World) => void = () => {}; onDodge: () => void = () => {};
  /** 真人倒下的那一刻（组队时队友还在打） */
  onDown: () => void = () => {};
  private atk = new Map<number, { s: number; seen: World | null; hit: boolean; done: boolean }>();
  botMs = 0; stalls = 0;
  constructor(readonly eng: Engine, readonly view: View, readonly input: Input | null, readonly seats: Seat[], readonly feel: Feel = RAW) { this.me = seats.findIndex(s => !s.bot); }

  /** 返回 false = 还没载完就被换掉了 */
  async start(map: string, seed: number, cfg?: string) { try { return await this.load(map, seed, cfg); } catch (e) { if (this.dead) return false; throw e; } }
  private async load(map: string, seed: number, cfg = 'MODE=0 N=2') {
    const E = this.eng, n = this.seats.length;
    E.start(cfg, map, this.seats.map(s => s.info.name), seed);
    const heads = this.seats.map((_, i) => E.header(i));
    this.bots = this.seats.map(s => (s.bot ? new Bot(s.bot) : null));
    const sk = await Promise.all(this.bots.map((b, i) => (b ? b.hello(heads[i]) : Promise.resolve(this.seats[i].skill ?? 0))));
    if (this.dead) return false;
    const line = E.skills(sk);
    await Promise.all(this.bots.map(b => b?.ready(line)));
    if (this.dead) return false;
    this.world = E.world(); this.lines = Array(n).fill('0 0 0 0');
    this.view.feel = this.feel;
    await this.view.setup(this.world, this.seats.map(s => s.info), () => !this.dead);
    if (this.dead) return false;
    this.input?.reset();
    this.ask();
    return true;
  }
  private ask() {
    this.pending = 0;
    this.bots.forEach((b, i) => {
      if (!b || this.world.p[i].hp <= 0) return;
      this.pending++;
      void b.step(this.eng.obs(i)).then(l => { if (this.dead) return; this.lines[i] = l; this.pending--; this.botMs = Math.max(this.botMs * 0.98, b.ms); });
    });
  }
  private step() {
    const w = this.world, E = this.eng, me = this.me;
    this.seats.forEach((s, i) => { if (s.bot) E.act(i, this.lines[i]); else if (this.input) E.act(i, this.input.line(w, i)); });
    const ev = E.step(), nw = this.world = E.world();
    this.view.model.push(nw, ev);
    if (me >= 0) {
      this.input?.after(w.p[me], nw.p[me]);
      if (w.p[me].hp > 0 && nw.p[me].hp <= 0 && !nw.over) this.onDown();
      for (const e of ev) { if (e.k === 'HIT' && e.v[0] === me && nw.p[e.v[1]].team !== nw.p[me].team) { this.tally.dealt += e.v[3]; this.tally.hits++; this.tally.combo = Math.max(this.tally.combo, nw.p[e.v[1]].combo); } if (e.k === 'THROW' && e.v[0] === me) { this.tally.dealt += e.v[2]; this.tally.hits++; } if (e.k === 'BLOCK' && e.v[1] === me) this.tally.blocked++; }
      this.ghostHit(nw);
    }
    this.view.onStep(ev);
    if (nw.over) { this.tail = 0; this.onOver(nw); } else this.ask();
  }
  /** 对手这一招打空了，而且判定框正好盖着它出招那一步看见的你（0.2 秒以前的位置）：它打的是你的旧影子 */
  private ghostHit(w: World) {
    const me = this.me, m = w.p[me], H = this.view.model.worlds, t = H.length - 1;
    w.p.forEach((q, i) => {
      if (i === me || q.team === m.team) return;
      const b0 = BOX[q.st], bx = b0 && [b0[0], b0[1] * this.feel.reach, b0[2], b0[3]], cur = this.atk.get(i);
      if (!bx) { this.atk.delete(i); return; }
      let a = cur;
      if (!a || q.f === 2) { a = { s: t - 1, seen: H[Math.max(0, t - 1 - this.feel.delay)], hit: false, done: false }; this.atk.set(i, a); }
      if (a.done || q.hit || q.st === S.THROW) { a.done = a.done || !!q.hit; return; }
      const s0 = { 2: 4, 3: 4, 4: 6, 5: 10, 6: 6, 7: 3, 8: 7, 9: 5 }[q.st as 2] ?? 4;
      if (q.f !== s0 + 2) return;
      a.done = true;
      const over = (px: number, py: number) => { const l = q.face > 0 ? q.x + bx[0] : q.x - bx[1], r = q.face > 0 ? q.x + bx[1] : q.x - bx[0]; return px + 350 >= l && px - 350 <= r && py + 1800 >= q.y + bx[2] && py <= q.y + bx[3]; };
      const g = a.seen!.p[me];
      if (over(g.x, g.y) && !over(m.x, m.y) && Math.abs(g.x - m.x) + Math.abs(g.y - m.y) > 600) { this.tally.dodged++; this.onDodge(); }
    });
  }

  /** 每一画面帧调一次 */
  tick(dt: number) {
    const V = this.view; dt = Math.min(dt, 0.1);
    if (this.paused) { V.render(this.g(), 0); return; }
    if (this.running && !this.world.over) {
      if (V.freeze > 0) { V.freeze -= dt; this.acc = Math.min(0.75, this.acc + dt * 18); if (V.freeze < 0) V.freeze = 0; }
      else {
        this.acc += dt * 30 * this.speed;
        while (this.acc >= 1) {
          if (this.pending > 0) { this.acc = 1; this.stalls++; break; }
          this.acc -= 1; this.step();
          if (V.freeze > 0 || this.world.over) break;
        }
      }
    } else if (this.world.over) {
      if (V.freeze > 0) V.freeze -= dt;
      else this.tail += dt * 30 * (this.world.reason === 2 ? 1 : this.tail < 16 ? 0.35 : 1);      // 最后一击慢放
    }
    V.render(this.g(), dt);
  }
  private g() { const n = this.view.model.steps; return n ? n - 1 + Math.min(0.999, this.world.over ? 0.999 : this.acc) + this.tail : 0; }
  stop() { this.dead = true; this.running = false; this.bots.forEach(b => b?.stop()); }
}
