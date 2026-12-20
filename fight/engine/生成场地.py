r"""第 13 集格斗对决的 9 张场地（12-01 地图重做：每张按主题专门设计）。场地文件可以直接手改；这个脚本是设计稿 + 检查工具。
用法：python 生成场地.py            公开场地写到 workspace\maps\，赛时保密的写到 tournament\hidden\，打印字符图和检查结果并画总览图（在 engine\ 下运行）
平台写法（单位：米）：(高度, 左端, 右端) 只写左半边，右半边自动镜像；中间平台写 (高度, 半宽)。
出生点：一对一 (高度, x)，自动镜像成 2 号；四人图再给 3/4 号一组 (高度, x)。高度 = 落在哪一层（0 = 地面）。

引擎能表达的地形只有"地面 + 单向平台（水平线段）+ 左右墙 + 天花板"（RULES 第 4 节）。所以：
- 断开的桥、楼顶之间的街巷 = 同一高度的两块平台中间留缺口，掉下去落到地面（河床、街道）；
- 楼阁、高塔 = 一层层叠起来的平台（从下面能跳穿上去）；货箱 = 一级级的矮平台。
检查（照陪练导航的规则，保证陪练和一般写法都走得到每一块）：往上 ≤ 5.3 米且左右错开不超过 1.2 米能直接跳上；
同高或高 2 米以内、隔着 ≤ 4.5 米的缺口能跳过去；往下随便。还查出生点在场地上、平台不碰天花板、左右对称、
最低的平台不低于 2.5 米（渲染器的平台厚 0.5 米、人高 1.8 米：再低的话站在平台下面的人会被平台挡住半个身子）。"""
from pathlib import Path

