// 第 15 集《武林大会》的期页：一进来就是道场，两份程序在背景里真打；往下是上山、看它们打、片里那几局、规则、总榜、谁克谁、花费、代码和手记、提示词。
// 数字全部来自 public/gen/ep15/data.json（scripts/data/ep15-import.mjs 从开源整理那份导入）。上面几屏只写"GPT-6.3"，三份 GPT 的来历放到总榜才讲，不替片子剧透。
import { errorHtml, esc, siteChrome, prerendered } from '../common/site';
import { asset } from '../common/ui';
import './ep15.css';
import { loadData, type Data, type PlayerRow } from '../games/fight/data';
import { RIVALS, CLIMBS, fullName } from '../games/fight/roster';
import { repCard } from '../games/fight/rep-card';

/** 视频发布后填 B 站链接；空着时首屏不显示"看视频" */
export const VIDEO_URL = '';
const face = (id: string, cls = '') => `<img class="f15-face ${cls}" src="${RIVALS[id].avatar}" alt="" loading="lazy" decoding="async" style="--c:${RIVALS[id].color}">`;
const who = (id: string) => `<span class="f15-who">${face(id)}<b>${fullName(RIVALS[id])}</b></span>`;
const sg = (n: number) => (n > 0 ? '+' : n < 0 ? '−' : '') + Math.abs(n);
const yuan = (n: number) => '¥' + (n >= 100 ? Math.round(n).toLocaleString('zh-CN') : n.toFixed(2));

const hero = () => `<section class="f15-hero" id="top"><img class="f15-poster" src="${asset('img/art/ep15-kv.webp')}" alt="" fetchpriority="high"><div class="f15-live" id="live"></div>
  <div class="f15-copy"><span class="f15-num">第 15 集</span><h1>武林大会</h1><p>二十份 AI 写的格斗程序，看谁都慢 0.2 秒。片里它们互相打，这儿你自己上。</p>
    <div class="f15-go"><a class="f15-cta" href="play.html">上台打一架</a><a href="play.html#climb">带两个队友上山</a>${VIDEO_URL ? `<a href="${esc(VIDEO_URL)}" target="_blank" rel="noopener">看视频</a>` : ''}</div></div></section>`;

const climb = () => {
  const pick = (c: typeof CLIMBS[number]) => `<a href="play.html#climb=${c.id}" style="--c:${RIVALS[c.ids[c.you]].color}">${face(c.ids[c.you], 'big')}<b>顶替 ${RIVALS[c.ids[c.you]].name}</b></a>`;
  return `<section class="f15-climb" id="climb"><img src="${asset('img/art/ep15-climb.webp')}" alt="" loading="lazy"><div class="f15-in"><h2>上山</h2><p>片里的主线：三个人打一个 GPT-6.3，它有三千血。挑一位，你替它上去，另外两位还是程序。过了这一关，它会把背着的那只手放下来。</p><div class="f15-trio">${CLIMBS.filter(c => c.trip === '第二次上山').map(pick).join('')}</div></div></section>`;
};
const watch = () => {
  const go = (t: string, d: string, h: string, ids: string[]) => `<a class="f15-card" href="watch.html#${h}"><span class="fs">${ids.map(i => face(i)).join('')}</span><b>${t}</b><i>${d}</i></a>`;
  return `<section class="wrap block" id="watch"><div class="block-head"><div><h2>看它们打</h2><p>随便挑几位，当场算给你看。能暂停、能拖回去、能四分之一速慢放。</p></div><a class="btn" href="watch.html">自己挑人</a></div><div class="f15-cards">
    ${go('GLM 打千问，千问打 Kimi，Kimi 打 GLM', '三家咬成一圈，谁也不冤。先看 Kimi 打 GLM。', 'm=duel&b=kimi,glm', ['glm', 'qwen', 'kimi'])}
    ${go('四家同桌', 'DeepSeek、Neon、Opus 5.5、豆包，雨夜演武场。', 'm=ffa&b=deepseek,neon,opus,doubao', ['deepseek', 'neon', 'opus', 'doubao'])}
    ${go('三打一', '第二次上山那三位，再打一遍二阶段。', 'm=climb&b=opus56,helium,deepseek,gptfull', ['opus56', 'helium', 'deepseek', 'gptfull'])}
    ${go('垫底的两位', '一个冲到脸上就站住，一个一拳不出。', 'm=duel&b=cohere,k2', ['cohere', 'k2'])}</div></section>`;
};
const replays = (d: Data) => `<section class="wrap block" id="replays"><div class="block-head"><div><h2>片里那几局</h2><p>按键原样交给裁判重算，跟比赛记录一步不差。</p></div><a class="btn" href="replay.html">全部 ${d.replays.length} 局</a></div>
  ${[...new Set(d.replays.map(r => r.sec))].slice(0, 5).map(s => `<h3 class="f15-sec">${s}</h3><div class="fg-reps">${d.replays.filter(r => r.sec === s).map(r => repCard(r, false, 'replay.html')).join('')}</div>`).join('')}</section>`;

