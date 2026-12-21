// 第 15 集 · 看它们打（watch.html）和片里那几局（replay.html）。两页一个壳：上面画面，下面放映条和清单。
// 看它们打：单挑、四人混战、三打一，挑好人当场算，用比赛原参数；能随时拖回去慢放。链接带 #m=duel&b=deepseek,kimi&s=种子 可以分享。
// 回放：scripts/data/ep15-import.mjs 那张单子，按键原样交给裁判重算，和比赛记录逐步一致。
import { siteChrome } from '../../common/site';
import { esc, copyText } from '../../common/ui';
import { genUrl } from '../../common/wasm';
import { Engine, SKILL_CN } from './engine';
import { Arena, hashArgs, mapText, veil as mkVeil } from './arena';
import { Projector, Show, type ReplayFile } from './theater';
import { transport } from './theater-ui';
import { RIVALS, LIST, MAP_CN, fullName, infoOf } from './roster';
import { repCard } from './rep-card';
import { sfx } from './sfx';
import { loadData } from './data';
import type { Info } from './view';

type Kind = 'duel' | 'ffa' | 'climb';
const KINDS: Record<Kind, { name: string; n: number; note: string; maps: string[]; def: string[] }> = {
  duel: { name: '单挑', n: 2, note: '一千血对一千血，六十秒', maps: ['dojo', 'rooftop'], def: ['deepseek', 'neon'] },
  ffa: { name: '四人混战', n: 4, note: '各打各的，站到最后的赢', maps: ['arena4', 'temple4', 'harbor4'], def: ['deepseek', 'neon', 'opus', 'doubao'] },
  climb: { name: '三打一', n: 4, note: '前三位一队，第四位是三千血的 Boss', maps: ['crown6'], def: ['opus56', 'helium', 'deepseek', 'gptfull'] },
};
const cfgOf = (k: Kind) => (k === 'duel' ? 'MODE=0 N=2' : k === 'ffa' ? 'MODE=1 N=4' : 'MODE=2 N=4 BOSS=3 BOSS_PCT=300');
/** 混战里同一个造型可能站着两位：名字写全 */
const infos = (ids: string[]): Info[] => ids.map(id => (RIVALS[id] ? { ...infoOf(id), name: ids.filter(x => RIVALS[x]?.name === RIVALS[id].name).length > 1 ? fullName(RIVALS[id]) : RIVALS[id].name } : { name: '强档陪练', char: 'demo_blue', color: '#8a8f98' }));

async function shell(tab: 'watch' | 'replay') {
  siteChrome('ep15'); document.body.classList.add('fg-body', 'fg-theater');
  const main = document.createElement('main'); main.className = 'fg-page';
  main.innerHTML = `<div class="fg-wrap"><div class="fg-view" id="v"><div class="fg-stage" id="s"></div></div></div><div class="fg-list" id="under"></div>`;
  const foot = document.querySelector('.mw-footer'); if (foot) foot.before(main); else document.body.append(main);
  const box = main.querySelector<HTMLElement>('#v')!, under = main.querySelector<HTMLElement>('#under')!, veil = mkVeil(box), top = () => { const y = box.getBoundingClientRect().top + scrollY; if (y > 0 && !document.fullscreenElement) box.style.setProperty('--fg-top', Math.round(y) + 'px'); }; top(); addEventListener('resize', top);
  const arena = new Arena(main.querySelector<HTMLElement>('#s')!, { echoOf: [0, 1, 2, 3] }), P = new Projector(arena), T = transport(box, arena, P); veil.show(tab === 'watch' ? '正在搭场子…' : '正在翻录像…');
  let eng: Engine; try { eng = await Engine.load(); } catch (e: any) { veil.show('裁判没载入成功：' + esc(e.message || e), false); throw e; }
  (window as any).__fg = { arena, P, get view() { return arena.view; }, get fps() { return arena.fps; } };
  return { box, under, veil, arena, P, T, eng };
}

