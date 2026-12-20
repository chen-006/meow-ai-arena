// 第 15 集 · 自己打：单挑（道场，四关 + 另外十六位）和上山（王冠庭院，顶替一位去打 Boss）。
// 没开打时背景里几份程序按比赛原参数真打。#climb 直接进上山；#opp= 指定对手；#skill= #lv= 同理。
import { siteChrome } from '../../common/site';
import { Engine, SKILL_CN, LEVELS, duelCfg, climbCfg, feelOf, type Level } from './engine';
import { Match, type Seat } from './match';
import { Input } from './input';
import { Arena, coarse, hashArgs, mapText, veil as mkVeil } from './arena';
import { sfx } from './sfx';
import { RIVALS, LADDER, OTHERS, LOOKS, SKILLS, YOU, fullName, infoOf, CLIMBS } from './roster';

const LS = 'ep15_play';
interface Save { opp: string; skill: number; echo: boolean; beat: string[]; slow: boolean; lv: Level; look: string; climb: string; peak: string[] }
const save: Save = { opp: LADDER[0], skill: 4, echo: true, beat: [], slow: false, lv: 'normal', look: 'demo_blue', climb: 'b2', peak: [] };
try { Object.assign(save, JSON.parse(localStorage.getItem(LS) || '{}')); } catch { /* 无痕模式 */ }
const store = () => { try { localStorage.setItem(LS, JSON.stringify(save)); } catch { /* 无痕模式 */ } };
type Page = 'main' | 'more' | 'look';
type Gate = 'front' | 'boss';

