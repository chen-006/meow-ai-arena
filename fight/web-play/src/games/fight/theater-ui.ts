// 放映条（回放和"看它们打"共用）：播放 / 暂停、四档速度、时间轴（带倒下和大招的记号）、一步一步走、程序看到的样子、声音、全屏。
import { Projector } from './theater';
import type { Arena } from './arena';
import { sfx } from './sfx';

const SPEEDS = [0.25, 0.5, 1, 2];
export function transport(box: HTMLElement, a: Arena, P: Projector) {
  const bar = document.createElement('div'); bar.className = 'fg-trans';
  bar.innerHTML = `<button data-a="play" class="pl" aria-label="播放或暂停"></button><div class="tl"><div class="bf"></div><div class="mk"></div><input type="range" min="0" max="1800" step="0.5" value="0" aria-label="进度"></div><span class="tm"></span>
    <span class="sg" role="radiogroup" aria-label="速度">${SPEEDS.map(s => `<button data-s="${s}" aria-pressed="${s === 1}">${s}×</button>`).join('')}</span><button data-a="echo" aria-pressed="false" title="每个人 0.2 秒以前的样子，也就是对手此刻看见的">程序看到的</button><button data-a="snd" aria-pressed="${sfx.on}">声音</button><button data-a="full">全屏</button>`;
  box.append(bar);
  const q = <T extends HTMLElement>(s: string) => bar.querySelector<T>(s)!, r = q<HTMLInputElement>('input'), pl = q('.pl'), tm = q('.tm'), bf = q('.bf'), mk = q('.mk');
  let marked = -1, drag = false;
  const ICON = { play: '<svg viewBox="0 0 24 24"><path d="M7 4v16l13-8z"/></svg>', pause: '<svg viewBox="0 0 24 24"><path d="M6 4h4v16H6zM14 4h4v16h-4z"/></svg>', again: '<svg viewBox="0 0 24 24"><path d="M12 5V1L6 6l6 5V7a5 5 0 1 1-5 5H5a7 7 0 1 0 7-7z"/></svg>' };
  const max = () => (P.show?.done ? P.end : 1800 + Projector.TAIL);
  const draw = () => {
    const s = P.show, m = max(); r.max = String(m); if (!drag) r.value = String(P.g); r.style.setProperty('--p', `${100 * P.g / m}%`); bf.style.width = `${100 * Math.min(1, (s?.done ? m : P.len) / m)}%`;
    tm.textContent = `${(Math.min(P.g, P.len) / 30).toFixed(1)} 秒`; const ic = P.playing ? 'pause' : P.g >= P.end - 0.02 && s?.done ? 'again' : 'play'; if (pl.dataset.i !== ic) { pl.dataset.i = ic; pl.innerHTML = ICON[ic]; }
    if (s?.done && marked !== P.len) { marked = P.len; mk.innerHTML = s.marks().map(x => `<i class="${x.k}" style="left:${100 * x.s / m}%;--c:${s.infos[x.who].color}" title="${s.infos[x.who].name}${x.k === 'ko' ? ' 倒下' : ' 放大招'} · ${(x.s / 30).toFixed(1)} 秒"></i>`).join(''); }
  };
  P.onTick = draw;
  const toggle = () => { if (!P.show) return; sfx.resume(); if (!P.playing && P.show.done && P.g >= P.end - 0.02) P.seek(0); P.playing = !P.playing; draw(); };
  const speed = (v: number) => { P.speed = v; bar.querySelectorAll('[data-s]').forEach(b => b.setAttribute('aria-pressed', String(+(b as HTMLElement).dataset.s! === v))); };
  const nudge = (d: number) => { P.playing = false; P.seek(Math.max(0, Math.round(P.g + d))); };
  const full = () => { if (document.fullscreenElement) void document.exitFullscreen(); else void box.requestFullscreen?.().then(() => (screen.orientation as any)?.lock?.('landscape')).catch(() => {}); };
  const lim = (v: number) => (P.show?.done ? v : Math.min(v, P.len - 2));
  r.oninput = () => { drag = true; P.seek(lim(+r.value)); }; r.onchange = () => { drag = false; r.blur(); };
  bar.onclick = e => {
    const b = (e.target as HTMLElement).closest<HTMLElement>('button'); if (!b) return; sfx.resume(); const d = b.dataset;
    if (d.s) speed(+d.s); else if (d.a === 'play') toggle(); else if (d.a === 'echo') { const v = a.view; v.echoOn = !v.echoOn; b.setAttribute('aria-pressed', String(v.echoOn)); } else if (d.a === 'snd') { sfx.set(!sfx.on); b.setAttribute('aria-pressed', String(sfx.on)); } else if (d.a === 'full') full();
    b.blur();
  };
  addEventListener('keydown', e => {
    if (!P.show || box.classList.contains('picking') || e.ctrlKey || e.metaKey || e.altKey || (e.target as HTMLElement)?.closest?.('select,textarea')) return;
    if (e.code === 'Space') toggle(); else if (e.code === 'ArrowRight') nudge(e.shiftKey ? 60 : 1); else if (e.code === 'ArrowLeft') nudge(e.shiftKey ? -60 : -1); else if (/^Digit[1-4]$/.test(e.code)) speed(SPEEDS[+e.code.slice(5) - 1]); else if (e.code === 'KeyF') full(); else return; e.preventDefault();
  });
  box.addEventListener('click', e => { if ((e.target as HTMLElement).closest('.fg-trans,.fg-panel,.fg-veil,button') || box.classList.contains('picking')) return; toggle(); });
  return { el: bar, draw, speed, reset() { marked = -1; mk.innerHTML = ''; bar.querySelector('[data-a=echo]')!.setAttribute('aria-pressed', 'false'); a.view.echoOn = false; } };
}