const rules = () => {
  const K: [string, string, string][] = [['瞬身', '闪到对手背后', '锁住连砍五刀'], ['气功波', '隔空一道气，能挡', '一道光打到墙边，挡不住'], ['架势反击', '摆架势，谁打谁挨', '连投技、锁链都接得住'], ['突进斩', '六米五，一刀冲到', '来回穿身连斩'], ['锁链', '十米外把人拽到跟前', '拽过来连打五下'], ['地雷', '埋在地上，踩了就炸', '沿地面一路炸过去']];
  return `<section class="wrap block" id="rules"><div class="block-head"><div><h2>怎么算赢</h2><p>把对手的血打空就赢。六十秒打不完，血多的赢。</p></div><a class="btn" href="source.html#rules">完整规则</a></div>
  <div class="f15-rules"><div class="f15-tri"><svg viewBox="0 0 320 250" role="img" aria-label="攻击克投技，投技克防御，防御克攻击"><defs><marker id="ar" viewBox="0 0 10 10" refX="8" refY="5" markerWidth="7" markerHeight="7" orient="auto-start-reverse"><path d="M0 0 10 5 0 10z" fill="currentColor"/></marker></defs><g fill="none" stroke="currentColor" stroke-width="3" marker-end="url(#ar)"><path d="M196 76 L244 152"/><path d="M204 196 L120 196"/><path d="M74 152 L122 76"/></g><g class="n"><circle cx="160" cy="46" r="40"/><circle cx="262" cy="190" r="40"/><circle cx="58" cy="190" r="40"/></g><g class="t"><text x="160" y="53">攻击</text><text x="262" y="197">投</text><text x="58" y="197">防御</text></g></svg><p>出拳打得断投，投专破防，防得住拳。箭头指向被克的一方。</p></div>
    <div class="f15-lag"><h3>看谁都慢 0.2 秒</h3><p>程序收到的对手，永远是六步以前的样子。看见拳头再去挡，已经晚了，得先猜它这会儿在干什么。自己的样子倒是准的：挨没挨打，一看就知道猜对没有。</p><p>你在网页上跟它们打，默认那档把它们又放慢了一倍多，看你慢将近半秒。想要比赛原样，选“硬碰硬”。</p></div></div>
  <h3 class="f15-sec">六个技能，开场前挑一个</h3><div class="f15-scroll"><table class="grid f15-sk"><thead><tr><th>技能</th><th>花一格气</th><th>花满三格，放大招</th></tr></thead><tbody>${K.map(k => `<tr><th>${k[0]}</th><td>${k[1]}</td><td>${k[2]}</td></tr>`).join('')}</tbody></table></div></section>`;
};