// ================================================================ 片里那几局
export async function startReplay() {
  const { box, under, veil, arena, P, T, eng } = await shell('replay'), D = await loadData(), L = D.replays;
  let cur = '', sid = 0;
  const cap = document.createElement('div'); cap.className = 'fg-cap'; box.append(cap);
  const draw = () => { under.innerHTML = `<h1>片里那几局</h1><p>按键原样交给裁判重算，跟比赛记录一步不差。空格暂停，左右键一步一步走，1～4 换速度。</p>${[...new Set(L.map(r => r.sec))].map(s => `<section><h2>${s}</h2><div class="fg-reps">${L.filter(r => r.sec === s).map(r => repCard(r, r.id === cur)).join('')}</div></section>`).join('')}`; };
  async function open(id: string) {
    const r = L.find(x => x.id === id) || L[0], my = ++sid; cur = r.id; draw(); P.show = null; veil.show(`${r.title}…`); document.title = `${r.title} · 武林大会 · AI 算法对抗大赛`;
    try {
      const [f] = await Promise.all([fetch(genUrl(`ep15/replays/${r.id}.json`)).then(x => x.json()) as Promise<ReplayFile>, arena.use(r.map)]), text = await mapText(r.map); if (my !== sid) return;
      const s = new Show(eng), same = s.replay(f, text, infos(f.ids), arena.view.stage.meta.platforms); if (!same) console.warn('重算的结尾和比赛记录对不上', r.id);
      if (!(await P.load(s)) || my !== sid) return; T.reset(); T.speed(1); veil.hide(); cap.innerHTML = `<b>${esc(r.title)}</b><span>${esc(r.desc)}</span>`; cap.classList.add('on'); setTimeout(() => { if (my === sid) cap.classList.remove('on'); }, 4200);
      if (r.at) P.seek(r.at); P.playing = true;
    } catch (e: any) { veil.show('这局没放起来：' + esc(e.message || e), false); }
  }
  P.onEnd = () => {};
  under.addEventListener('click', e => { const a = (e.target as HTMLElement).closest<HTMLAnchorElement>('a[data-r]'); if (!a) return; e.preventDefault(); history.replaceState(null, '', '#' + a.dataset.r); scrollTo({ top: 0, behavior: 'smooth' }); void open(a.dataset.r!); });
  addEventListener('hashchange', () => void open(location.hash.slice(1).split('&')[0]));
  await open(location.hash.slice(1).split('&')[0]);
}