CELL = 0.5
MAPS = {
    # ================= 一对一：32×16 米 =================
    'dojo': dict(
        title='道场', theme='dojo', public=True, W=32, H=16,
        plats=[(2.5, 0.5, 6.5), (8.5, 7.5, 12)], mids=[(5, 3.5), (11.5, 3)], spawn=[(0, 8)],
        feature='地面对拼的标准场：一大片木地板，两侧靠墙一级矮台，头顶一根横梁、一块匾额，平台少而规整。',
        spots='两侧矮台（2.5 米，贴墙）——被逼到墙角时能踩上去换个角度；中间横梁（5 米，7 米长）——下砸点；侧梁 8.5 米、匾额 11.5 米——高处观望位。',
        skills='地面开阔，气功波、突进斩的直线打得满；矮台贴墙，被压在角落时能踩上去换角度。实测（强档两两）瞬身、突进斩各 60%，架势反击 39%、地雷 40% 偏弱，和 9 张图的平均差不多——这是最"中性"的一张。'),
    'rooftop': dict(
        title='屋顶', theme='rooftop', public=False, W=32, H=16,
        plats=[(3.5, 0, 6), (5.5, 8.5, 12.5), (8.5, 2, 5.5)], mids=[(4, 2), (9, 2)], spawn=[(5.5, 10.5)],
        feature='高低错落的五栋楼顶，楼与楼之间隔着 1.5～2.5 米的街巷：在楼顶之间跳着追打，掉到街上就挨上面的人砸。',
        spots='两侧矮楼 3.5 米（贴墙）、高楼 5.5 米（出生在这）、中间小楼 4 米；左右水塔 8.5 米、中间天线 9 米；地面是街道。',
        skills='楼顶高度各不相同，气功波、光束很难和对手在同一高度；锁链能把街上的人拉上楼顶、把楼顶的人拉下来；下砸和挑飞的机会多。实测平台上的时间 14.5%（旧图 9.5%）；瞬身 63% 最强、架势反击 40% 最弱。'),
    'bamboo': dict(
        title='竹林', theme='bamboo', public=False, W=32, H=16,
        plats=[(3, 1, 3.5), (9, 1, 3.5), (5, 4.5, 7), (11, 4.5, 7), (2.5, 8, 10.5), (7.5, 8, 10.5), (4, 11.5, 14), (10, 11.5, 14)],
        mids=[(6.5, 1), (12.5, 1)], spawn=[(0, 9)],
        feature='竹梢上的落脚点：18 块 2.5 米宽的窄平台交错排成五列、每列两层，上下穿梭很快，但哪一块都站不稳。',
        spots='五列竹枝（x≈2、6、9、13、16 米和镜像），每列一高一低错开 2.5～6 米；最高 12.5 米在正中；地面是竹林空地。',
        skills='落脚点又窄又多，跳上跳下就能换高度，气功波难打；空中时间最多（47.6%）。原以为地雷能封住窄平台，实测反而最吃亏（33%，对手换一块落脚点就绕开了），瞬身绕背最好用（66%）。'),
    'bridge': dict(
        title='断桥', theme='bridge', public=False, W=32, H=16,
        plats=[(5, 1, 14), (8.5, 4, 7), (8.5, 10.5, 13.5)], mids=[(2.5, 1)], spawn=[(5, 7)],
        feature='高处一座断成两半的桥：5 米高的桥面中间断开 4 米，要助跑跳或二段跳才过得去，掉下去就到了河床（地面）。',
        spots='两段桥面（5 米高、13 米长，出生在桥上）；断口 x=14～18 米，中间一块河石（2.5 米）；断口两边的残拱（8.5 米）隔着 5 米，只有二段跳过得去；两侧桥灯 8.5 米。',
        skills='桥面长而平，突进斩打得远；断口是天然的分界线，锁链能隔着断口把人拉过来，瞬身能直接闪到断口对面；掉进河床的人头顶就是桥面，容易被下砸。墙收到最后，剩下的 3 米正好是断口和河石。实测陪练过断口约三分之一是直接跳过去、三分之二是下河床再爬上来；瞬身 64% 最强、地雷 36% 最弱。'),
    'dock': dict(
        title='码头', theme='dock', public=False, W=32, H=16,
        plats=[(2.5, 0, 6), (4.5, 0, 4), (6.5, 0, 2), (2.5, 9, 13), (4.5, 10, 12), (8, 5, 11)], mids=[(10, 4)], spawn=[(2.5, 11)],
        feature='高低错落的货箱：两边各有一堆靠墙的台阶货箱和一堆矮货箱，一步一层，近身换层缠斗；中间是开阔的岸边空地，头顶一根吊臂。',
        spots='靠墙货箱三级（2.5、4.5、6.5 米）；中间两侧矮货箱两级（2.5、4.5 米，出生在这）；吊臂 8 米、吊车顶 10 米（8 米长，在正中）。',
        skills='货箱 2 米一级，一跳就上一层，站上去就躲开地面的气功波、走下来又能打；吊车顶是正中的高点，墙收拢后下砸好用。实测空中时间 48.8%（9 张里最多之一）；瞬身 60%、气功波 58% 强，地雷 36%、架势反击 40% 弱。'),
    'tower': dict(
        title='高塔', theme='tower', public=False, W=32, H=16,
        plats=[(2.5, 3.5, 7)], mids=[(3, 5), (6, 4), (9, 3), (12, 2)], spawn=[(0, 7.5)],
        feature='正中一座四层塔，每层高 3 米、越往上越窄（10 米 → 4 米）；塔外是空地。墙收拢以后只剩塔身，战斗变成一层层往上爬。',
        spots='塔的四层：3 米（10 米宽）、6 米（8 米）、9 米（6 米）、12 米（4 米）；两侧各一块 2.5 米高的矮台；出生在塔外地面。',
        skills='层与层正上正下叠着，挑飞、下砸最吃香；同层宽度有限，气功波只在底层打得远。实测平台上的时间 24.3%（一对一里最多），技能最平均：突进斩 60% 最高，瞬身降到 55%，地雷 48%（别的图 36～40%），架势反击 40% 最低。'),
    # ================= 四人混战：28×18 米 =================
    # 出生点 1、2 号是一对（左右镜像），3、4 号是一对。都靠中间，开局就碰面（第 9 节"四人局收紧"的要求：四人都在时包围盒小）。
    'arena4': dict(
        title='演武场', theme='dojo', public=True, W=28, H=18,
        plats=[(4.5, 0, 4.5), (7.5, 0, 4), (6.5, 8.5, 12), (10, 4, 7.5)], mids=[(2.5, 6)], spawn=[(2.5, 8.5), (6.5, 9.5)],
        feature='中间一座 12 米宽、2.5 米高的擂台，擂台上方两段门梁（6.5 米）在正中断开 4 米，两侧贴墙两层看台和灯架：台上、台下、梁上三层同时开打。',
        spots='擂台 2.5 米（1、2 号出生在台上）；门梁 6.5 米、各 3.5 米长、中间缺口 4 米（3、4 号出生在梁上）；看台 4.5 米、7.5 米（贴墙）；灯架 10 米。',
        skills='擂台大而平，适合正面对拼和投技；门梁就在擂台上方，下砸和挑飞频繁，梁上的人隔着缺口能互相放气功波；看台贴墙，躲上去放风筝的人会被收缩的墙挤回擂台。'),
    'temple4': dict(
        title='古寺', theme='temple', public=False, W=28, H=18,
        plats=[(2.5, 1, 8), (6, 0, 9), (9.5, 1.5, 6.5), (13, 0.5, 7.5)], mids=[(5, 2.5), (9, 1.5)],
        spawn=[(0, 8), (6, 7.5)],
        feature='左右两座对称的楼阁，屋檐比楼板宽一圈、一层层往上收；中间庭院上方悬着一座钟楼，从屋檐跳过 2.5 米的缺口、或从地面二段跳上去。',
        spots='楼阁：楼板 2.5 米、屋檐 6 米（伸到 9 米）、二楼 9.5 米、屋顶 13 米；钟楼 5 米（5 米宽，在正中）、钟楼顶 9 米；1、2 号出生在庭院，3、4 号在屋檐上。',
        skills='楼阁里上下叠层，挑飞、下砸、锁链拉人多；钟楼在正中，墙收拢后是最后的高点，站在上面的人会被下面挑飞、被锁链拉下来；庭院开阔，气功波和突进斩在这里好用。'),
    'crown6': dict(
        title='王冠庭院', theme='dojo', public=True, W=30, H=18,
        plats=[(2.5,0,5),(5.5,5,9.5),(3,10,14),(8.5,1,6),(11,7,11)],
        mids=[(8,2.5)], spawn=[(0,10.5),(3,12.5),(5.5,7)],
        feature='地面、内台、侧台三对出生点随人数逐对启用，中央断口供换层，适用于 2 至 6 人个人战和组队。',
        spots='内台间距 2 米，侧台高 5.5 米，上层横梁高 8 米。',
        skills='多队近身时注意友伤。'),
    'harbor4': dict(
        title='港口', theme='dock', public=False, W=28, H=18,
        plats=[(2.5, 0, 5), (4, 6.5, 10), (6.5, 7.5, 9.5)], mids=[(2.5, 2.5), (9.5, 8), (13, 1.5)], spawn=[(0, 10), (4, 8)],
        feature='一条 16 米长的吊臂横贯 9.5 米高空：上面的人能一路追打、往下砸，下面的人用锁链往下拉；地面是低矮的栈桥和集装箱。',
        spots='吊臂 9.5 米（x 6～22 米）、驾驶室 13 米；集装箱 4、6.5 米（两侧，3、4 号出生在 4 米上）；栈桥 2.5 米（两侧贴墙和正中）；1、2 号出生在地面。',
        skills='吊臂又长又高，在上面放气功波能打满全场同一高度的人；下砸、锁链（从地面勾吊臂）和挑飞是上下之争的关键；集装箱两层，换层躲波方便。'),
}