type Col = { k: string; t: string; v: (p: PlayerRow) => number; f: (p: PlayerRow) => string; up?: boolean };
const COLS: Col[] = [
  { k: 'r', t: '实力分', v: p => p.r, f: p => `<b>${sg(p.r)}</b>` }, { k: 'duel', t: '单挑', v: p => p.duel, f: p => sg(p.duel) }, { k: 'ffa', t: '混战', v: p => p.ffa, f: p => sg(p.ffa) }, { k: 'wr', t: '单挑得分率', v: p => p.wr, f: p => p.wr.toFixed(1) + '%' },
  { k: 'ffaRank', t: '混战平均名次', v: p => p.ffaRank, f: p => p.ffaRank.toFixed(2), up: true }, { k: 'kills', t: '混战每局打倒', v: p => p.kills, f: p => p.kills.toFixed(2) }, { k: 'min', t: '写了几分钟', v: p => p.min, f: p => p.min.toFixed(1), up: true }, { k: 'yuan', t: '花费', v: p => p.cost.yuan, f: p => (p.cost.yuan ? yuan(p.cost.yuan) : '免费'), up: true },
];
const tableHtml = (d: Data, sort = 'r') => {
  const c = COLS.find(x => x.k === sort)!, L = [...d.players].sort((a, b) => (c.up ? c.v(a) - c.v(b) : c.v(b) - c.v(a)));
  return `<table class="grid f15-tb"><thead><tr><th class="n">名次</th><th>选手</th>${COLS.map(x => `<th class="n" aria-sort="${x.k === sort ? (x.up ? 'ascending' : 'descending') : 'none'}"><button data-sort="${x.k}">${x.t}</button></th>`).join('')}<th></th></tr></thead><tbody>${L.map(p => `<tr${p.r17 && !p.id.startsWith('gpt') ? '' : ' class="guest"'}><td class="n">${p.rank}</td><td>${who(p.id)}<small>${esc(p.tool)} · ${esc(p.think)}</small></td>${COLS.map(x => `<td class="n${x.k === sort ? ' on' : ''}">${x.f(p)}</td>`).join('')}<td><a href="play.html#opp=${p.id}">打它</a></td></tr>`).join('')}</tbody></table>`;
};
const board = (d: Data) => `<section class="wrap block" id="board"><div class="block-head"><div><h2>总榜</h2><p>二十份程序，${d.games.toLocaleString('zh-CN')} 局。差四百分，大约十局赢九局。点表头换一种排法。</p></div></div>
  <div class="f15-scroll" id="tb">${tableHtml(d)}</div>
  <div class="f15-notes"><p><b>条件不一样的几位（名次照排，颜色浅一点）。</b>三份 GPT-6.3 是特邀：十分钟那份开最低思考档；一小时那份跟大家一样长；两小时那份多一倍时间，还另给一台云端 TPU。Helium、Opus 5.6、Mistral 5 是后来补考的，考卷和时限没变，5.6 是灰度测试时撞上的。</p><p>正式选手十四位里，DeepSeek 第一。K2 的免费额度用完了，没写完；Cohere 上场的是第十五分钟能编译的那版；Sarvam 用的是默认思考档。<a href="source.html#conditions">每位的条件和全部中断</a></p></div></section>`;