// ================================================================ 看它们打
export async function startWatch() {
  const { box, under, veil, arena, P, T, eng } = await shell('watch');
  const h = hashArgs(); let kind: Kind = (h.m as Kind) in KINDS ? (h.m as Kind) : 'duel', map = '', slot = 0, sid = 0, show: Show | null = null;
  const picks: Record<Kind, string[]> = { duel: [...KINDS.duel.def], ffa: [...KINDS.ffa.def], climb: [...KINDS.climb.def] };
  const given = (h.b || '').split(',').filter(x => RIVALS[x]); if (given.length === KINDS[kind].n) picks[kind] = given;
  map = KINDS[kind].maps.includes(h.map) ? h.map : KINDS[kind].maps[0];
  const panel = document.createElement('div'); panel.className = 'fg-panel fg-menu fg-cast'; box.append(panel);
  const ids = () => picks[kind];
  P.onEnd = () => { if (panel.hidden) end.hidden = false; else void backdrop(); };
  const end = document.createElement('div'); end.className = 'fg-ends'; end.hidden = true; end.innerHTML = `<button data-e="again">换个开局再打</button><button data-e="menu">换人</button><button data-e="link">复制这一局的链接</button>`; box.append(end);
  end.onclick = e => { const a = (e.target as HTMLElement).closest<HTMLElement>('button')?.dataset.e; if (!a) return; if (a === 'link') { void copyText(location.href).then(() => { (end.querySelector('[data-e=link]') as HTMLElement).textContent = '已复制'; }); return; } end.hidden = true; if (a === 'again') void run(); else menu(); };
  function menu() {
    const K = KINDS[kind]; box.classList.add('picking'); panel.hidden = false; sfx.hush = true; end.hidden = true;
    panel.innerHTML = `<header><div><h1>看它们打</h1><p>${K.note}。比赛原来的规矩，当场算给你看。</p></div><nav class="fg-tabs">${(Object.keys(KINDS) as Kind[]).map(k => `<button type="button" data-kind="${k}" aria-pressed="${k === kind}">${KINDS[k].name}</button>`).join('')}</nav></header>
      <div class="fg-slots n${K.n}">${ids().map((id, i) => { const r = RIVALS[id]; return `${kind === 'duel' && i === 1 || kind === 'climb' && i === 3 ? '<em>对</em>' : ''}<button type="button" data-slot="${i}" aria-pressed="${i === slot}" style="--c:${r.color}"><img src="${r.avatar}" alt=""><span><b>${fullName(r)}</b><small>${kind === 'climb' && i === 3 ? 'Boss · ' : ''}${SKILL_CN[r.skill]}</small></span></button>`; }).join('')}</div>
      <div class="fg-pool">${LIST.map(r => `<button type="button" data-p="${r.id}" style="--c:${r.color}" aria-pressed="${ids()[slot] === r.id}" title="${esc(r.line)}"><img src="${r.avatar}" alt=""><b>${fullName(r)}</b></button>`).join('')}</div>
      <footer><button type="button" class="fg-go" data-go>开打<kbd>回车</kbd></button><button type="button" data-rnd>随便来一桌</button>${K.maps.length > 1 ? `<span class="fg-maps">${K.maps.map(m => `<button type="button" data-map="${m}" aria-pressed="${m === map}">${MAP_CN[m]}</button>`).join('')}</span>` : ''}</footer>`;
    panel.style.zoom = ''; if (box.clientWidth > 820 && innerHeight > 520) { const k = box.clientHeight * 0.95 / panel.scrollHeight; if (k < 1) panel.style.zoom = String(Math.max(0.6, k)); }
  }
  /** 还没挑好：背景里先放一局 */
  async function backdrop() {
    const my = ++sid, s = show = new Show(eng);
    try {
      await arena.use('dojo');
      const text = await mapText('dojo');
      if (my !== sid || s.dead) return;
      const bots = ['glm', 'deepseek'];
      await s.live(bots, cfgOf('duel'), text, 1 + Math.floor(Math.random() * 999999), infos(bots), arena.view.stage.meta.platforms);
      if (my !== sid || s.dead || !(await P.load(s)) || my !== sid) return;
      T.reset();
      P.playing = true;
    } catch (e: any) {
      // 点开打会主动停止背景局，包括仍在加载的 Worker。
      if (my === sid && !s.dead) {
        s.stop();
        veil.show('预览加载失败：' + esc(e.message || e), false);
      }
    }
  }
  async function run(seed = 1 + Math.floor(Math.random() * 999999)) {
    const my = ++sid, list = [...ids()], k = kind; show?.stop(); P.show = null; panel.hidden = true; sfx.hush = false; sfx.resume(); box.classList.remove('picking'); veil.show(`${list.map(i => RIVALS[i].name).join('、')} 正在上场…`);
    history.replaceState(null, '', `#m=${k}&b=${list.join(',')}&map=${map}&s=${seed}`);
    try {
      await arena.use(map); if (my !== sid) return; const s = show = new Show(eng); await s.live(list, cfgOf(k), await mapText(map), seed, infos(list), arena.view.stage.meta.platforms); if (my !== sid || s.dead) return;
      if (!(await P.load(s)) || my !== sid) return; T.reset(); veil.hide(); P.playing = true;
    } catch (e: any) { if (my === sid) veil.show('没打起来：' + esc(e.message || e), false); }
  }
  const more = document.createElement('button'); more.className = 'fg-recast'; more.textContent = '换人'; more.onclick = () => { end.hidden = true; menu(); }; box.append(more);
  const rnd = () => { const pool = [...LIST].sort(() => Math.random() - 0.5).map(r => r.id); picks[kind] = kind === 'climb' ? [...pool.filter(x => !x.startsWith('gpt')).slice(0, 3), Math.random() < 0.5 ? 'gptnormal' : 'gptfull'] : pool.slice(0, KINDS[kind].n); };
  panel.onclick = e => {
    const b = (e.target as HTMLElement).closest<HTMLElement>('button'); if (!b) return; const d = b.dataset;
    if (d.kind) { kind = d.kind as Kind; slot = 0; map = KINDS[kind].maps[0]; menu(); } else if (d.slot) { slot = +d.slot; menu(); } else if (d.p) { ids()[slot] = d.p; slot = (slot + 1) % KINDS[kind].n; menu(); } else if (d.map) { map = d.map; menu(); } else if (d.rnd != null) { rnd(); menu(); } else if (d.go != null) { end.hidden = true; void run(); }
  };
  addEventListener('keydown', e => { if (e.code === 'Enter' && !panel.hidden) { e.preventDefault(); end.hidden = true; void run(); } });
  under.innerHTML = `<h1>当场算，不是录像</h1><p>每份程序在你的浏览器里各跑各的，裁判和比赛用的是同一份。有几家拿时钟掐“想多久”，所以同一个开局，这次和上次可能打得不一样；片里那几局想看原样的，去 <a href="replay.html">片里那几局</a>。</p>`;
  if (given.length === KINDS[kind].n) await run(+h.s || undefined);
  else { await arena.use('dojo'); veil.hide(); menu(); await backdrop(); }
}