def build(cfg):
    W, H = int(cfg['W'] / CELL), int(cfg['H'] / CELL)
    g = [['.'] * W for _ in range(H)]

    def row_of(h):  # 上表面高 h 米 → 行号
        return H - int(round(h / CELL))

    def put(h, c0, c1):
        r = row_of(h)
        for c in range(c0, c1):
            assert g[r][c] == '.', ('平台重叠', cfg['title'], h)
            g[r][c] = '='

    for h, x0, x1 in cfg['plats']:
        c0, c1 = int(round(x0 / CELL)), int(round(x1 / CELL))
        assert c1 <= W // 2, ('左半边的平台越过了中线，写成中间平台', cfg['title'], h, x0, x1)
        put(h, c0, c1)
        put(h, W - c1, W - c0)
    for h, hw in cfg['mids']:
        put(h, W // 2 - int(round(hw / CELL)), W // 2 + int(round(hw / CELL)))
    marks = '123456'
    for k, (h, x) in enumerate(cfg['spawn']):
        c = int(round(x / CELL))
        r = row_of(h) - 1 if h > 0 else H - 1
        assert h == 0 or g[r + 1][c] == '=', ('出生点下面没有平台', cfg['title'], h, x)
        g[r][c] = marks[2 * k]
        g[r][W - 1 - c] = marks[2 * k + 1]
    return [''.join(x) for x in g]


def surfaces(rows):
    """和引擎 parse_map 一样从格子读平台：[(x0, x1, y)] 米；0 号 = 地面。"""
    H, W = len(rows), len(rows[0])
    S = [(0.0, W * CELL, 0.0)]
    for r, s in enumerate(rows):
        c = 0
        while c < W:
            if s[c] == '=':
                e = c
                while e + 1 < W and s[e + 1] == '=':
                    e += 1
                S.append((c * CELL, (e + 1) * CELL, (H - r) * CELL))
                c = e + 1
            else:
                c += 1
    return S


def edge(S, a, b):
    """陪练导航（陪练\\ai.hpp Nav）的连通规则。"""
    (ax0, ax1, ay), (bx0, bx1, by) = S[a], S[b]
    if by > ay and by - ay <= 5.3 and max(ax0, bx0 - 1.2) <= min(ax1, bx1 + 1.2):
        return '上'
    if by < ay and max(ax0 - 0.9, bx0) <= min(ax1 + 0.9, bx1):
        return '下'
    gap = max(bx0 - ax1, ax0 - bx1)
    if a and b and 0 < gap <= 4.5 and by - ay <= 2.0 and ay - by <= 6.0:
        return '跳'
    return ''


def check(name, cfg, rows):
    S = surfaces(rows)
    H = len(rows) * CELL
    msg = []
    if any(r != r[::-1].translate(str.maketrans('123456', '214365')) for r in rows):
        msg.append('不左右对称')
    seen = {0}
    st = [0]
    while st:
        a = st.pop()
        for b in range(len(S)):
            if b not in seen and edge(S, a, b):
                seen.add(b)
                st.append(b)
    miss = [S[k] for k in range(len(S)) if k not in seen]
    if miss:
        msg.append('陪练走不到：' + ', '.join('%.1f 米高 x %.1f～%.1f' % (y, x0, x1) for x0, x1, y in miss))
    top = max(y for _, _, y in S)
    low = min(y for _, _, y in S[1:])
    if low < 2.5:
        msg.append('最低平台 %.1f 米，低于 2.5 米（渲染时会挡住站在下面的人）' % low)
    if top > H - 2.3:
        msg.append('最高平台 %.1f 米离天花板不到 2.3 米' % top)
    leaps = sum(1 for a in range(1, len(S)) for b in range(1, len(S)) if edge(S, a, b) == '跳') // 2
    return msg, len(S) - 1, top, leaps


def preview(out, items):
    from PIL import Image, ImageDraw, ImageFont
    sc = 22
    cw, ch = 32 * sc + 40, 18 * sc + 150
    cols = 3
    img = Image.new('RGB', (cols * cw, ((len(items) + cols - 1) // cols) * ch), (24, 26, 32))
    d = ImageDraw.Draw(img)
    f1 = ImageFont.truetype(r'C:\Windows\Fonts\NotoSansSC-VF.ttf', 22)
    f2 = ImageFont.truetype(r'C:\Windows\Fonts\NotoSansSC-VF.ttf', 14)
    for i, (name, cfg, rows) in enumerate(items):
        ox, oy = (i % cols) * cw + 20, (i // cols) * ch + 44
        W, H = cfg['W'], cfg['H']
        d.text((ox, oy - 38), '%s %s%s  %g×%g 米' % (cfg['title'], name, '（公开）' if cfg['public'] else '', W, H), fill=(255, 255, 255), font=f1)
        d.rectangle((ox, oy, ox + W * sc, oy + H * sc), fill=(40, 46, 58), outline=(120, 120, 130))
        for m in range(0, int(H) + 1, 3):  # 每 3 米一条淡线
            d.line((ox, oy + (H - m) * sc, ox + W * sc, oy + (H - m) * sc), fill=(52, 58, 72))
        cx = W / 2  # 墙收到最后剩下的 3 米
        d.rectangle((ox + (cx - 1.5) * sc, oy, ox + (cx + 1.5) * sc, oy + H * sc), outline=(200, 90, 90))
        for x0, x1, y in surfaces(rows)[1:]:
            yy = oy + (H - y) * sc
            d.rectangle((ox + x0 * sc, yy, ox + x1 * sc, yy + 4), fill=(230, 190, 110))
        d.line((ox, oy + H * sc, ox + W * sc, oy + H * sc), fill=(150, 200, 120), width=4)
        for r, s in enumerate(rows):
            for c, chh in enumerate(s):
                if chh in '123456':
                    x, y = (c + 0.5) * CELL, (len(rows) - r - 1) * CELL
                    S = surfaces(rows)
                    fy = max([yy for x0, x1, yy in S if x0 <= x <= x1 and yy <= y + 0.01] or [0])
                    px, py = ox + x * sc, oy + (H - fy) * sc
                    d.rectangle((px - 0.35 * sc, py - 1.8 * sc, px + 0.35 * sc, py), fill=(90, 170, 255) if chh in '135' else (255, 110, 110))
                    d.text((px - 4, py - 1.8 * sc - 18), chh, fill=(255, 255, 255), font=f2)
        t = cfg['feature']
        lines = [t[k:k + 46] for k in range(0, len(t), 46)]
        for k, ln in enumerate(lines[:4]):
            d.text((ox, oy + H * sc + 8 + k * 19), ln, fill=(215, 215, 220), font=f2)
    img.save(out)


if __name__ == '__main__':
    here = Path(__file__).resolve().parent
    items = []
    bad = 0
    for name, cfg in MAPS.items():
        rows = build(cfg)
        W, H = len(rows[0]), len(rows)
        kind = '四人混战（也可一对一，用 1、2 号出生点）' if len(cfg['spawn']) > 1 else '一对一'
        txt = [f'// {cfg["title"]}：{W * CELL:g}×{H * CELL:g} 米，左右对称，{kind}。. 空  = 平台（上表面 = 这一格的上边）  1..4 出生点',
               f'// {cfg["feature"]}',
               f'NAME {name}', f'TITLE {cfg["title"]}', f'THEME {cfg["theme"]}', 'CELL 500', f'GRID {W} {H}'] + rows
        if name=='crown6':
            txt=txt[2:]  # 保持已测版本的文件字节
        d = here.parent / ('workspace/maps' if cfg['public'] else 'tournament/hidden')
        d.mkdir(parents=True, exist_ok=True)
        for other in (here.parent / 'workspace/maps', here.parent / 'tournament/hidden'):  # 公开 / 隐藏换了边时删掉另一边的旧文件
            if other != d and (other / f'{name}.txt').exists():
                (other / f'{name}.txt').unlink()
        data='\n'.join(txt)+'\n'
        if name=='crown6':
            (d / 'crown6.txt').write_bytes(data.replace('\n', '\r\n').encode('utf-8'))
        else:
            (d / f'{name}.txt').write_text(data,encoding='utf-8')
        msg, n, top, leaps = check(name, cfg, rows)
        bad += bool(msg)
        print(f'{name:8s} {cfg["title"]} {W * CELL:g}×{H * CELL:g} 平台 {n} 块 最高 {top:g} 米 可跳缺口 {leaps} 处 ' + ('；'.join(msg) if msg else '检查通过'))
        items.append((name, cfg, rows))
    (here.parent / 'rerun').mkdir(exist_ok=True)
    preview(here.parent / 'rerun/总览_场地.png', items)
    print('总览图', 'rerun/总览_场地.png', '；有问题的图', bad, '张')
