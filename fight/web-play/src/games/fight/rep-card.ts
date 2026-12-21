// 一局回放的小卡片（期页和回放页共用；不碰 3D，预渲染时也能用）
import { esc } from '../../common/ui';
import { RIVALS, MAP_CN } from './roster';
import type { RepMeta } from './data';
export const repCard = (r: RepMeta, on = false, base = '') => `<a class="fg-rep${on ? ' on' : ''}" data-r="${r.id}" href="${base}#${r.id}"><span class="fc">${r.ids.map(i => `<img src="${RIVALS[i]?.avatar || RIVALS.cohere.avatar.replace('cohere', 'you')}" alt="" loading="lazy" style="--c:${RIVALS[i]?.color || '#8a8f98'}">`).join('')}</span><b>${esc(r.title)}</b><i>${esc(r.desc)}</i><small>${MAP_CN[r.map] || r.map} · ${Math.round(r.sec_)} 秒</small></a>`;