export async function startFight() {
  siteChrome('ep15'); document.body.classList.add('fg-body');
  const hash = hashArgs(), main = document.createElement('main'); main.className = 'fg-page';
  main.innerHTML = `<div class="fg-wrap"><div class="fg-view" id="v" tabindex="-1"><div class="fg-stage" id="s"></div></div></div><div class="fg-under" id="under"></div>`;
  const foot = document.querySelector('.mw-footer'); if (foot) foot.before(main); else document.body.append(main);
  const box = main.querySelector<HTMLElement>('#v')!, under = main.querySelector<HTMLElement>('#under')!, veil = mkVeil(box);
  const top = () => { const y = box.getBoundingClientRect().top + scrollY; if (y > 0 && !document.fullscreenElement) box.style.setProperty('--fg-top', Math.round(y) + 'px'); }; top(); addEventListener('resize', top);
  if (RIVALS[save.opp] == null) save.opp = LADDER[0];
  if (RIVALS[hash.opp]) save.opp = hash.opp;
  if (hash.skill) save.skill = +hash.skill % 6;
  if (LEVELS.some(x => x.id === hash.lv)) save.lv = hash.lv as Level;
  if (!LEVELS.some(x => x.id === save.lv)) save.lv = 'normal';
  if (!CLIMBS.some(c => c.id === save.climb)) save.climb = 'b2';
  if (CLIMBS.some(c => c.id === hash.climb)) save.climb = hash.climb;
  let climb = hash.climb != null, gate: Gate = 'front', page: Page = 'main', losses = 0, sid = 0, mode: 'menu' | 'fight' | 'over' = 'menu';
  let match: Match | null = null, loading: Match | null = null, eng: Engine;
  const arena = new Arena(main.querySelector<HTMLElement>('#s')!, { echoOf: [0], focus: 0 }), input = new Input(); input.enabled = false;
  const V = () => arena.view;
  veil.show(climb ? '正在搭王冠庭院…' : '正在搭道场…');
  try { [eng] = await Promise.all([Engine.load(), arena.use(climb ? 'crown6' : 'dojo')]); } catch (e: any) { veil.show(`3D 画面没起来（可能是浏览器不支持 WebGL2）：${String(e.message || e)}`, false); return; }

  const el = (cls: string) => { const d = document.createElement('div'); d.className = cls; box.append(d); return d; };
  const panel = el('fg-panel'), tools = el('fg-tools'), tip = el('fg-tip');
  let tipH = 0; const toast = (t: string, cls = '') => { tip.textContent = t; tip.className = 'fg-tip on ' + cls; clearTimeout(tipH); tipH = window.setTimeout(() => tip.classList.remove('on'), 1300); };
  input.onDeny = w => { toast(w); sfx.play('no'); };
  const look = () => LOOKS.find(x => x.char === save.look) || LOOKS[0];
  const me = (): Seat => ({ skill: save.skill, info: { name: '你', char: look().char, color: YOU.color, avatar: look().avatar, human: true } });
  const team = () => CLIMBS.find(c => c.id === save.climb)!;

  // ---------------------------------------------------------------- 对局
  async function begin(map: string, m: () => Match, cfg: string, id: number) {
    if (arena.map !== map) { veil.show(map === 'crown6' ? '正在上山…' : '正在搭道场…'); await arena.use(map); V().echoOn = save.echo; }
    const text = await mapText(map);
    if (id !== sid) return null;
    const x = loading = m(); if (!(await x.start(text, 1 + Math.floor(Math.random() * 1e9), cfg)) || id !== sid) { x.stop(); return null; }
    return x;
  }
  const halt = () => { match?.stop(); loading?.stop(); match = loading = null; return ++sid; };
  async function attract() {
    const id = halt(); mode = 'menu'; input.enabled = false; arena.lazy = true; sfx.hush = true;
    const ids = climb ? [...team().ids, 'gptnormal'] : Math.random() < 0.5 ? ['deepseek', 'kimi'] : ['gptnormal', 'deepseek'];
    const m = await begin(climb ? 'crown6' : 'dojo', () => new Match(eng, V(), null, ids.map(p => ({ bot: p, info: infoOf(p) }))), climb ? climbCfg('raw', 3) : duelCfg('raw'), id);
    if (!m) return; V().aside = false; veil.hide(); match = m; m.running = true; m.onOver = () => setTimeout(() => { if (id === sid) void attract(); }, 5200);
  }
  async function fight(g: Gate = climb ? 'front' : gate) {
    const id = halt(); gate = g; mode = 'fight'; panel.hidden = true; box.classList.remove('picking'); box.classList.add('live'); sfx.hush = false; sfx.resume(); box.focus({ preventScroll: true }); arena.lazy = false;
    const boss = climb ? (g === 'front' ? 'gptnormal' : 'gptfull') : save.opp, r = RIVALS[boss], T = team();
    veil.show(climb ? (g === 'front' ? '三个人上山…' : '它把背着的手放下来了…') : `${r.name} 正在上场…`);
    const seats: Seat[] = climb ? [me(), ...T.ids.filter((_, i) => i !== T.you).map(x => ({ bot: x, info: infoOf(x) })), { bot: boss, info: infoOf(boss) }] : [me(), { bot: boss, info: infoOf(boss) }];
    let m: Match | null;
    try { m = await begin(climb ? 'crown6' : 'dojo', () => new Match(eng, V(), input, seats, feelOf(save.lv)), climb ? climbCfg(save.lv, 3) : duelCfg(save.lv, boss), id); } catch (e: any) { veil.show(`${r.name} 的程序没载入成功：${String(e.message || e)}`, false); return; }
    if (!m) return;
    const M = m; V().aside = false; V().echoOn = save.echo; veil.hide(); match = M; M.speed = save.slow ? 0.8 : 1; input.reach = 950 * M.feel.reach; input.enabled = true; input.reset();
    M.onDodge = () => { V().word(seats.length - 1, '打空了'); toast(`它打的是 ${(M.feel.delay / 30).toFixed(1)} 秒前的你`, 'good'); sfx.play('dodge'); };
    M.onDown = () => { toast('你倒了，看队友的'); };
    M.onOver = w => {
      input.enabled = false; mode = 'over'; const at = (ms: number, f: () => void) => setTimeout(() => { if (id === sid) f(); }, ms);
      at(120, () => V().big(w.reason === 1 ? (climb && w.winnerTeam === 1 ? '打下来了' : 'K.O.') : w.reason === 2 ? '时间到' : '同归于尽', '', w.reason === 1 ? 'ko' : ''));
      at(w.reason === 2 ? 1600 : 2400, () => { V().big(''); const mine = w.p[0].team; result(w.mode === 2 ? w.winnerTeam === mine : w.winner === 0, w.mode === 2 ? w.winnerTeam < 0 : w.winner < 0); });
    };
    V().big(climb ? (g === 'front' ? 'GPT-6.3' : '二阶段') : r.name, climb ? (g === 'front' ? '写满一小时的那份，三千血' : '写了两小时的那份，三千血') : r.line, 'vs'); sfx.play('go');
    await new Promise(x => setTimeout(x, 1150)); if (id !== sid) return; V().big('开打', '', 'go'); M.running = true; setTimeout(() => { if (id === sid) V()?.big(''); }, 520);
  }

  // ---------------------------------------------------------------- 选人
  const card = (id: string, tag: string) => { const r = RIVALS[id]; return `<button type="button" data-o="${id}" aria-pressed="${id === save.opp}" style="--c:${r.color}"><img src="${r.avatar}" alt=""><span><b>${fullName(r)}</b><small>总榜第 ${r.rank} · ${SKILL_CN[r.skill]}</small><i>${r.line}</i></span><em>${tag}</em></button>`; };
  const tagOf = (id: string) => { const i = LADDER.indexOf(id); return save.beat.includes(id) ? '打赢过' : i < 0 ? '' : id === LADDER.find(x => !save.beat.includes(x)) ? '从这儿打' : `第 ${i + 1} 关`; };
  const right = (go: string) => `<div class="fg-right"><div class="fg-skills" role="radiogroup" aria-label="带哪个技能">${SKILLS.map((t, i) => `<button type="button" data-k="${i}" aria-pressed="${i === save.skill}"><b>${SKILL_CN[i]}</b><small>${t}</small></button>`).join('')}</div>
      <div class="fg-lv" role="radiogroup" aria-label="难度">${LEVELS.map(x => `<button type="button" data-lv="${x.id}" aria-pressed="${x.id === save.lv}"><b>${x.name}</b><small>${climb ? x.team : x.note}</small></button>`).join('')}</div>
      <footer><button type="button" class="fg-go" data-go>${go}${coarse ? '' : '<kbd>回车</kbd>'}</button><span class="fg-keys">${keysLine()}</span></footer></div>`;
  const meBtn = () => `<button type="button" class="fg-me" data-page="look"><img src="${look().avatar}" alt=""><span>换样子</span></button>`;
  const tabs = () => `<nav class="fg-tabs"><button type="button" data-tab="duel" aria-pressed="${!climb}">单挑</button><button type="button" data-tab="climb" aria-pressed="${climb}">上山</button></nav>`;
  function menu(p: Page = 'main') {
    page = p; box.classList.remove('live'); box.classList.add('picking'); panel.hidden = false; panel.className = 'fg-panel fg-menu at-' + p;
    const go = `<footer><button type="button" class="fg-go" data-go>上台${coarse ? '' : '<kbd>回车</kbd>'}</button>`;
    if (p === 'more') panel.innerHTML = `<header class="sub"><button type="button" data-page="main">返回</button><h2>其余十六位</h2></header><div class="fg-ladder two">${OTHERS.map(id => card(id, tagOf(id))).join('')}</div>${go}<span class="fg-keys">从弱到强排，越往下越难打。</span></footer>`;
    else if (p === 'look') panel.innerHTML = `<header class="sub"><button type="button" data-page="main">返回</button><h2>你长什么样</h2></header><div class="fg-looks">${LOOKS.map(x => `<button type="button" data-l="${x.char}" aria-pressed="${x === look()}"><img src="${x.avatar}" alt=""><b>${x.name}</b></button>`).join('')}</div><p>只换样子，出招、判定都一样。</p><footer><button type="button" class="fg-go" data-page="main">就它了</button></footer>`;
    else if (climb) {
      panel.innerHTML = `<header><div><h1>上山</h1><p>山顶是 GPT-6.3，三千血。你顶替一位上去，另外两位还是程序。打赢这一关，它就把背着的那只手放下来。</p></div>${tabs()}${meBtn()}</header>
      <div class="fg-cols"><div class="fg-teams">${[...new Set(CLIMBS.map(c => c.trip))].map(t => `<section><h3>${t}</h3><div>${CLIMBS.filter(c => c.trip === t).map(c => { const r = RIVALS[c.ids[c.you]]; return `<button type="button" data-c="${c.id}" aria-pressed="${c.id === save.climb}" style="--c:${r.color}"><img src="${r.avatar}" alt=""><b>顶替 ${r.name}</b>${save.peak.includes(c.id + 'boss') ? '<em>打到过山顶</em>' : save.peak.includes(c.id + 'front') ? '<em>过了一关</em>' : ''}</button>`; }).join('')}</div><p>${CLIMBS.find(c => c.trip === t)!.note}</p></section>`).join('')}<button type="button" class="fg-more" data-go2>不走一关，直接打二阶段</button></div>${right('上山')}</div>`;
    } else {
      const out = !LADDER.includes(save.opp);
      panel.innerHTML = `<header><div><h1>自己打一架</h1><p>上台的是片里那二十份程序，一行没改。轻松和正常两档，双方都走得更快、出手更远，打着才痛快。</p></div>${tabs()}${meBtn()}</header>
      <div class="fg-cols"><div class="fg-ladder">${LADDER.map(id => card(id, tagOf(id))).join('')}${out ? card(save.opp, tagOf(save.opp) || '你挑的') : ''}<button type="button" class="fg-more" data-page="more">${out ? '换一位' : '另外十六位，随便挑'}</button></div>${right('上台')}</div>`;
    }
    panel.scrollTop = 0; fit();
  }
  /** 面板比画面高就整块缩小，保证一屏看全（用户的屏幕 175% 缩放，只有六百多像素高） */
  function fit() {
    panel.style.zoom = ''; if (panel.hidden || box.clientWidth <= 820 || box.clientHeight <= 440) return;
    const k = box.clientHeight * 0.95 / panel.scrollHeight; if (k < 1 && page !== 'more') panel.style.zoom = String(Math.max(0.6, k));
  }
  addEventListener('resize', () => { if (mode === 'menu') fit(); });
  const keysLine = () => coarse ? '左边拖动走位，右边按键出招' : '<kbd>A</kbd><kbd>D</kbd> 走　<kbd>W</kbd> 跳　<kbd>J</kbd> 轻　<kbd>K</kbd> 重　<kbd>L</kbd> 防　<kbd>U</kbd> 投　<kbd>I</kbd> 技能　<kbd>O</kbd> 大招　<kbd>空格</kbd> 冲刺';
  const tipFor = () => ['它看你总慢一拍：等它出拳再退半步，它就打空了，这时候上。', '一直按拳会被它挡住反打，掺几下投进去，投专破防。', '跳进去之前先看它在干嘛，它的上勾拳专打空中的人。', `挨打的时候按${coarse ? '“闪”' : '空格'}是替身，花一格能量脱身。`][Math.floor(Math.random() * 4)];

  function result(win: boolean, draw: boolean) {
    if (!draw) losses = win ? 0 : losses + 1;
    sfx.play(win ? 'win' : 'lose');
    const M = match!, T = M.tally, w = M.world, B = w.p[w.n - 1], at = LADDER.indexOf(save.opp), nx = climb || at < 0 ? '' : LADDER[at + 1] || '', r = climb ? RIVALS[gate === 'front' ? 'gptnormal' : 'gptfull'] : RIVALS[save.opp];
    if (win && climb && !save.peak.includes(save.climb + gate)) save.peak.push(save.climb + gate);
    if (win && !climb && !save.beat.includes(save.opp)) save.beat.push(save.opp);
    store();
    const ez = save.lv === 'easy', help = losses >= 2 && (!ez || !save.slow) ? `<div class="fg-help"><p>连着输了 ${losses} 局，${!ez && !save.slow ? (climb ? '要不要调松一点？轻松档你们三个血都厚一倍；慢一点是整局放到八成速。' : '要不要换个打法？当 Boss 你的血厚一大截；慢一点是整局放到八成速。') : ez ? '要不要整局放慢到八成？它也一样慢。' : climb ? '要不要调到轻松档？你们三个血都厚一倍。' : '要不要当一回 Boss？你的血厚一大截。'}</p><div>${ez ? '' : `<button type="button" data-try="easy">${climb ? '轻松档再打' : '我当 Boss 再打'}</button>`}${save.slow ? '' : '<button type="button" data-try="slow">慢一点再打</button>'}</div></div>` : '';
    let h = '', p = '', btn = '';
    const again = (k = 'R') => `<button type="button" class="fg-go" data-again>再来<kbd>${k}</kbd></button>`;
    if (climb) {
      const pct = Math.round(100 * B.hp / B.maxhp);
      if (gate === 'front') { h = win ? '一关过了' : draw ? '谁也没站着' : '没打下来'; p = win ? '它退了半步，把背着的那只手放了下来。片里第一次走到这儿的三位，二十局里输了十九局。' : `它还剩 ${pct}% 的血。${help ? '' : tipFor()}`; btn = win ? `<button type="button" class="fg-go" data-gate="boss">接着打二阶段<kbd>回车</kbd></button><button type="button" data-again>再打一次<kbd>R</kbd></button>` : again() + '<button type="button" data-gate="boss">直接见二阶段</button>'; }
      else { h = win ? '山顶换人了' : '门又关上了'; p = win ? '片里第二次上山的三位，三局里才赢一局。你们赢了。' : `它还剩 ${pct}% 的血。${help ? '' : tipFor()}`; btn = again() + '<button type="button" data-gate="front">从一关重来</button>'; }
    } else {
      h = draw ? '平手' : win ? `你打赢了 ${r.name}` : `${r.name} 赢了`;
      p = win ? `还剩 ${w.p[0].hp} 血。${nx ? `下一位是 ${RIVALS[nx].name}，总榜第 ${RIVALS[nx].rank}。` : at >= 0 ? '最上面这一位也让你打下来了，上山试试？' : ''}` : B.hp <= 250 ? `它只剩 ${B.hp} 血，就差一口气。` : `它还剩 ${B.hp} 血。${help ? '' : tipFor()}`;
      btn = win && nx ? `<button type="button" class="fg-go" data-next="${nx}">打 ${RIVALS[nx].name}<kbd>回车</kbd></button><button type="button" data-again>再打一次<kbd>R</kbd></button>` : win && at >= 0 ? `<button type="button" class="fg-go" data-tab="climb">上山<kbd>回车</kbd></button><button type="button" data-again>再打一次<kbd>R</kbd></button>` : again();
    }
    panel.hidden = false; panel.style.zoom = ''; panel.className = 'fg-panel fg-result ' + (win ? 'win' : 'lose');
    panel.innerHTML = `<h2>${h}</h2><p>${p}</p>${help}<dl><div><dt>${climb ? '你打掉它' : '打掉它'}</dt><dd>${T.dealt}</dd></div><div><dt>打中</dt><dd>${T.hits}<small>下</small></dd></div><div><dt>最长连击</dt><dd>${T.combo}</dd></div>${T.dodged ? `<div class="hot"><dt>它打中你的旧影子</dt><dd>${T.dodged}<small>次</small></dd></div>` : `<div><dt>挡下</dt><dd>${T.blocked}</dd></div>`}</dl><footer>${btn}<button type="button" data-menu>换人、换技能<kbd>Esc</kbd></button></footer>`;
  }

  const rotate = () => { if (coarse && !document.fullscreenElement && 'lock' in (screen.orientation || {})) void box.requestFullscreen?.().then(() => (screen.orientation as any)?.lock?.('landscape')).catch(() => {}); };
  const setTab = (c: boolean) => { if (climb !== c) { climb = c; losses = 0; gate = 'front'; history.replaceState(null, '', c ? '#climb' : location.pathname); } menu(); void attract(); };
  const press = (sel: string, b: HTMLElement) => panel.querySelectorAll(sel).forEach(x => x.setAttribute('aria-pressed', String(x === b)));
  panel.addEventListener('click', e => {
    const b = (e.target as HTMLElement).closest<HTMLElement>('button'); if (!b) return; sfx.resume(); const d = b.dataset;
    if (d.page) menu(d.page as Page);
    else if (d.tab) setTab(d.tab === 'climb');
    else if (d.l) { save.look = d.l; store(); menu('look'); }
    else if (d.lv) { save.lv = d.lv as Level; losses = 0; store(); press('[data-lv]', b); }
    else if (d.k) { save.skill = +d.k; store(); press('[data-k]', b); }
    else if (d.o) { save.opp = d.o; losses = 0; store(); press('[data-o]', b); }
    else if (d.c) { save.climb = d.c; losses = 0; store(); press('[data-c]', b); }
    else if (d.try) { if (d.try === 'easy') save.lv = 'easy'; else save.slow = true; losses = 0; store(); drawTools(); void fight(gate); }
    else if (d.next) { save.opp = d.next; store(); void fight(); }
    else if (d.gate) void fight(d.gate as Gate);
    else if (d.again != null) void fight(gate);
    else if (d.go != null) { rotate(); void fight('front'); } else if (d.go2 != null) { rotate(); void fight('boss'); }
    else if (d.menu != null) { menu(); void attract(); }
  });

  // ---------------------------------------------------------------- 工具条
  const drawTools = () => { tools.innerHTML = `<button data-t="echo" aria-pressed="${save.echo}" title="显示对手眼里的你（慢几步的影子）">它眼里的你</button><button data-t="slow" aria-pressed="${save.slow}" title="整局放慢到八成，双方一样慢">慢一点</button><button data-t="snd" aria-pressed="${sfx.on}">声音</button><button data-t="full">全屏</button><button data-t="pause" class="only-live">暂停</button>`; };
  drawTools(); V().echoOn = save.echo;
  const pause = (on?: boolean) => {
    const m = match; if (!m || mode !== 'fight') return; m.paused = on ?? !m.paused; input.enabled = !m.paused; box.classList.toggle('paused', m.paused); panel.hidden = !m.paused;
    if (m.paused) { panel.style.zoom = ''; panel.className = 'fg-panel fg-pause'; panel.innerHTML = `<h2>暂停</h2><footer><button type="button" class="fg-go" data-resume>继续<kbd>P</kbd></button><button type="button" data-again>重开<kbd>R</kbd></button><button type="button" data-menu>换人、换技能</button></footer>`; panel.querySelector<HTMLElement>('[data-resume]')!.onclick = () => pause(false); }
  };
  tools.addEventListener('click', e => {
    const t = (e.target as HTMLElement).closest<HTMLElement>('button')?.dataset.t; if (!t) return;
    if (t === 'echo') V().echoOn = save.echo = !save.echo; else if (t === 'slow') { save.slow = !save.slow; if (match && mode === 'fight') match.speed = save.slow ? 0.8 : 1; } else if (t === 'snd') sfx.set(!sfx.on);
    else if (t === 'full') { if (document.fullscreenElement) void document.exitFullscreen(); else void box.requestFullscreen?.().then(() => (screen.orientation as any)?.lock?.('landscape')).catch(() => {}); } else if (t === 'pause') pause();
    store(); drawTools(); (document.activeElement as HTMLElement)?.blur();
  });
  addEventListener('keydown', e => {
    if (e.ctrlKey || e.metaKey || e.altKey) return; const c = e.code;
    if (c === 'KeyR' && mode !== 'menu') void fight(gate); else if (c === 'KeyP' || (c === 'Escape' && mode === 'fight')) pause(); else if (c === 'Escape' && mode === 'over') { menu(); void attract(); } else if (c === 'Escape' && mode === 'menu' && page !== 'main') menu();
    else if ((c === 'Enter' || c === 'NumpadEnter') && !panel.hidden) panel.querySelector<HTMLElement>('.fg-go')?.click(); else if (c === 'KeyF') tools.querySelector<HTMLElement>('[data-t=full]')!.click(); else return;
    e.preventDefault();
  });
  document.addEventListener('visibilitychange', () => { if (document.hidden) pause(true); });
  if (coarse) touchPad(box, input);
  const kk = (k: string, t: string) => (coarse ? `<b>${t}</b>` : `<kbd>${k}</kbd>`);
  under.innerHTML = `<section><h2>怎么打</h2><ul>
    <li><b>轻、轻、轻</b> 是一套，按住 ${kk('J', '轻')} 打中了会自己接下去；中途接 ${kk('K', '重')} 打飞，接 ${kk('I', '技')} 出技能。差一步够不着，它会自己迈过去再打。</li>
    <li><b>防</b>挡得住拳脚，挡不住<b>投</b>；<b>投</b>抓不住正在出拳的人。三样互相克。</li>
    <li>${kk('S', '下')} + ${kk('K', '重')} 在地上是上勾拳，把人挑起来（${kk('W', '跳')}起来追上去接着打）；在空中是下砸。</li>
    <li>能量打人会涨、挨打也涨。一格放技能，或者挨打时按${kk('空格', '闪')}替身脱身；三格放大招。</li></ul></section>
    <section><h2>青色的影子是什么</h2><p>比赛里，程序看到的对手是 0.2 秒以前的样子，好比人的反应时间。青色影子就是它这一刻看见的你。弱一点的程序照着影子打，你往旁边一让它就打空；强的会先算你这一会儿能走到哪，直接打那儿，所以别老往同一边躲。你看它没有延迟，这是你占便宜的地方。</p></section>
    <section><h2>三个难度差在哪</h2><p>硬碰硬就是比赛的规矩，一个数没改。轻松和正常给你加血，让它看你更慢，双方都走得更快、出手更远、能量涨得更快，一套连招最多打四下。</p></section>
    <section><h2>手柄</h2><p>插上就能用：左摇杆走，A 跳，X 轻，Y 重，B 投，LB 防，RB 冲刺 / 替身，RT 技能，按下右摇杆大招。</p></section>`;

  arena.frame = dt => { input.poll(); if (!match) return false; match.tick(dt); return match.running && !match.paused; };
  (window as any).__fg = { arena, get view() { return arena.view; }, get match() { return match; }, get fps() { return arena.fps; }, input };
  menu(); void attract();
  addEventListener('pagehide', () => { match?.stop(); });
}