const versus = (d: Data) => `<section class="wrap block" id="versus"><div class="block-head"><div><h2>谁克谁</h2><p>点一位，看它单挑另外十九位各赢几成。</p></div></div><div class="f15-picks" id="vsp">${d.players.map(p => `<button data-v="${p.id}" aria-pressed="${p.id === 'glm'}" title="${fullName(RIVALS[p.id])}">${face(p.id)}</button>`).join('')}</div><div id="vs">${vsHtml(d, 'glm')}</div></section>`;
const vsHtml = (d: Data, a: string) => {
  const L = d.players.filter(p => p.id !== a).map(p => { const [w, dr, l] = d.pairs[a][p.id], n = w + dr + l; return { id: p.id, w, dr, l, n, s: n ? (w + dr / 2) / n : 0 }; }).sort((x, y) => y.s - x.s);
  return `<h3 class="f15-sec">${fullName(RIVALS[a])}</h3><div class="f15-vs">${L.map(x => `<a href="watch.html#m=duel&b=${a},${x.id}" title="看这两位打一局"><span>${fullName(RIVALS[x.id])}</span><i><u style="width:${100 * x.w / x.n}%"></u><s style="width:${100 * x.dr / x.n}%"></s></i><b>${Math.round(100 * x.s)}%</b><small>${x.w} 胜 ${x.dr ? x.dr + ' 平 ' : ''}${x.l} 负</small></a>`).join('')}</div>`;
};
const climbs = (d: Data) => `<section class="wrap block" id="boss"><div class="block-head"><div><h2>上山四场</h2><p>三个人各一千血，对面一个人三千血，每场两百局。用的都是交卷那份程序，没一起练过。</p></div></div><div class="f15-vs four">${d.climb.map(c => `<div><span>${c.name}</span><i><u style="width:${c.win / 2}%"></u></i><b>${c.win} : ${c.lose}</b><small>${/一关/.test(c.name) ? '对一小时那份' : '对两小时那份'}</small></div>`).join('')}</div></section>`;
const cost = (d: Data) => {
  const P = (id: string) => d.players.find(p => p.id === id)!, L = [...d.players].sort((a, b) => b.cost.yuan - a.cost.yuan);
  return `<section class="wrap block" id="cost"><div class="block-head"><div><h2>花了多少</h2><p>只算写程序那一段。两小时的 GPT 折算 ${yuan(P('gptfull').cost.yuan)}，DeepSeek 写完那份海选第一，花了 ${yuan(P('deepseek').cost.yuan)}。</p></div></div><div class="f15-scroll"><table class="grid f15-tb"><thead><tr><th>选手</th><th class="n">花费</th><th class="n">写了几分钟</th><th class="n">写出多少 token</th><th>怎么算的</th></tr></thead><tbody>${L.map(p => `<tr><td>${who(p.id)}</td><td class="n"><b>${p.cost.yuan ? yuan(p.cost.yuan) : '免费'}</b></td><td class="n">${p.min.toFixed(1)}</td><td class="n">${/^\d+$/.test(p.cost.out) ? (+p.cost.out).toLocaleString('zh-CN') : esc(p.cost.out.replace('估~', '约 '))}</td><td>${esc(p.cost.how)}${p.cost.cloud ? `，含云端 TPU ${yuan(p.cost.cloud)}` : ''}</td></tr>`).join('')}</tbody></table></div></section>`;
};
const code = (d: Data) => `<section class="wrap block" id="code"><div class="block-head"><div><h2>代码和手记</h2><p>交卷的程序原样，连同它们自己写的手记、赛后采访。K2 和 Motif 没交手记。</p></div><a class="btn" href="source.html#engine">裁判的代码</a></div><div class="f15-code">${d.players.map(p => { const has = (k: string) => d.docs.some(x => x.id === k + p.id); return `<div>${face(p.id, 'big')}<div><b>${fullName(RIVALS[p.id])}</b><small>${p.lines.toLocaleString('zh-CN')} 行</small><p><a href="source.html#code-${p.id}">代码</a>${has('note-') ? `<a href="source.html#note-${p.id}">手记</a>` : ''}${has('talk-') ? `<a href="source.html#talk-${p.id}">采访</a>` : ''}</p></div></div>`; }).join('')}</div></section>`;
const prompts = (d: Data) => `<section class="wrap block" id="prompts"><div class="block-head"><div><h2>提示词原文</h2><p>发给选手的每一段话，一个字没改。</p></div></div><ul class="f15-docs">${d.docs.filter(x => x.sec === '提示词').map(x => `<li><a href="source.html#${x.id}">${esc(x.title)}</a></li>`).join('')}<li><a href="source.html#how">每个程序靠什么赢（AI 整理，可能有错）</a></li></ul></section>`;

export const view = (d: Data) => hero() + climb() + watch() + replays(d) + rules() + board(d) + versus(d) + climbs(d) + cost(d) + code(d) + prompts(d);

function mount(d: Data, page: HTMLElement) {
  const tb = page.querySelector<HTMLElement>('#tb')!, vs = page.querySelector<HTMLElement>('#vs')!, vp = page.querySelector<HTMLElement>('#vsp')!;
  tb.addEventListener('click', e => { const b = (e.target as HTMLElement).closest<HTMLElement>('[data-sort]'); if (b) tb.innerHTML = tableHtml(d, b.dataset.sort!); });
  vp.addEventListener('click', e => { const b = (e.target as HTMLElement).closest<HTMLElement>('[data-v]'); if (!b) return; vp.querySelectorAll('button').forEach(x => x.setAttribute('aria-pressed', String(x === b))); vs.innerHTML = vsHtml(d, b.dataset.v!); });
  const hero = page.querySelector<HTMLElement>('.f15-hero')!, top = () => hero.style.setProperty('--fg-top', Math.round(hero.getBoundingClientRect().top + scrollY) + 'px'); top(); addEventListener('resize', top);
  // 背景那局：电脑上才开（手机看静态图，省电省流量）；滚出视野就停
  if (matchMedia('(min-width:900px) and (pointer:fine)').matches && !matchMedia('(prefers-reduced-motion:reduce)').matches) void import('../games/fight/hero').then(m => m.startHero(page.querySelector<HTMLElement>('#live')!, hero)).catch(() => { /* 起不来就看静态图 */ });
}
if (!import.meta.env.SSR) {
  siteChrome('ep15'); const page = document.getElementById('page')!; page.classList.add('f15');
  loadData().then(d => { if (!prerendered(page)) page.innerHTML = view(d); mount(d, page); }).catch(e => { page.innerHTML = errorHtml(e.message); });
}
