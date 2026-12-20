// 第 15 集：代码、手记、采访、规则、提示词（ep15/source.html#<文档号>；代码 = code-<选手>，裁判 = engine）
import { esc } from '../common/site';
import { mountSourcePage } from '../common/source-viewer';
import { genUrl } from '../common/wasm';
import { loadData } from '../games/fight/data';
import { RIVALS, fullName } from '../games/fight/roster';

mountSourcePage('ep15', {
  defaultId: 'code-deepseek', loadingText: '正在读取…', loadFailed: m => '没读出来：' + m,
  async resolve(id) {
    const D = await loadData(), code = id.startsWith('code-') ? id.slice(5) : '', p = D.players.find(x => x.id === (code || id.replace(/^(note|talk)-/, ''))), doc = D.docs.find(d => d.id === id);
    if (!doc && !(code && p) && id !== 'engine') return { error: '没有这一份' };
    const r = await fetch(genUrl(id === 'engine' ? 'ep15/src/engine.txt' : code ? `ep15/src/${code}.txt` : `ep15/docs/${id}.txt`)), text = r.ok ? await r.text() : '文件不在';
    const opt = (v: string, t: string) => `<option value="${v}"${v === id ? ' selected' : ''}>${esc(t)}</option>`, secs = [...new Set(D.docs.map(d => d.sec))];
    const title = id === 'engine' ? '裁判 fight.hpp' : p ? `${fullName(RIVALS[p.id])} 的${code ? '代码' : doc!.sec}` : doc!.title;
    const has = (k: string) => p && D.docs.some(d => d.id === k + p.id), btn = (h: string, t: string) => `<a class="btn" href="${h}">${t}</a>`;
    return {
      title, kind: code || id === 'engine' ? 'cpp' : 'md', text, docTitle: `${title} · 武林大会 · AI 算法对抗大赛`, pickLabel: '换一份',
      av: p ? `<img class="avatar" src="${RIVALS[p.id].avatar}" alt="">` : '',
      sub: p ? `${p.model} · ${p.tool} · 写了 ${p.min} 分钟 · 总榜第 ${p.rank}${code ? ` · ${p.lines} 行` : ''}${p.note ? ' · ' + p.note : ''}` : id === 'engine' ? '比赛用的同一份，规则以它为准' : doc!.sec,
      optionsHtml: `<optgroup label="代码">${opt('engine', '裁判 fight.hpp')}${D.players.map(x => opt('code-' + x.id, fullName(RIVALS[x.id]))).join('')}</optgroup>` + secs.map(s => `<optgroup label="${s}">${D.docs.filter(d => d.sec === s).map(d => opt(d.id, /^(note|talk)-/.test(d.id) ? fullName(RIVALS[d.id.slice(5)]) : d.title)).join('')}</optgroup>`).join(''),
      actionsHtml: p ? [code ? '' : btn('#code-' + p.id, '代码'), has('note-') && !id.startsWith('note-') ? btn('#note-' + p.id, '手记') : '', has('talk-') && !id.startsWith('talk-') ? btn('#talk-' + p.id, '采访') : '', btn(`play.html#opp=${p.id}`, '跟它打')].join('') : '',
    };
  },
});
