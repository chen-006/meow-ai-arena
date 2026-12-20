// 期页首屏背景：道场里两份程序按比赛原参数真打，一局接一局。滚出视野就停，画面稳了只跑 30 帧。
import { Engine } from './engine';
import { Arena, mapText } from './arena';
import { Match } from './match';
import { infoOf } from './roster';
import { sfx } from './sfx';
const PAIRS = [['deepseek', 'kimi'], ['gptnormal', 'deepseek'], ['glm', 'neon'], ['opus56', 'doubao'], ['helium', 'opus']];
export async function startHero(el: HTMLElement, hero: HTMLElement) {
  sfx.hush = true;
  const a = new Arena(el, {}), [eng] = await Promise.all([Engine.load(), a.use('dojo')]); a.lazy = true; a.view.aside = true;
  let m: Match | null = null, k = Math.floor(Math.random() * PAIRS.length);
  const next = async () => {
    m?.stop(); const x = new Match(eng, a.view, null, PAIRS[k++ % PAIRS.length].map(p => ({ bot: p, info: infoOf(p) })));
    if (!(await x.start(await mapText('dojo'), 1 + Math.floor(Math.random() * 1e6), 'MODE=0 N=2'))) return; m = x; x.running = true; x.onOver = () => setTimeout(() => void next(), 5200);
  };
  await next(); a.frame = dt => { m?.tick(dt); return !!m?.running; };
  hero.classList.add('on'); new IntersectionObserver(e => { a.visible = e[0].isIntersecting; }).observe(hero); addEventListener('pagehide', () => m?.stop());
}
