// 轻量 C++ / Python 词法上色（各期源码页与排位赛新手指引共用，不引入 site.css）
import { esc } from './ui';

const CPP_KW = new Set((
  'auto bool break case char const constexpr continue default do double else enum extern false float for if inline int long namespace ' +
  'nullptr return short signed sizeof static static_cast struct switch template true typedef typename uint8_t uint16_t uint32_t uint64_t int8_t int16_t ' +
  'int32_t int64_t unsigned using void while class public private operator size_t i64'
).split(' '));

const PY_KW = new Set((
  'and as assert break class continue def del elif else except False finally for from global if import in is lambda None nonlocal not or ' +
  'pass raise return True try while with yield self'
).split(' '));

/** 输出逐行 <span class="l"> HTML（跨行注释/字符串自动在每行闭合重开） */
export function highlightSource(src: string, lang: 'cpp' | 'py' = 'cpp'): string {
  const out: string[] = [];
  const re = lang === 'py'
    ? /(#[^\n]*)|("""[\s\S]*?"""|'''[\s\S]*?'''|"(?:\\.|[^"\\\n])*"|'(?:\\.|[^'\\\n])*')|(^[ \t]*@[^\n]*)|([A-Za-z_]\w*)/gm
    : /(\/\/[^\n]*|\/\*[\s\S]*?\*\/)|("(?:\\.|[^"\\\n])*"|'(?:\\.|[^'\\\n])*')|(^[ \t]*#[^\n]*)|([A-Za-z_]\w*)/gm;
  const KW = lang === 'py' ? PY_KW : CPP_KW;
  let last = 0;
  let m: RegExpExecArray | null;
  while ((m = re.exec(src))) {
    out.push(esc(src.slice(last, m.index)));
    const t = esc(m[0]);
    if (m[1]) out.push(`<span class="c">${t}</span>`);
    else if (m[2]) out.push(`<span class="s">${t}</span>`);
    else if (m[3]) out.push(`<span class="p">${t}</span>`);
    else out.push(KW.has(m[0]) ? `<span class="k">${t}</span>` : t);
    last = m.index + m[0].length;
    if (m[0].length === 0) re.lastIndex++;
  }
  out.push(esc(src.slice(last)));
  const lines = out.join('').split('\n');
  let open = '';
  return lines.map((l) => {
    const line = open + l;
    const opens = (line.match(/<span class="[a-z]">/g) || []).length;
    const closes = (line.match(/<\/span>/g) || []).length;
    const unclosed = opens > closes;
    const res = `<span class="l">${line}${unclosed ? '</span>' : ''}</span>`;
    open = unclosed ? (line.match(/<span class="[a-z]">(?![\s\S]*<span class="[a-z]">)/) || [''])[0] : '';
    return res;
  }).join('');
}