/** 触屏：左半边拖动 = 摇杆（上推跳、下拉落下），右边八个键 */
function touchPad(box: HTMLElement, input: Input) {
  const t = document.createElement('div'); t.className = 'fg-touch';
  t.innerHTML = `<div class="zone"><i></i></div><div class="btns"><button data-b="throw">投</button><button data-b="skill">技</button><button data-b="super">大</button><button data-g="guard">防</button><button data-b="heavy">重</button><button data-b="jump">跳</button><button data-b="dash">闪</button><button data-b="light" class="l">轻</button></div>`;
  box.append(t);
  const z = t.querySelector<HTMLElement>('.zone')!, k = z.firstElementChild as HTMLElement; let id = -1, ox = 0, oy = 0, up = false;
  z.onpointerdown = e => { id = e.pointerId; z.setPointerCapture(id); const r = z.getBoundingClientRect(), R = 58; ox = Math.max(r.left + R, Math.min(r.right - R, e.clientX)); oy = Math.max(r.top + R, Math.min(r.bottom - R, e.clientY)); k.style.left = ox - r.left + 'px'; k.style.top = oy - r.top + 'px'; k.classList.add('on'); up = false; e.preventDefault(); };
  z.onpointermove = e => { if (e.pointerId !== id) return; const dx = e.clientX - ox, dy = e.clientY - oy; input.touch.l = dx < -16; input.touch.r = dx > 16; input.touch.d = dy > 30; if (dy < -30 && !up) { up = true; input.press('jump'); } if (dy > -16) up = false; k.style.setProperty('--x', Math.max(-34, Math.min(34, dx)) + 'px'); k.style.setProperty('--y', Math.max(-34, Math.min(34, dy)) + 'px'); };
  z.onpointerup = z.onpointercancel = () => { id = -1; input.touch.l = input.touch.r = input.touch.d = false; k.classList.remove('on'); k.style.setProperty('--x', '0px'); k.style.setProperty('--y', '0px'); };
  t.querySelectorAll<HTMLElement>('button').forEach(b => {
    b.onpointerdown = e => { e.preventDefault(); b.setPointerCapture(e.pointerId); b.classList.add('on'); if (b.dataset.g) input.touch.guard = true; else { input.press(b.dataset.b as any); if (b.dataset.b === 'light') input.touch.light = true; } };
    b.onpointerup = b.onpointercancel = () => { b.classList.remove('on'); if (b.dataset.g) input.touch.guard = false; if (b.dataset.b === 'light') input.touch.light = false; };
  });
}
