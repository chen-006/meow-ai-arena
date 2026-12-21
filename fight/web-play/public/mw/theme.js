/* 只在当前浏览器保存主题。 */
(function (d, w) {
  var K = 'mw_theme', r = d.documentElement, mq = w.matchMedia('(prefers-color-scheme: dark)');
  var NEXT = { system: 'light', light: 'dark', dark: 'system' }, NAME = { system: '跟随系统', light: '浅色', dark: '深色' };
  function read() {
    try { return localStorage.getItem(K); } catch (e) { return null; }
  }
  function apply(p) {
    if (p !== 'light' && p !== 'dark') p = 'system';
    r.setAttribute('data-mw-pref', p);
    if (p === 'system') r.removeAttribute('data-theme'); else r.setAttribute('data-theme', p);
    return p;
  }
  function save(p) {
    try { localStorage.setItem(K, p); } catch (e) {}
  }
  function theme() { return r.getAttribute('data-theme') || (mq.matches ? 'dark' : 'light'); }
  function sync() {
    var p = r.getAttribute('data-mw-pref'), t = '主题：' + NAME[p] + '，点击切换';
    d.querySelectorAll('[data-mw-theme]').forEach(function (b) { b.setAttribute('aria-label', t); b.title = t; });
    d.dispatchEvent(new CustomEvent('mw:theme', { detail: { pref: p, theme: theme() } }));
  }
  function set(p) { save(apply(p)); sync(); }
  function closeMenus(except) {
    d.querySelectorAll('details.mw-switch[open]').forEach(function (x) { if (x !== except) x.open = false; });
  }

  apply(read());
  r.classList.add('mw-js');

  d.addEventListener('click', function (e) {
    var b = e.target.closest && e.target.closest('[data-mw-theme]');
    if (b) set(NEXT[r.getAttribute('data-mw-pref')]);
    closeMenus(e.target.closest && e.target.closest('details.mw-switch'));
  });
  d.addEventListener('keydown', function (e) {
    if (e.key !== 'Escape') return;
    var o = d.querySelector('details.mw-switch[open]');
    if (o) { o.open = false; o.querySelector('summary').focus(); }
  });
  d.addEventListener('DOMContentLoaded', sync);
  mq.addEventListener && mq.addEventListener('change', sync);
  /* 别的标签页或别的子站改了主题：回到本页时跟上 */
  w.addEventListener('storage', function (e) { if (e.key === K) { apply(e.newValue); sync(); } });
  d.addEventListener('visibilitychange', function () {
    if (!d.hidden) { var p = read() || 'system'; if (p !== r.getAttribute('data-mw-pref')) { apply(p); sync(); } }
  });
  w.MeowShell = { set: set, theme: theme };
})(document, window);
