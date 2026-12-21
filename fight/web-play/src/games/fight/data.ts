// public/gen/ep15/data.json（scripts/data/ep15.mjs 生成；数字全部来自开源整理那份的成绩表和逐局结果）
import { genUrl } from '../../common/wasm';
export interface Cost { yuan: number; api: number; cloud: number; how: string; out: string }
export interface PlayerRow { id: string; model: string; tool: string; think: string; min: number; note: string; rank: number; r: number; ci: [number, number]; duel: number; ffa: number; wr: number; ffaRank: number; kills: number; r17: { rank: number; r: number } | null; cost: Cost; lines: number }
export interface RepMeta { id: string; sec: string; title: string; desc: string; at?: number; map: string; ids: string[]; won: number[]; hp: number[]; sec_: number; steps: number }
export interface DocMeta { id: string; sec: string; title: string }
export interface Data { games: number; players: PlayerRow[]; pairs: Record<string, Record<string, [number, number, number]>>; climb: { name: string; win: number; lose: number; draw: number }[]; replays: RepMeta[]; docs: DocMeta[] }
let p: Promise<Data> | null = null;
export const loadData = () => (p ||= fetch(genUrl('ep15/data.json')).then(r => { if (!r.ok) throw new Error('数据没载入（' + r.status + '）'); return r.json(); }));
