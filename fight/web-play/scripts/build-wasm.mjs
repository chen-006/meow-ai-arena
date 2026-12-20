import ep from './episodes/ep15.mjs';
import { spawn } from 'node:child_process';
import { createHash } from 'node:crypto';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');

const jobs = 2;
const force = process.argv.includes('--force');
// ---- 找 em++ ----
function findEmcc() {
  const roots = [process.env.EMSDK, 'C:\\tools\\emsdk', path.join(os.homedir(), 'emsdk')].filter(Boolean);
  for (const r of roots) {
    for (const name of process.platform === 'win32' ? ['em++.exe', 'em++.bat'] : ['em++']) {
      const p = path.join(r, 'upstream', 'emscripten', name);
      if (fs.existsSync(p)) return { emcc: p, emsdk: r };
    }
  }
  return { emcc: process.platform === 'win32' ? 'em++.exe' : 'em++', emsdk: null };
}
const { emcc, emsdk } = findEmcc();

function emccEnv() {
  const env = { ...process.env };
  if (emsdk) {
    env.EMSDK = emsdk;
    const extra = [];
    for (const sub of ['node', 'python']) {
      const d = path.join(emsdk, sub);
      if (!fs.existsSync(d)) continue;
      for (const v of fs.readdirSync(d)) {
        const bin = path.join(d, v, sub === 'node' ? 'bin' : '');
        if (fs.existsSync(bin)) extra.push(bin);
      }
    }
    const key = Object.keys(env).find(k => k.toLowerCase() === 'path') || 'PATH';
    env[key] = [path.join(emsdk, 'upstream', 'emscripten'), ...extra, env[key]].join(path.delimiter);
  }
  return env;
}

function run(cmd, args, cwd) {
  return new Promise((resolve) => {
    const p = spawn(cmd, args, { cwd, env: emccEnv(), windowsHide: true, shell: /\.bat$/i.test(cmd) });
    p.on('error', e => resolve({ code: -1, out: String(e) }));
    let out = '';
    p.stdout.on('data', d => (out += d));
    p.stderr.on('data', d => (out += d));
    p.on('close', code => resolve({ code, out }));
  });
}

const OPT = process.env.WASM_OPT || '-O2';
const COMMON = [OPT, '-std=c++20', '-sALLOW_MEMORY_GROWTH=1', '-sSTACK_SIZE=8388608', '-sINITIAL_MEMORY=33554432',
  '-sMODULARIZE=1', '-sEXPORT_ES6=1', '-sFILESYSTEM=0', '-sEXIT_RUNTIME=0',
  '-sEXPORTED_RUNTIME_METHODS=UTF8ToString,stringToNewUTF8,HEAPU8'];
const API_BOT_FLAGS = [...COMMON, '-sENVIRONMENT=worker,node',
  '-sEXPORTED_FUNCTIONS=_arena_abi,_arena_state_size,_arena_state_buf,_arena_init,_arena_decide,_arena_used_ms'];
const sha = (...parts) => {
  const h = createHash('sha256');
  for (const p of parts) h.update(typeof p === 'string' ? p : JSON.stringify(p)).update('\0');
  return h.digest('hex').slice(0, 16);
};

async function pool(items, n, fn) {
  let k = 0;
  const workers = Array.from({ length: Math.min(n, items.length) }, async () => {
    while (k < items.length) { const it = items[k++]; await fn(it); }
  });
  await Promise.all(workers);
}


async function build() {
  const { id: epId, root } = ep;
  const outDir = path.join(ROOT, 'public', 'gen', epId, 'wasm');
  const stage = work;
  fs.mkdirSync(outDir, { recursive: true });
  const incDir = path.join(stage, 'include');
  fs.mkdirSync(incDir);
  fs.copyFileSync(path.join(root, 'workspace', 'fight.hpp'), path.join(incDir, 'fight_core.hpp'));
  fs.copyFileSync(path.join(ROOT, 'native/fight/fight.hpp'), path.join(incDir, 'fight.hpp'));
  const incHash = sha(...['fight_core.hpp', 'fight.hpp'].map(f => fs.readFileSync(path.join(incDir,f), 'utf8')));
  const stampFile = path.join(outDir, 'stamps.json');
  const stamps = fs.existsSync(stampFile) ? JSON.parse(fs.readFileSync(stampFile, 'utf8')) : {};
  const { out: ver } = await run(emcc, ['--version'], stage);
  const emver = (ver.split('\n').find(l => /^(emcc|em\+\+) \(Emscripten/.test(l)) || '').trim();
  if (!emver) throw new Error('找不到 em++。请安装 emsdk 并设置 EMSDK 环境变量。\n' + ver);
  console.log(`[${epId}] ${emver}  ${OPT}`);

  const extra = ep.flags || [];
  const targets = [];
  if (ep.engineShim) {
    const engineSrc = fs.readFileSync(path.join(ROOT, ep.engineShim), 'utf8');
    targets.push({ id: 'engine', files: { 'engine_api.cpp': engineSrc }, flags: [...ep.engineFlags, ...extra] });
  }
  const botShim = fs.readFileSync(path.join(ROOT, ep.botShim), 'utf8');
  for (const b of ep.bots) {
    const src = fs.readFileSync(path.resolve(root, b.src), 'utf8');
    const defs = [...(b.defines || []).map(d => '-D' + d), ...(b.flags || [])];
    targets.push({ id: b.id, files: { 'bot.cpp': src, 'bot_api.cpp': botShim }, flags: [...API_BOT_FLAGS, ...extra, ...defs] });
  }

  const failed = [];
  let built = 0, cached = 0;
  await pool(targets, jobs, async (t) => {
    const key = sha(emver, incHash, t.files, t.flags);
    const js = path.join(outDir, t.id + '.mjs'), wasm = path.join(outDir, t.id + '.wasm');
    if (!force && stamps[t.id] === key && fs.existsSync(js) && fs.existsSync(wasm)) { cached++; return; }
    const dir = path.join(stage, t.id);
    fs.mkdirSync(dir, { recursive: true });
    for (const [name, text] of Object.entries(t.files)) fs.writeFileSync(path.join(dir, name), text);
    const t0 = Date.now();
    const r = await run(emcc, [...t.flags, '-I../include', ...Object.keys(t.files), '-o', t.id + '.mjs'], dir);
    if (r.code !== 0) { failed.push(t.id); console.log(`[${epId}] ✗ ${t.id}\n${r.out}`); return; }
    fs.copyFileSync(path.join(dir, t.id + '.mjs'), js);
    fs.copyFileSync(path.join(dir, t.id + '.wasm'), wasm);
    stamps[t.id] = key;
    built++;
    const kb = (fs.statSync(wasm).size / 1024).toFixed(0);
    console.log(`[${epId}] ✓ ${t.id}  ${kb} KB  ${((Date.now() - t0) / 1000).toFixed(1)}s` + (r.out.trim() ? '  （有警告）' : ''));
  });
  fs.writeFileSync(stampFile, JSON.stringify(stamps, null, 1));
  console.log(`[${epId}] 新编 ${built} 个，沿用缓存 ${cached} 个` + (failed.length ? `，失败 ${failed.length} 个：${failed.join('、')}` : ''));
  return failed.length === 0;
}

const work = fs.mkdtempSync(path.join(os.tmpdir(), 'fight-wasm-'));
try {
  if (!await build()) process.exitCode = 1;
} finally {
  fs.rmSync(work, { recursive: true, force: true });
}
