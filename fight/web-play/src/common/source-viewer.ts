import { errorHtml, esc, loadingHtml, siteChrome } from './site';
import { highlightSource } from './highlight-src';

export { highlightSource };

export interface SourceViewItem {
  title: string;
  sub: string;
  av?: string;
  docTitle: string;
  pickLabel: string;
  optionsHtml: string;
  actionsHtml?: string;
  translatedHtml?: string;
  kind: 'md' | 'plain' | 'cpp' | 'py';
  text: string;
}

/** 挂载一期看源码页：统一处理 siteChrome、hashchange、下拉切换与滚动置顶 */
export function mountSourcePage(
  epId: string,
  opts: {
    defaultId: string;
    loadingText: string;
    loadFailed: (msg: string) => string;
    resolve: (id: string) => Promise<SourceViewItem | { error: string }>;
  },
) {
  siteChrome(epId);
  const page = document.getElementById('page')!;
  let seq = 0;

  async function show() {
    const my = ++seq;
    const id = decodeURIComponent(location.hash.slice(1)) || opts.defaultId;
    page.innerHTML = loadingHtml(opts.loadingText);
    const item = await opts.resolve(id);
    if (my !== seq) return;
    if ('error' in item) { page.innerHTML = errorHtml(item.error); return; }
    document.title = item.docTitle;
    const normalized = item.text.replace(/\r\n/g, '\n');
    const body = item.kind === 'md' || item.kind === 'plain'
      ? `<pre class="md">${esc(normalized)}</pre>`
      : `<pre class="src">${highlightSource(normalized, item.kind)}</pre>`;
    page.innerHTML = `<div class="wrap"><div class="src-head">${item.av || ''}<div class="grow"><h1>${esc(item.title)}</h1><div class="muted small">${esc(item.sub)}</div>${item.translatedHtml || ''}</div>
      <select class="select" id="pick" aria-label="${esc(item.pickLabel)}">${item.optionsHtml}</select>
      ${item.actionsHtml || ''}</div>${body}</div>`;
    (document.getElementById('pick') as HTMLSelectElement).onchange = (e) => {
      location.hash = (e.target as HTMLSelectElement).value;
    };
    scrollTo(0, 0);
  }

  addEventListener('hashchange', () => { show().catch((e) => { page.innerHTML = errorHtml(opts.loadFailed(e.message)); }); });
  show().catch((e) => { page.innerHTML = errorHtml(opts.loadFailed(e.message)); });
}
