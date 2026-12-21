// 从仓库原件生成第 15 集数据。先编译裁判，导入时逐步复核每份回放。
import fs from 'node:fs'; import path from 'node:path'; import zlib from 'node:zlib'; import { fileURLToPath, pathToFileURL } from 'node:url';
const ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..', '..'), OSS = path.resolve(ROOT, '..'), OUT = path.join(ROOT, 'scripts/data/ep15_src');
const rd = f => fs.readFileSync(path.join(OSS, f), 'utf8').replace(/^\uFEFF/, ''), js = f => JSON.parse(rd(f)), wr = (f, t) => { const p = path.join(OUT, f); fs.mkdirSync(path.dirname(p), { recursive: true }); fs.writeFileSync(p, t); };

/** 片里的几局。删一行、加一行、换顺序都在这儿。src 相对 replays/ */
export const REPLAYS = [
  { id: 'ds-neon', sec: '擂台', src: 'deepseek_vs_neon_g10.txt', title: 'DeepSeek 打 Neon', desc: '链子拽了六回，DeepSeek 闪了六回。最后两人都只剩一口气。', at: 0 },
  { id: 'table4', sec: '擂台', src: '混战回放/四家同桌_豆包翻盘_g38593.txt', title: '四家同桌，豆包收尾', desc: 'DeepSeek、Neon、Opus、豆包。前两位缠在一块儿，豆包一脚踹中两个。' },
  { id: 'k2-opus', sec: '擂台', src: 'k2_vs_opus_g1.txt', title: 'K2 打 Opus，一千比一千', desc: '一个一拳不出，一个对着空气打了半天，到点平局。', at: 1200 },
  { id: 'fish-opus', sec: '擂台', src: 'gptfish_vs_opus_g2.txt', title: '神秘模型钓 Opus', desc: '先递一记轻拳等你挡，重拳紧跟着就到。' },
  { id: 'glm-fish', sec: '擂台', src: '混战回放/单挑_GLM掀桌打神秘模型_道场.txt', title: 'GLM 掀桌', desc: '那套钓鱼得你先挡才接得上，偏偏 GLM 不挡。' },
  { id: 'ds-gpt', sec: '山脚', src: '混战回放/单挑_DeepSeek对一小时GPT_雨停了下一位_道场.txt', title: '“雨停了。下一位。”', desc: 'DeepSeek 第一个上去试深浅，十七秒。' },
  { id: 'doubao-gpt', sec: '山脚', src: '混战回放/单挑_豆包剩9滴反杀一小时GPT_道场.txt', title: '豆包剩 9 血反超', desc: '一小时那份 GPT 输得最多的对手就是豆包，240 局里输 17 局。' },
  { id: 'up1-front', sec: '第一次上山', src: 'boss/第一次_一关_g4.txt', title: '一关：险胜', desc: 'DeepSeek、Neon、Opus 5.5 打一小时的 GPT。' },
  { id: 'up1-boss', sec: '第一次上山', src: 'boss/第一次_二关_g193.txt', title: '二关：三个人全倒', desc: '同样三位，对面换成两小时那份。' },
  { id: 'helium-ds', sec: '山下来了新人', src: '混战回放/单挑_Helium对DeepSeek_擒下_道场.txt', title: 'Helium 擒下 DeepSeek', desc: '“锁链之下无处可逃。”' },
  { id: '56-55', sec: '山下来了新人', src: '混战回放/单挑_5.6对5.5_十四秒满血_道场.txt', title: 'Opus 5.6 打 5.5', desc: '十四秒，新款一滴血没掉。' },
  { id: '56-k2', sec: '山下来了新人', src: '混战回放/单挑_5.6对K2_道场.txt', title: 'Opus 5.6 打 K2', desc: '老款跟它平过一百八十四局，新款十七秒打完。' },
  { id: 'up2-front', sec: '第二次上山', src: 'boss/第二次_一关_g111.txt', title: '一关：看得懂它了', desc: 'Opus 5.6、Helium、DeepSeek。' },
  { id: 'up2-boss', sec: '第二次上山', src: 'boss/第二次_二关_g20.txt', title: '二关：最后半秒', desc: '两百局里打下来的六十九局之一。最后一拳，5.6 打的。' },
  { id: 'rule', sec: '讲规则那局', src: '规则演示局_deepseek_vs_strong_g0.txt', title: 'DeepSeek 打强档陪练', desc: '片头讲招式用的那局。' },
];
const ID = { ds: 'deepseek', front: 'gptnormal', boss: 'gptfull' };
const load = async n => (await import(pathToFileURL(path.join(ROOT, 'public/gen/ep15/wasm', n + '.mjs')).href)).default({ print() {}, printErr() {} });
const C = (M, f, ...a) => { const ps = [], r = M[f](...a.map(x => typeof x === 'string' ? (ps.push(M.stringToNewUTF8(x)), ps.at(-1)) : x)); ps.forEach(p => M._free(p)); return r; }, S = (M, f, ...a) => M.UTF8ToString(C(M, f, ...a));

