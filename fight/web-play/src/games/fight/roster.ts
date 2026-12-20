// 选手、名次及常用技能见 fight/results/总榜20_成绩.md。
import { asset } from '../../common/ui';
import type { Info } from './view';
export interface Rival { id: string; name: string; note?: string; char: string; color: string; avatar: string; rank: number; skill: number; line: string }
const av = (n: string) => asset(`img/avatars/ep15/${n}.webp`);
const r = (id: string, name: string, char: string, color: string, rank: number, skill: number, line: string, note?: string): Rival => ({ id, name, char, color, rank, skill, line, note, avatar: av(char) });
export const LIST: Rival[] = [
  r('gptfull', 'GPT-6.3', 'gpt', '#0F9A72', 1, 0, '话最少，一局就出手五六回。占了便宜就往高台上走，你追它就撤。', '两小时'),
  r('gptnormal', 'GPT-6.3', 'gpt', '#0F9A72', 2, 4, '山上那位，写满一小时。你从天上往下落，或者一拳挥空，它早等在那儿了。', '一小时'),
  r('opus56', 'Opus 5.6', 'opus', '#E0553B', 3, 0, '专从你头顶压下来，起跳停半拍再砸。'),
  r('gptfish', 'GPT-6.3', 'gpt', '#0F9A72', 4, 0, '钓鱼的。一下一下出轻拳，就等你抬手挡，一挡重拳就到。', '十分钟'),
  r('helium', 'Helium', 'gemini', '#4A63E0', 5, 4, '一拳把你挑上天，还没落地，链子又把你拽回来。'),
  r('deepseek', 'DeepSeek', 'deepseek', '#3D6BFF', 6, 3, '海选第一。看见破绽，六米开外一刀冲进来；你碰它一下，它闪了。'),
  r('opus', 'Opus 5.5', 'opus', '#E0553B', 7, 4, '链子一拉，接轻拳、挑飞。挡住你一拳，必还一拳。'),
  r('neon', 'Neon', 'gemini', '#7B55E0', 8, 4, '拽过来就是一整套：两记轻拳接挑飞，跳起来再补两下。'),
  r('doubao', '豆包', 'doubao', '#E8473C', 9, 1, '挨了打先扛着，气攒满了，一道光当面轰过来。'),
  r('glm', 'GLM', 'glm', '#3E7BD6', 10, 3, '挑飞、重拳、下砸，专挑重的往你脸上招呼。它几乎不挡。'),
  r('kimi', 'Kimi', 'kimi', '#1FAFCB', 11, 4, '手快，见你举盾，链子就到；胆子小，看见大招就跳。'),
  r('qwen', '千问', 'qwen', '#8660DC', 12, 0, '绕到背后摸你一下就溜，十拳空七拳。'),
  r('minimax', 'MiniMax', 'minimax', '#D9265C', 13, 4, '先翻账本再出手：你爱防就摔你，你爱抢招，它防住再打。'),
  r('mistral', 'Mistral', 'mistral', '#E8731F', 14, 0, '挑飞，绕到背后，再挑飞。单挑打得好看得很。', 'Large 4'),
  r('mistral5', 'Mistral 5', 'mistral', '#E8731F', 15, 5, '推演那套写到一半不要了，退回去背招式：一套轻拳打到底。'),
  r('mimo', 'MiMo', 'mimo', '#F0802A', 16, 0, '贴了脸就一个劲出轻拳，打中了才接得上一记重的。'),
  r('motif', 'Motif', 'motif', '#4B82E1', 17, 3, '站左边还能砍你一刀，换到右边就背过身去砍空气。'),
  r('k2', 'K2', 'k2', '#C08A1E', 18, 0, '一拳不出，光会躲。躲得还真不赖。'),
  r('sarvam', 'Sarvam', 'sarvam', '#1F8F86', 19, 2, '离着三米就伸手抓人，抓了个空，再抓。'),
  r('cohere', 'Cohere', 'cohere', '#E0763C', 20, 0, '一路冲到你脸上就站住，几乎不出手。它把毫米当成了米。'),
];
export const MAP_CN: Record<string, string> = { dojo: '道场', arena4: '演武场', crown6: '王冠庭院', temple4: '古寺', rooftop: '屋顶', harbor4: '港口' };
export const RIVALS: Record<string, Rival> = Object.fromEntries(LIST.map(x => [x.id, x]));
/** 关卡，从容易到难（难度是拿"随手乱打的新手"量的） */
export const LADDER = ['cohere', 'mimo', 'deepseek', 'gptnormal'];
/** 其余十六位，从弱到强 */
export const OTHERS = LIST.filter(x => !LADDER.includes(x.id)).sort((a, b) => b.rank - a.rank).map(x => x.id);
export const fullName = (x: Rival) => x.name + (x.note && x.name !== 'Mistral' ? `（${x.note}）` : x.note ? ' ' + x.note : '');

export const infoOf = (id: string): Info => { const x = RIVALS[id]; return { name: x.name, char: x.char, color: x.color, avatar: x.avatar }; };
/** 上山的两拨人（片里的队伍），you = 你顶替第几位。第二次那拨排前面，默认顶替 DeepSeek：两次上山都有它 */
export const CLIMBS: { id: string; trip: string; ids: string[]; you: number; note: string }[] = [
  ...[2, 0, 1].map(i => ({ id: 'b' + i, trip: '第二次上山', ids: ['opus56', 'helium', 'deepseek'], you: i, note: '片里他们过一关 139 比 61，二阶段 69 比 131。' })),
  ...[0, 1, 2].map(i => ({ id: 'a' + i, trip: '第一次上山', ids: ['deepseek', 'neon', 'opus'], you: i, note: '片里他们过一关 119 比 81，二阶段 9 比 191。' })),
];

/** "你"的造型。二十份程序一共用了十五个造型（GPT 三份同一个，Opus 两代、Gemini 两位、Mistral 两代也各是同一个），加上默认的蓝衣小人 */
export const LOOKS: { char: string; name: string; avatar: string }[] = [
  { char: 'demo_blue', name: '蓝衣小人', avatar: av('you') },
  ...['deepseek', 'kimi', 'qwen', 'glm', 'minimax', 'mimo', 'doubao', 'gptnormal', 'opus', 'neon', 'mistral', 'motif', 'k2', 'sarvam', 'cohere'].map(id => ({ char: RIVALS[id].char, name: id === 'neon' ? 'Gemini' : id === 'opus' ? 'Opus' : RIVALS[id].name, avatar: RIVALS[id].avatar })),
];
export const YOU = { color: '#2E9BE6' };
export const SKILLS = ['闪到对手背后', '隔空一道气，能挡', '摆架势，谁打谁挨', '半个场子一刀冲到', '十米外把人拽过来', '埋在地上，踩了就炸'];
