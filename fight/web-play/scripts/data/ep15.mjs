// 将本集数据、源文件和回放放进 Vite 静态目录。
import fs from 'node:fs'; import path from 'node:path'; import { fileURLToPath } from 'node:url';
const ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..', '..'), SRC = path.join(ROOT, 'scripts/data/ep15_src'), OUT = path.join(ROOT, 'public/gen/ep15');
const put = (f, d) => { const p = path.join(OUT, f); fs.mkdirSync(path.dirname(p), { recursive: true }); fs.writeFileSync(p, d); }, ls = d => fs.readdirSync(d).filter(f => fs.statSync(path.join(d, f)).isFile());
export default async function build() {
  for (const d of ['replays', 'src', 'docs', 'maps']) fs.rmSync(path.join(OUT, d), { recursive: true, force: true });
  const b = JSON.parse(fs.readFileSync(path.join(SRC, 'board.json'), 'utf8')), docs = JSON.parse(fs.readFileSync(path.join(SRC, 'docs.json'), 'utf8'));
  for (const p of b.players) { const t = fs.readFileSync(path.join(ROOT, '..', 'bots', p.id, 'player.cpp'), 'utf8'); p.lines = t.split('\n').length; put(`src/${p.id}.txt`, t); }
  put('src/engine.txt', fs.readFileSync(path.join(ROOT, '..', 'workspace/fight.hpp')));
  put('data.json', JSON.stringify({ ...b, docs }));
  for (const [from, to] of [['replays', 'replays'], ['docs', 'docs'], ['maps', 'maps']]) for (const f of ls(path.join(SRC, from))) put(`${to}/${f}`, fs.readFileSync(path.join(SRC, from, f)));
  console.log(`[ep15] 榜单 ${b.players.length} 位，回放 ${b.replays.length} 局，文档 ${docs.length} 份`);
}

await build();