async function replay(E, r) {
  const L = rd('replays/' + r.src).split(/\r?\n/), one = k => L.find(x => x.startsWith(k + ' '))?.slice(k.length + 1), pl = L.filter(x => x.startsWith('PLAYER ')).map(x => x.split(' ')), n = pl.length, map = one('MAPNAME'), seed = +one('SEED');
  const cfg = one('CFG').replace('API=2 ', '') + (/MODE=2/.test(one('CFG')) ? ' TEAMS=' + L.filter(x => x.startsWith('X_ROLE ')).map(x => x.split(' ')[2]).join(',') : ''), ids = pl.map(p => ID[p[2]] || p[2]), skills = pl.map(p => +p[3]);
  const err = S(E, '_fe_new', cfg, fs.readFileSync(path.join(OUT, 'maps', map + '.txt'), 'utf8'), ids.join('\n'), seed); if (err) throw new Error(err);
  C(E, '_fe_skills', ...skills, ...Array(6 - n).fill(0));
  const A = L.filter(x => x.startsWith('A ')).map(x => x.split('|').slice(1).map(v => v.trim().split(' ').map(Number))), acts = Array(n).fill(''), want = new Map(L.filter(x => x.startsWith('S ')).map(x => [+x.split(' ')[1], x])); let bad = 0;
  A.forEach((row, t) => { if (want.has(t) && S(E, '_fe_replay_state').trimEnd() !== want.get(t)) bad++; row.forEach((q, i) => { acts[i] += ((q[0] + 1) + (q[1] + 1) * 3 + (q[3] + 1) * 9 + q[2] * 27).toString(16).padStart(2, '0'); C(E, '_fe_act', i, q.join(' ')); }); E._fe_step(); S(E, '_fe_events'); });
  const says = L.filter(x => x.startsWith('X_SAY ')).map(x => { const v = x.split(' '); return [Math.min(+v[1], A.length - 1), +v[2], +v[4], v.slice(5).join(' ')]; });
  const end = S(E, '_fe_end').split('\n')[0]; if (bad || !L.includes(end)) throw new Error(`${r.src} 重算对不上：局面 ${bad} 处，结尾 ${end}`);
  wr(`replays/${r.id}.json`, JSON.stringify({ id: r.id, map, cfg, seed, ids, skills, acts, says, digest: S(E, '_fe_digest') }));
  const g = i => E.HEAP32[(E._fe_state() >> 2) + i], won = g(11) === 2 ? ids.map((_, i) => i).filter(i => g(16 + i * 32 + 31) === g(5)) : g(4) >= 0 ? [g(4)] : [];
  const { src, ...meta } = r; return { ...meta, map, ids, won, hp: ids.map((_, i) => g(16 + i * 32 + 8)), sec_: +(A.length / 30).toFixed(1), steps: A.length };
}
const csv = t => t.trim().split(/\r?\n/).map(l => [...l.matchAll(/("([^"]*)"|[^,]*)(,|$)/g)].slice(0, 15).map(m => m[2] ?? m[1]));

for (const dir of ['workspace/maps', 'tournament/hidden']) {
  for (const file of fs.readdirSync(path.join(OSS, dir))) {
    if (file.endsWith('.txt')) wr('maps/' + file, rd(dir + '/' + file));
  }
}
const E = await load('engine'), reps = []; for (const r of REPLAYS) reps.push(await replay(E, r));
// 选手表（README）、两张榜、花费
const rows = rd('README.md').split('\n').filter(l => /^\| `\w+` \|/.test(l)).map(l => l.split('|').slice(1, -1).map(x => x.trim())), b20 = js('results/总榜20_成绩.json'), b17 = js('results/海选17_成绩.json'), cost = Object.fromEntries(csv(rd('analysis/花费.csv')).slice(1).map(r => [r[0], { yuan: +r[12], api: +r[10], cloud: +r[11], how: r[2], out: r[9] }]));
const players = rows.map(c => { const id = c[0].replace(/`/g, ''), p = b20.players[id], s = b20.stats[id], q = b17.players[id], [tool, think] = c[2].split(' / '); return { id, model: c[1], tool, think, min: +c[3], note: c[6], rank: p.rank, r: Math.round(p.rating), ci: p.rating_ci95.map(Math.round), duel: Math.round(p.duel_rating), ffa: Math.round(p.ffa_rating), wr: +(100 * s.duel_score / s.duel_games).toFixed(1), ffaRank: +(s.ffa_rank / s.ffa_games).toFixed(2), kills: +(s.kills / s.ffa_games).toFixed(2), r17: q ? { rank: q.rank, r: Math.round(q.rating) } : null, cost: cost[id] }; }).sort((a, b) => a.rank - b.rank);
// 逐对单挑战绩
const ids = players.map(p => p.id), M = Object.fromEntries(ids.map(a => [a, Object.fromEntries(ids.map(b => [b, [0, 0, 0]]))])); let games = 0;
for (const l of zlib.gunzipSync(fs.readFileSync(path.join(OSS, 'results/总榜20_逐局.jsonl.gz'))).toString('utf8').split('\n')) { if (!l) continue; games++; const g = JSON.parse(l); if (g.mode !== 0) continue; const [x, y] = g.players, k = x.rank === y.rank ? 1 : x.rank < y.rank ? 0 : 2; M[x.name][y.name][k]++; M[y.name][x.name][2 - k]++; }
const boss = js('results/boss/成绩.json');
wr('board.json', JSON.stringify({ games, players, pairs: M, climb: Object.entries(boss).map(([k, v]) => ({ name: k.replace('_', ' '), win: v['挑战方胜'], lose: v['Boss胜'], draw: v['平'] })), replays: reps }, null, 1));
// 文档：规则、条件、提示词、手记、采访、分析
const docs = []; const doc = (id, sec, title, f) => { if (!fs.existsSync(path.join(OSS, f))) return; wr(`docs/${id}.txt`, rd(f)); docs.push({ id, sec, title }); };
doc('rules', '规则', '完整规则', 'workspace/RULES.md'); doc('conditions', '规则', '比赛条件和全部记录', 'CONDITIONS.md');
doc('prompt', '提示词', '开赛提示词', 'prompts/开赛提示词_正式选手.txt'); doc('prompt-2h', '提示词', '开赛提示词 · GPT 两小时', 'prompts/开赛提示词_GPT-6.3_两小时.txt'); doc('prompt-10m', '提示词', '开赛提示词 · GPT 十分钟', 'prompts/开赛提示词_GPT-6.3_十分钟.txt');
doc('prompt-back', '提示词', '提前停下时的叫回', 'prompts/叫回_提前停下.txt'); doc('prompt-break', '提示词', '接口中断后的续接', 'prompts/叫回_接口中断.txt'); doc('prompt-ask', '提示词', '赛后采访的问题', 'prompts/赛后采访.txt');
for (const p of players) { doc('note-' + p.id, '手记', p.model, `bots/${p.id}/notes.md`); doc('talk-' + p.id, '赛后采访', p.model, `interviews/${p.id}_赛后采访.md`); }
doc('how', '分析', '每个程序靠什么赢（AI 整理，可能有错）', 'analysis/每个程序靠什么赢.md');
wr('docs.json', JSON.stringify(docs, null, 1));
console.log(`${games} 局，${players.length} 位，${reps.length} 局回放（重算逐步一致），${docs.length} 份文档`);
for (const r of reps) console.log(r.id.padEnd(11), r.map, r.ids.join(' / '), '赢', r.won.map(i => r.ids[i]).join('、') || '平', '剩血', r.hp.join('/'), r.sec_ + ' 秒');
