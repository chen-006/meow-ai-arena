import './site.css';
import { esc } from './ui';
export { esc };

const THEME_BTN = `<button class="mw-theme" type="button" data-mw-theme aria-label="切换主题"><svg class="mw-i-system" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.7" aria-hidden="true"><circle cx="12" cy="12" r="8"/><path d="M12 4a8 8 0 0 1 0 16Z" fill="currentColor"/></svg><svg class="mw-i-light" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.7" stroke-linecap="round" aria-hidden="true"><circle cx="12" cy="12" r="4"/><path d="M12 2.5v2m0 15v2M2.5 12h2m15 0h2M5.3 5.3l1.4 1.4m10.6 10.6 1.4 1.4M5.3 18.7l1.4-1.4M17.3 6.7l1.4-1.4"/></svg><svg class="mw-i-dark" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.7" stroke-linejoin="round" aria-hidden="true"><path d="M19.5 14.6A8 8 0 0 1 9.4 4.5a8 8 0 1 0 10.1 10.1Z"/></svg></button>`;

export function siteChrome(_episode: string) {
  if (document.querySelector('.mw-header')) return;
  const pages = [['index.html', '武林大会'], ['play.html', '自己打一架'], ['watch.html', '看它们打'], ['replay.html', '片里那几局'], ['source.html', '代码和手记']];
  const current = location.pathname.split('/').pop() || 'index.html';
  const nav = pages.map(([href, title]) =>
    `<a href="${href}"${current === href ? ' aria-current="page"' : ''}>${title}</a>`).join('');
  document.body.insertAdjacentHTML('afterbegin', `<header class="mw-header"><div class="mw-container mw-header-in">
    <a class="mw-brand" href="./"><img class="mw-logo" src="/mw/logo.svg" alt="">第 15 集</a>
    <nav class="mw-nav" aria-label="本集导航">${nav}</nav>
    <div class="mw-actions">${THEME_BTN}</div>
  </div></header>`);
}

/** 预渲染过的内容区：#page 上有 data-pre 时，客户端只需挂事件，不用重画 */
export const prerendered = (page: HTMLElement) => page.dataset.pre === '1';

if (typeof document !== 'undefined') {
  document.addEventListener('click', (e) => {
    if ((e.target as HTMLElement | null)?.closest('[data-reload]')) location.reload();
  });
}

export function loadingHtml(text = '正在载入…') {
  return `<div class="state"><span class="spinner"></span><span>${esc(text)}</span></div>`;
}
export function errorHtml(msg: string) {
  return `<div class="state error"><b>载入失败</b><span>${esc(msg)}</span><button class="btn" type="button" data-reload>重新载入</button></div>`;
}
