// 跑一个选手程序的 Worker：收文字、回文字，和比赛时的标准输入 / 输出逐字相同（native/fight/fight.hpp）。
let M: any = null;
const call = (fn: string, text: string) => { const p = M.stringToNewUTF8(text); const r = M[fn](p); M._free(p); return r; };
self.onmessage = async (e: MessageEvent) => {
  const m = e.data;
  try {
    if (m.k === 'hello') { M = await (await import(/* @vite-ignore */ m.url)).default({ print() {}, printErr() {} }); self.postMessage({ v: call('_bot_hello', m.text) }); }
    else if (m.k === 'ready') { call('_bot_ready', m.text); self.postMessage({ v: 1 }); }
    else { const t = performance.now(), v = M.UTF8ToString(call('_bot_step', m.text)); self.postMessage({ v, ms: performance.now() - t }); }
  } catch (x: any) { self.postMessage({ err: String(x?.message || x) }); }
};
