// 选手源码和比赛引擎直接读取本集目录。
import path from 'node:path';
import { fileURLToPath } from 'node:url';
const ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..', '..');
export const BOTS = ['gptfull', 'gptnormal', 'opus56', 'gptfish', 'helium', 'deepseek', 'opus', 'neon', 'doubao', 'glm', 'kimi', 'qwen',
  'minimax', 'mistral', 'mistral5', 'mimo', 'motif', 'k2', 'sarvam', 'cohere'];
const F = ['-std=c++17', '-sINITIAL_MEMORY=33554432', '-sSTACK_SIZE=8388608'];
const BF = ['-sENVIRONMENT=worker,node', '-sEXPORTED_FUNCTIONS=_bot_hello,_bot_ready,_bot_step,_malloc,_free'];
export default {
  id: 'ep15', game: 'fight', title: '第 15 期 · 武林大会',
  root: path.resolve(ROOT, '..'),
  engineShim: 'native/fight/engine_api.cpp',
  botKind: 'api', botShim: 'native/fight/bot_api.cpp', flags: F,
  engineFlags: ['-O2', '-sALLOW_MEMORY_GROWTH=1', '-sMODULARIZE=1', '-sEXPORT_ES6=1', '-sFILESYSTEM=0', '-sEXIT_RUNTIME=0', '-sENVIRONMENT=web,worker,node',
    '-sEXPORTED_RUNTIME_METHODS=UTF8ToString,stringToNewUTF8,HEAPU8,HEAP32', '-sEXPORTED_FUNCTIONS=_malloc,_free'],
  bots: BOTS.map(id => ({ id, src: `bots/${id}/player.cpp`, flags: id === 'mistral' ? [...BF, '-msimd128', '-msse2'] : BF })),
};
