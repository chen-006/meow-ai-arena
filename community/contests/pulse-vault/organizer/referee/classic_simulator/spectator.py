"""Use the shared renderer with a private Classic replay envelope."""

import argparse
import json
from pathlib import Path

from referee.classic_simulator.simulator import REPLAY_SCHEMA
from referee.export_necro_html import DATA_NODE, TEMPLATE, embed_local_music, spectator_path


def _apply_markers(template: str, markers: dict[str, str]) -> str:
    for old, new in markers.items():
        if template.count(old) != 1:
            raise RuntimeError(f"Classic spectator template marker changed: {old}")
        template = template.replace(old, new, 1)
    return template


def _player_perspective(template: str) -> str:
    """Keep the Classic camera and disclosures scoped to the displayed observation."""
    return _apply_markers(template, {
        'id="god-view" aria-pressed="true" disabled>上帝视角':
            'id="god-view" aria-pressed="false" disabled>全图回放',
        'id="bot-view" aria-pressed="false" disabled>Bot 视角':
            'id="bot-view" aria-pressed="true" disabled>玩家视角',
        'index:0, bot:false,': 'index:0, bot:true,',
        '    state.index=0;\n    updateHeader();': '''    state.index=0;
    state.bot=true;
    byId("god-view").setAttribute("aria-pressed","false");
    byId("bot-view").setAttribute("aria-pressed","true");
    updateHeader();''',
        'startReplay(JSON.parse(embedded),true);': 'startReplay(JSON.parse(embedded),false);',
        '    const cell = Math.min(54,Math.floor(Math.min((width-22)/depth.width,(height-22)/depth.height)*pixelRatio)/pixelRatio);': '''
    const camera = visible ? view.camera : null;
    const wide = !!scene.known || state.meta.mode === "original_observation";
    const columns = camera?.width ?? (wide ? 32 : 13), rowsOnScreen = camera?.height ?? (wide ? 17 : 9);
    const cell = visible ? Math.min(64,width/columns,height/rowsOnScreen) :
      Math.min(64,Math.floor(Math.min((width-22)/depth.width,(height-22)/depth.height)*pixelRatio)/pixelRatio);''',
        '    const left = Math.round((width-cell*depth.width)/2), top = Math.round((height-cell*depth.height)/2);': '''
    const left = Math.round(camera ? (width-cell*columns)/2-cell*camera.x :
      visible ? width/2-cell*(view.player.x+.5) : (width-cell*depth.width)/2);
    const top = Math.round(camera ? (height-cell*rowsOnScreen)/2-cell*camera.y :
      visible ? height/2-cell*(view.player.y+.5) : (height-cell*depth.height)/2);''',
        '      if (!Number.isInteger(x) || !Number.isInteger(y) || x<0 || y<0 || x>=depth.width || y>=depth.height) return;': '''
      if (!Number.isInteger(x) || !Number.isInteger(y)) return;
      if (visible) {
        if (camera && (x<camera.x || y<camera.y || x>=camera.x+columns || y>=camera.y+rowsOnScreen)) return;
        const screenX = left + x*cell, screenY = top + y*cell;
        if (screenX + cell < 0 || screenY + cell < 0 || screenX >= width || screenY >= height) return;
      } else if (x<0 || y<0 || x>=depth.width || y>=depth.height) return;''',
        '''    rect(ctx,left-5,top-5,depth.width*cell+10,depth.height*cell+10,"#2b1c37");
    rect(ctx,left-3,top-3,depth.width*cell+6,depth.height*cell+6,"#664161");
    rect(ctx,left-1,top-1,depth.width*cell+2,depth.height*cell+2,"#110b1c");
    for (let y=0; y<depth.height; y++) {
      for (let x=0; x<depth.width; x++) at(x,y,() => terrain(ctx,rows[y][x],x,y));
    }''': '''    const known = scene.known ?? (visible ? rows.flatMap((row,y) =>
      Array.from(row, (tile,x) => ({x,y,tile})).filter(cell => cell.tile !== "?")) : null);
    if (visible) {
      for (const {x,y,tile} of known) at(x,y,() => terrain(ctx,tile,x,y));
    } else {
      rect(ctx,left-5,top-5,depth.width*cell+10,depth.height*cell+10,"#1c120b");
      rect(ctx,left-3,top-3,depth.width*cell+6,depth.height*cell+6,"#754f29");
      rect(ctx,left-1,top-1,depth.width*cell+2,depth.height*cell+2,"#0a0605");
      for (let y=0; y<depth.height; y++) {
        for (let x=0; x<depth.width; x++) at(x,y,() => terrain(ctx,rows[y][x],x,y));
      }
    }''',
        '''      for (let y=0; y<depth.height; y++) {
        for (let x=0; x<depth.width; x++) {
          if (rows[y][x] !== "?" && !visible.has(cellKey(x,y))) {
            at(x,y,() => rect(ctx,0,0,32,32,"#0c091ad1"));
          }
        }
      }''': '''      for (const {x,y} of known) {
        if (!visible.has(cellKey(x,y))) at(x,y,() => rect(ctx,0,0,32,32,"#0c091ad1"));
      }''',
        'state.bot ? "Bot 视角" : "上帝视角"': 'state.bot ? "玩家视角" : "全图回放"',
        'action ? actionNames[action] : "Bot 可感知事件"':
            'action ? actionNames[action] : "玩家可感知事件"',
        '''    list.replaceChildren(...events.map(event => {
      const item = document.createElement("li");
      item.textContent=eventLabel(event,view);
      return item;
    }));
    list.hidden=!events.length;''': '''    const previous = state.bot ? view.previous_floor : null;
    const labels = [
      ...(previous?.last_events ?? []).map(event => `第 ${previous.depth} 层 · ${eventLabel(event,view)}`),
      ...events.map(event => eventLabel(event,view)),
    ];
    list.replaceChildren(...labels.map(text => {
      const item = document.createElement("li");
      item.textContent=text;
      return item;
    }));
    list.hidden=!labels.length;''',
        '    return name+(bounce ? " · 弹板" : "")+glyph+position+amount;': '''    const landing = event.landing_cell;
    if (kind === "TRAP_TRIGGER" && Array.isArray(landing) && landing.length === 2
        && landing.every(Number.isInteger)) {
      const bounceResult = event.outcome === "BLOCKED" ? "弹板受阻" : "弹板位移";
      return bounceResult+position+` · 落点 (${landing[0]}, ${landing[1]})`;
    }
    const source = event.source_cell;
    const hasSource = state.bot && kind === "DAMAGE" && Array.isArray(source) && source.length === 2
      && source.every(Number.isInteger);
    const sourceType = hasSource && typeof event.source_type === "string" ? ` · ${event.source_type}` : "";
    const origin = hasSource ? `${sourceType} · 受击来源格 (${source[0]}, ${source[1]})` : "";
    return name+(bounce ? " · 弹板" : "")+glyph+position+amount+origin;''',
        'player.grabbed_by !== null': 'player.grabbed || player.grabbed_by != null',
        '''    progress.max=depth.max_beats;
    progress.value=beat;''': '''    progress.hidden = !Number.isInteger(depth.max_beats);
    if (!progress.hidden) {
      progress.max=depth.max_beats;
      progress.value=beat;
    }''',
        'setText("hud-beat","第 "+beat+" / "+depth.max_beats+" 拍");':
            'setText("hud-beat","第 "+beat+(depth.max_beats == null ? "" : " / "+depth.max_beats)+" 拍");',
        'setText("hud-chain","×"+player.multiplier);':
            'setText("hud-chain",player.multiplier == null ? "—" : "×"+player.multiplier);',
        'byId("hud-chain").title="连续击杀 "+player.chain_streak+" 次";':
            'byId("hud-chain").title=player.chain_streak == null ? "" : "连续击杀 "+player.chain_streak+" 次";',
    })


def export_classic_html(replay_path: Path, output: Path, *, music_dir: Path | None = None) -> None:
    replay = json.loads(replay_path.read_bytes())
    if replay.get("schema_version") != REPLAY_SCHEMA:
        raise ValueError(f"expected replay {REPLAY_SCHEMA}")
    labels = {"original_game": "原版关卡输入", "procedural_practice": "近似练习", "test_fixture": "测试场景"}
    label = f"经典 Cadence · {labels[replay['meta']['source_kind']]}"
    template = TEMPLATE.read_text(encoding="utf-8")
    markers = {
        '["1.2", "1.3", "1.4"].includes(replay?.schema_version)': f'["{REPLAY_SCHEMA}"].includes(replay?.schema_version)',
        "打开一份 v1.2、v1.3 或 v1.4 回放": "打开一份经典本地回放",
        '<p class="subtitle">观战回放</p>': f'<p class="subtitle">{label}</p>',
        'meta.mode === "vault" ? "锦标赛" : "训练回放"':
            f'{json.dumps(labels, ensure_ascii=False)}[meta.source_kind] ?? "经典本地回放"',
        "<h2>本拍记录</h2>": ('<div id="classic-stock" hidden><h2>商店货品</h2>'
                              '<ul id="classic-stock-items"></ul></div><h2>本拍记录</h2>'),
        "const eventNames = {": ('const eventNames = {\n    SHOP_PURCHASE:"购买货品", '
                                 'SHOP_UNAFFORDABLE:"金币不足", WALL_COIN_DROP:"墙内金币落地",'),
        'const amount = event.amount === undefined ? "" : " · "+event.amount;':
            'const change = event.price ?? event.amount;\n    const amount = change === undefined ? "" : " · "+change;',
        'setText("hud-depth",layerName(layer));': '''
    const stock = view.shop_stock ?? [];
    byId("classic-stock").hidden = !stock.length;
    byId("classic-stock-items").replaceChildren(...stock.map(offer => {
      const row = document.createElement("li");
      const name = weaponNames[offer.drop.weapon] ?? {BOMB:"炸弹", FOOD:"食物"}[offer.drop.kind];
      row.textContent = name + " · " + offer.price + " 金 · (" + offer.x + ", " + offer.y + ")";
      return row;
    }));
    setText("hud-depth",layerName(layer));''',
        DATA_NODE: DATA_NODE.replace(
            "</script>",
            json.dumps(replay, ensure_ascii=True, allow_nan=False, separators=(",", ":")).replace("<", r"\u003c")
            + "</script>",
        ),
    }
    template = _player_perspective(_apply_markers(template, markers))
    template = embed_local_music(template, replay, music_dir, output=output)
    output.write_text(template, encoding="utf-8", newline="\n")


def export_native_html(replay_path: Path, output: Path, *, music_dir: Path | None = None) -> None:
    """Render the standalone opening and action frames from the original replay envelope."""
    from referee.classic_simulator.native_mappings import ENEMIES_BY_XML_ID
    from referee.classic_simulator.enemy_behavior import DEFINITIONS
    from referee.classic_simulator.native_simulator import NATIVE_REPLAY_SCHEMA

    replay = json.loads(replay_path.read_bytes())
    if replay.get("schema_version") != NATIVE_REPLAY_SCHEMA:
        raise ValueError(f"expected replay {NATIVE_REPLAY_SCHEMA}")
    status = replay["meta"]["evidence_status"]
    label = "原生生成探索 · 对拍待验" if status == "exploration" else "原版开局 · 对拍待验"
    if replay["meta"].get("mode") == "classic_arena_clean":
        label = "经典正式赛 · 净化开局"
    styles = {native_id: [kind, variant] for native_id, (kind, variant, _, _) in ENEMIES_BY_XML_ID.items()}
    styles.update({8: ["DRIFT_WISP", "RAPID"], 102: ["ARMORED_SPLIT", "STANDARD"],
                   105: ["ARMORED_SPLIT", "STANDARD"], 204: ["ARMORED_SPLIT", "STANDARD"]})
    styles_by_name = {definition.name: styles[native_id] for native_id, definition in DEFINITIONS.items()
                      if native_id in styles}
    styles_by_name.update({
        name: styles[native_id] for name, native_id in {
            "Slime": 0, "Slime2": 1, "Slime3": 2, "Skeleton": 3, "Skeleton2": 4, "Skeleton3": 5,
            "SkeletonHeadless": 3, "Skeleton2Headless": 4, "Skeleton3Headless": 5,
            "Armoredskeleton3": 102, "Skeletonmage3": 105, "Skeletonknight3": 204,
            "Bat": 6, "Bat2": 7, "Bat3": 8, "Monkey": 9, "Monkey2": 10,
            "BatMiniboss": 400, "BatMiniboss2": 401, "Dragon": 402, "DragonRed": 403, "Dragon2": 403,
            "Minotaur": 407, "Minotaur2": 408,
        }.items()
    })
    template = TEMPLATE.read_text(encoding="utf-8")
    payload = json.dumps(replay, ensure_ascii=True, allow_nan=False, separators=(",", ":")).replace("<", r"\u003c")
    markers = {
        DATA_NODE: DATA_NODE.replace("</script>", payload + "</script>"),
        '<p class="subtitle">观战回放</p>': f'<p class="subtitle">裁判专用 · {label}</p>',
        '["1.2", "1.3", "1.4"].includes(replay?.schema_version)': f'replay?.schema_version === "{NATIVE_REPLAY_SCHEMA}"',
        'meta.mode === "vault" ? "锦标赛" : "训练回放"': json.dumps(label, ensure_ascii=False),
        '  const weaponNames = {': '  const weaponNames = {FISTS:"空手", UNKNOWN_WEAPON:"原版装备",',
        '  const travel = {': '''  const travel = {
    UNKNOWN_DIRECTION:[0,0], UP_LEFT:[-1,-1], UP_RIGHT:[1,-1], DOWN_LEFT:[-1,1], DOWN_RIGHT:[1,1],''',
        '  function weapon(g, kind) {': '''  function weapon(g, kind) {
    if (kind === "FISTS" || !kind) return;
    if (!Object.hasOwn(weaponNames,kind) || kind === "UNKNOWN_WEAPON") {
      shape(g,"#b3b3d8",[[16,5],[25,16],[16,27],[7,16]]);
      return;
    }''',
        '    else if (item.kind === "WEAPON") weapon(g,item.weapon);': '''    else if (item.kind === "WEAPON") weapon(g,item.weapon);
    else shape(g,"#d6a9cd",[[16,8],[23,16],[16,24],[9,16]]);''',
        '    if (item.kind === "COINS") coin(g);': '''    if (item.kind === "COINS") {
      coin(g);
      if (state.bot && Number.isInteger(item.amount)) {
        rect(g,11,22,20,9,"#37213e");
        g.fillStyle="#ffdc87"; g.font="bold 9px monospace"; g.textAlign="center"; g.textBaseline="middle";
        g.fillText(String(item.amount),21,26);
      }
    }''',
        '  const actionNames = {': '''  const actionNames = {
    OPENING:"开局", USE_STAIRS:"下楼", PREPARE_THROW:"准备投掷", RELOAD:"装填",
    THROW_LEFT:"向左投掷", THROW_RIGHT:"向右投掷", THROW_UP:"向上投掷", THROW_DOWN:"向下投掷",''',
        '  const reasonNames = {': '''  const reasonNames = {
    DIED:"生命耗尽", SONG_END:"曲终离层", TRAPDOOR:"活板门离层",
    EVIDENCE_REQUIRED:"缺少原版数据", INPUT_EOF:"动作带结束", BOT_IO_TIMEOUT:"本机 Bot I/O 超时",''',
        '  const eventNames = {': '''  const eventNames = {
    SIGNAL_STRIKE:"地面预警结算", AREA_ATTACK:"范围攻击（旧回放）",''',
        '  function drawEnemy(g, enemy, beat) {': f'''  const classicEnemyStyle = {json.dumps(styles)};
  const classicEnemyStyleByName = {json.dumps(styles_by_name)};
  const classicPhaseState = {{charge:"CHARGING", fire_tell:"CHARGING_BEAM", wind_tell:"WIND", stunned:"STUNNED"}};
  const classicEncounterNames = {{VariantA:"钉影虫", VariantB:"蓝蘑菇（旧版）", VariantC:"镜像",
    VariantD:"追击猎犬", VariantE:"石像"}};
  function classicEncounterType(enemy) {{
    const kind = enemy.native_type ?? enemy.type;
    return Object.hasOwn(classicEncounterNames,kind) ? kind : null;
  }}
  function classicNormalizeEnemy(enemy) {{
    if (enemy.disguise) return enemy;
    const style = classicEnemyStyleByName[enemy.native_type ?? enemy.type] ?? classicEnemyStyle[enemy.native_id];
    const ai_state = enemy.ai_state ?? classicPhaseState[enemy.phase];
    const extra = {{ai_state, split:enemy.split ?? Boolean(enemy.headless)}};
    if (style) {{
      return {{...enemy, ...extra, type:style[0], variant:style[1],
        is_boss:enemy.is_boss ?? (style[0] === "BEAM_WYRM" || style[0] === "RAM_WARDEN" || style[0] === "CHAOS_WISP_KING")}};
    }}
    return {{...enemy, ...extra}};
  }}
  function drawFallingEnemy(g, enemy, beat, shift) {{
    g.beginPath();
    g.rect(0,0,32,30);
    g.clip();
    g.translate(shift,10);
    drawEnemy(g,enemy,beat);
  }}
  function drawEncounterEnemy(g, enemy, type) {{
    const ready = enemy.telegraph === "IMMINENT";
    const winding = enemy.telegraph === "FORMING";
    shadow(g,25,28);
    if (type === "VariantA") {{
      const lift = ready ? -5 : winding ? -2 : 0;
      outlinedShape(g,"#654479","#180d22",
        [[3,26],[6,18],[11,17],[12,12+lift],[19,12+lift],[21,17],[27,18],[29,26]],1.5);
      shape(g,"#cd8bdf",[[8,21],[13,17+lift],[19,17+lift],[24,21]]);
      rect(g,11,22,3,2,"#ffe38f"); rect(g,18,22,3,2,"#ffe38f");
    }} else if (type === "VariantB") {{
      const glow = ready ? "#b6fffa" : "#68cbcf";
      outlinedShape(g,"#52929e","#12222b",[[12,14],[20,14],[23,27],[9,27]],1.5);
      outlinedShape(g,glow,"#12222b",[[3,14],[8,7],[15,3],[23,6],[29,14],[23,18],[8,18]],1.5);
      rect(g,10,10,3,3,"#f0ffed"); rect(g,20,9,3,3,"#f0ffed");
      rect(g,13,19,2,2,"#143443"); rect(g,18,19,2,2,"#143443");
    }} else if (type === "VariantC") {{
      const side = enemy.facing === "LEFT" ? -1 : 1;
      g.save();
      g.translate(16,0); g.scale(side,1); g.translate(-16,0);
      outlinedShape(g,"#626981","#211c38",[[4,24],[5,17],[12,13],[17,17],[16,25]],1.4);
      outlinedShape(g,"#e2cbd5","#211c38",[[9,26],[11,16],[16,13],[22,14],[26,26]],1.5);
      outlinedShape(g,"#a68faf","#211c38",[[10,11],[12,5],[20,5],[24,10],[20,17],[13,15]],1.5);
      rect(g,18,9,4,2,"#fff4c3");
      g.restore();
    }} else if (type === "VariantD") {{
      const facing = Array.isArray(enemy.facing) ? enemy.facing : travel[enemy.facing];
      const side = facing?.[0] ? Math.sign(facing[0]) : (enemy._faceLeft ? -1 : 1);
      g.save();
      g.translate(16,0); g.scale(side,1); g.translate(-16,0);
      outlinedShape(g,"#845037","#2d1a20",[[8,19],[3,14],[1,10],[5,12],[11,14],[12,19]],1.4);
      outlinedShape(g,"#cb965d","#2d1a20",
        [[5,20],[9,14],[17,14],[21,10],[23,5],[26,10],[29,12],[31,17],[26,21],
         [22,21],[24,27],[19,27],[17,22],[11,22],[9,27],[5,27]],1.6);
      shape(g,"#f6d289",[[8,17],[12,14],[18,15],[22,11],[25,12],[22,19],[15,21],[9,20]]);
      rect(g,24,12,3,2,"#fff3ba"); rect(g,28,16,3,2,"#2d1a20");
      g.restore();
    }} else if (type === "VariantE") {{
      const primed = enemy.primed === true;
      const head = primed ? 10 : 3;
      const shoulder = primed ? 17 : 12;
      outlinedShape(g,"#637074","#1b262b",[[5,27],[8,22],[24,22],[27,27],[27,29],[5,29]],1.5);
      outlinedShape(g,"#94a19c","#1b262b",
        [[10,25],[9,shoulder+3],[12,shoulder],[20,shoulder],[23,shoulder+3],[22,25]],1.6);
      const leftArm = primed ? [[7,17],[11,17],[15,22],[13,25],[9,24],[6,21]]
        : [[8,15],[11,17],[10,25],[5,25],[5,19]];
      outlinedShape(g,"#7d8986","#1b262b",leftArm,1.5);
      outlinedShape(g,"#7d8986","#1b262b",leftArm.map(([x,y]) => [32-x,y]),1.5);
      outlinedShape(g,"#b1b9b2","#1b262b",
        [[10,head+4],[13,head],[19,head],[22,head+4],[20,head+11],[12,head+11]],1.5);
      const eyes = primed ? "#ffd078" : "#465357";
      rect(g,12,head+5,3,2,eyes); rect(g,17,head+5,3,2,eyes);
    }}
    g.save();
    rect(g,24,0,8,9,"#252035");
    g.fillStyle="#fff4d4"; g.font="bold 7px monospace"; g.textAlign="center"; g.textBaseline="middle";
    g.fillText(type.at(-1),28,4.8);
    g.restore();
  }}
  function drawEnemy(g, enemy, beat) {{
    if (enemy.disguise) {{ chest(g); return; }}
    if (enemy.appeared === false && state.bot) return;
    const encounterType = classicEncounterType(enemy);
    if (encounterType) {{
      drawEncounterEnemy(g,enemy,encounterType);
      return;
    }}
    const style = classicEnemyStyleByName[enemy.native_type ?? enemy.type] ?? classicEnemyStyle[enemy.native_id];
    if (style) enemy = classicNormalizeEnemy(enemy);
    else if (!Object.hasOwn(enemyNames,enemy.type)) {{
      const nm = String(enemy.native_type || enemy.type || "").toLowerCase();
      if (nm.includes("shopkeeper")) {{
        const sing = (beat & 1) ? 1 : 0;
        shadow(g,26,28);
        g.save();
        g.translate(0, -sing);
        outlinedShape(g,"#8f2424","#16080a",[[6,14],[26,14],[27,28],[5,28]],1.5);
        rect(g,13,15,6,12,"#e8b848");
        outlinedShape(g,"#f2c59f","#16080a",[[10,4],[22,4],[22,15],[10,15]],1.5);
        rect(g,9,11,14,6,"#52321e"); rect(g,13,12,6,sing ? 4 : 2,"#240d10");
        rect(g,12,8,2,2,"#1a0d10"); rect(g,18,8,2,2,"#1a0d10");
        rect(g,10,2,12,3,"#ffd76b");
        g.restore();
        return;
      }}
      outlinedShape(g,"#4f3663","#120a14",[[6,5],[26,5],[26,28],[6,28]],1.4);
      g.fillStyle="#f6d8a4"; g.font="bold 11px sans-serif"; g.textAlign="center";
      g.fillText((enemy.native_type || enemy.type || "?").slice(0,2),16,20);
      return;
    }}''',
        '''      if (enemy.shield) {
        outlinedShape(g,"#5a677d","#120a0d",[[22,12+sy],[29,12+sy],[29,24+sy],[25,27+sy],[22,24+sy]],1.4);
        rect(g,24,14+sy,3,9,"#b0c1d6");
      }''': '''      if (enemy.verticalShield) {
        const up = enemy.verticalShield === "UP", rim = up ? 2 : 30, inward = up ? 1 : -1;
        outlinedShape(g,"#5a677d","#120a0d",
          [[8,rim+4*inward],[9,rim],[23,rim],[24,rim+4*inward],[16,rim+8*inward]],1.4);
        rect(g,11,up ? rim+1 : rim-3,10,2,"#b0c1d6");
      } else if (enemy.shield) {
        outlinedShape(g,"#5a677d","#120a0d",[[22,12+sy],[29,12+sy],[29,24+sy],[25,27+sy],[22,24+sy]],1.4);
        rect(g,24,14+sy,3,9,"#b0c1d6");
      }''',
        '      if (enemy.grabbing) continue;\n      let faceLeft':
            '      if (enemy.grabbing && !enemy.falling) continue;\n      let faceLeft',
        '      actors.push({y:enemy.y, order:isLarge ? 2 : 0, x:enemy.x, draw:() => drawEnemy(ctx,sprite,beat)});': '''
      actors.push({y:enemy.y, order:enemy.falling ? -1 : isLarge ? 2 : 0, x:enemy.x, draw:() => {
        if (!enemy.falling) {
          drawEnemy(ctx,sprite,beat);
          return;
        }
        const occupants = view.enemies.filter(other => other.x === enemy.x && other.y === enemy.y);
        const falling = occupants.filter(other => other.falling);
        const occupied = occupants.length > falling.length || enemy.x === player.x && enemy.y === player.y;
        const spread = occupied ? 20 : Math.min(20,14*(falling.length-1));
        const shift = falling.length === 1
          ? (occupied ? -10 : 0)
          : spread*(falling.indexOf(enemy)/(falling.length-1)-.5);
        drawFallingEnemy(ctx,sprite,beat,shift);
      }});''',
        '      if (!enemy.grabbing) continue;':
            '      if (!enemy.grabbing || enemy.falling) continue;',
        '  function terrain(g, tile, x, y) {': '''  function terrain(g, tile, x, y) {
    if (tile === "w") { terrain(g,"~",x,y); rect(g,0,0,32,32,"rgba(10,28,62,0.48)"); return; }
    if (tile === "i") { terrain(g,"~",x,y); rect(g,0,0,32,32,"rgba(175,244,255,0.46)"); return; }
    if (tile === "k") { terrain(g,"+",x,y); rect(g,13,12,8,10,"#ffd966"); rect(g,16,15,2,4,"#3d200a"); return; }
    if (tile === "G" || tile === "g") {
      rect(g,0,0,32,32,"#2a1806");
      rect(g,1,1,30,18,"#c89220"); rect(g,2,2,28,3,"#ffe880");
      rect(g,3,7,11,8,"#e5b334"); rect(g,17,7,12,8,"#d49b24");
      rect(g,1,19,30,11,"#784f10"); rect(g,3,21,26,6,"#966718");
      if (tile === "g") { rect(g,11,5,2,12,"#3d2207"); rect(g,13,11,6,2,"#3d2207"); }
      return;
    }
    if (tile === "c") {
      rect(g,0,0,32,32,"#101914");
      rect(g,1,1,30,18,"#3d5240"); rect(g,2,2,28,2,"#688569");
      rect(g,3,6,11,10,"#4f6951"); rect(g,16,6,13,10,"#364939");
      rect(g,1,19,30,11,"#233025"); rect(g,3,21,26,6,"#2f4132");
      return;
    }''',
        r'/^[?./+~=ds#<>-]+$/': r'/^[?./+~=ds#<>wkGgcif-]+$/',
        'requireReplay(view.enemies.every(enemy => Object.hasOwn(enemyNames,enemy.type)) &&': 'requireReplay(',
        'view.traps.every(entry => trapTypes.has(entry.type)) &&': 'view.traps.every(entry => typeof entry.type === "string") &&',
        'Array.isArray(depth.frames) && depth.frames.length > 0);': 'Array.isArray(depth.frames) && !!depth.opening && !!depth.observation);',
        '      for (const frame of depth.frames) {': '''      const opening = { ...depth.opening, turn_id:depth.observation.turn_id, beat:depth.observation.beat,
        action:"OPENING", think_ms:0, timed_out:false, events:[], bot_view:depth.observation,
        observation:depth.observation, player_observation:depth.player_observation };
      const hasPublicFrames = depth.frames[0]?.player_observation != null;
      let before = opening;
      for (const frame of hasPublicFrames ? depth.frames : [opening, ...depth.frames]) {''',
        '        frames.push({depth,depthStart,frame});\n      }': '''
        frames.push({depth,depthStart,frame,world:hasPublicFrames ? before : frame});
        before = frame;
      }
      if (hasPublicFrames && before.player_view) {
        frames.push({depth,depthStart,frame:before,world:before,settled:true});
      }''',
        'const bot = frame?.bot_view;': 'const bot = frame?.observation;',
        'const {depth,depthStart,frame} = state.frames[state.index];': '''
    const {depth,depthStart,frame,world,settled} = state.frames[state.index];''',
        '      const view = frame.bot_view;': '''      if (settled) return publicPlayerScene(frame.player_view,depthStart,true);
      if (frame.player_observation) return publicPlayerScene(frame.player_observation,depthStart,false);
      const view = classicWorldView(frame.observation);''',
        'depth,depthStart,view:frame,rows:frame.true_tiles,beat:frame.beat,layer:depth.depth,visible:null,':
            'depth,depthStart,view:classicWorldView(world),rows:world.true_tiles,beat:settled ? frame.player_view.beat : frame.beat,layer:depth.depth,visible:null,',
        'events:frame.events,action:frame.action,thinkMs:frame.think_ms,timedOut:frame.timed_out,':
            'events:world.events,action:frame.action,thinkMs:frame.think_ms,timedOut:frame.timed_out,',
        'bot.last_events.every(event => typeof event === "string")': 'bot.last_events.every(event => typeof event?.kind === "string")',
        '  function sceneAtCurrentFrame() {': '''  function classicWorldView(world) {
    if (!world || !Array.isArray(world.enemies)) return world;
    return {...world, enemies:world.enemies.map(enemy => {
      const normalized = classicNormalizeEnemy(enemy);
      if (Array.isArray(enemy.previous_pos) && enemy.previous_pos.length === 2 && enemy.x !== enemy.previous_pos[0]) {
        normalized._faceLeft = enemy.x < enemy.previous_pos[0];
      }
      return normalized;
    })};
  }

  function publicPlayerScene(observation,depthStart,settled) {
    const {tiles,player,visible,beat,last_events,depth:layer} = observation;
    const rows = Object.create(null);
    for (const {x,y,tile} of tiles) (rows[y] ??= Object.create(null))[x] = tile;
    const telegraphs = {CHARGE:"CHARGING", FIRE:"CHARGING_BEAM", WIND:"WIND", STUNNED:"STUNNED"};
    const view = {...observation, player:{...player, facing:player.facing ?? "UNKNOWN_DIRECTION"},
      enemies:observation.enemies.map(enemy => {
        const [type,variant] = classicEnemyStyleByName[enemy.type] ?? [enemy.type,null];
        const armoredSkeleton = enemy.type === "Armoredskeleton3" || enemy.type === "Black Armored Skeleton";
        const verticalShield = armoredSkeleton && enemy.shield &&
          (enemy.facing === "UP" || enemy.facing === "DOWN") ? enemy.facing : undefined;
        return {...enemy,type,variant,native_type:enemy.type,
          phased_out:enemy.translucent,split:Boolean(enemy.headless),verticalShield,
          ai_state:telegraphs[enemy.telegraph],state_dir:enemy.telegraph ? enemy.facing : undefined,
          _faceLeft:false,
          is_boss:type === "BEAM_WYRM" || type === "RAM_WARDEN" || type === "CHAOS_WISP_KING"};
      }),
      ground_items:[...observation.ground_items, ...observation.shop_stock.map(offer => ({...offer.drop,x:offer.x,y:offer.y}))]};
    return {depth:observation,depthStart,view,rows,known:tiles,beat,layer,
      visible:new Set(visible.map(([x,y]) => cellKey(x,y))),events:last_events,
      action:null,thinkMs:null,timedOut:false,playerInput:settled ? null : observation,settled};
  }

  function sceneAtCurrentFrame() {''',
        '    for (const entry of view.chests) at(entry.x,entry.y,() => chest(ctx));': '''
    for (const signal of view.signals ?? []) {
      if (!visible || visible.has(cellKey(signal.x,signal.y))) {
        at(signal.x,signal.y,() => drawSignal(ctx,signal.stage));
      }
    }
    for (const {x,y,type,visibility} of view.objects ?? []) at(x,y,() => {
      if (visibility === "remembered") ctx.globalAlpha=.36;
      if ((type ?? "").toLowerCase().startsWith("walltorch")) wallTorch(ctx, beat);
      else outlinedShape(ctx,"#9c7abd","#1a1024",[[10,10],[22,10],[22,22],[10,22]],1.3);
    });
    for (const {x,y} of view.silhouettes ?? []) at(x,y,() => {
      shadow(ctx,20,27);
      outlinedShape(ctx,"#120e17","#3d3048",[[7,26],[7,17],[10,10],[14,7],[18,7],[22,10],[25,17],[25,26]],1.3);
    });
    for (const entry of view.chests) at(entry.x,entry.y,() => {
      if (entry.container_kind === "crate") {
        shadow(ctx,24,27);
        outlinedShape(ctx,"#8a5934","#1e1008",[[5,7],[27,7],[27,27],[5,27]],1.5);
        rect(ctx,7,9,18,16,"#a66d3f");
        rect(ctx,7,12,18,2,"#663f22"); rect(ctx,7,20,18,2,"#663f22");
        rect(ctx,11,9,2,16,"#784b29"); rect(ctx,19,9,2,16,"#784b29");
      } else {
        chest(ctx);
        if (["ChestWhite","ChestPurple"].includes(entry.type ?? entry.native_type)) {
          rect(ctx,5,9,22,4,"#dfd4ff");
        }
      }
      if (entry.locked) {
        rect(ctx,12,15,8,8,"#597193"); rect(ctx,15,18,2,3,"#11162b");
      }
    });''',
        '  function drawEvent(event, at) {': '''  function drawSignal(g, stage) {
    if (stage !== "FORMING" && stage !== "IMMINENT") return;
    const imminent = stage === "IMMINENT";
    rect(g,1,1,30,30,imminent ? "#e8435755" : "#f4ad3c40");
    g.save();
    g.strokeStyle = imminent ? "#ff786b" : "#ffd778";
    g.lineWidth = imminent ? 2.5 : 2;
    if (!imminent) g.setLineDash([4,3]);
    g.strokeRect(2,2,28,28);
    g.restore();
  }

  function drawAffectedCell(g) {
    rect(g,0,0,32,32,"#ffbc7c36");
    shape(g,"#fff4d8",[[5,26],[26,5],[28,7],[7,28]]);
    shape(g,"#ffd3a1",[[4,15],[15,4],[17,6],[6,17]]);
    shape(g,"#ffd3a1",[[16,27],[27,16],[29,18],[18,29]]);
  }

  function drawEvent(event, at) {
    if (event.kind === "SIGNAL_STRIKE" || event.kind === "AREA_ATTACK") {
      for (const [x,y] of event.cells ?? []) at(x,y,() => drawAffectedCell(ctx));
      return;
    }
    if (event.kind === "TRAP_TRIGGER" && Array.isArray(event.landing_cell)) {
      const [x,y] = event.landing_cell;
      const blocked = event.outcome === "BLOCKED";
      at(event.x,event.y,() => {
        ctx.save();
        ctx.strokeStyle = blocked ? "#ff786b" : "#84e5ee";
        ctx.lineWidth = 2;
        ctx.strokeRect(2,2,28,28);
        ctx.restore();
      });
      if (!blocked) at(x,y,() => shape(ctx,"#84e5ee",[[16,4],[22,10],[16,16],[10,10]]));
      return;
    }''',
        '    if (!visible) for (const event of events) drawEvent(event,at);': '''
    if (!visible) {
      for (const event of events) {
        const kind = event.kind === "DRAGON_FIREBALL" ? "PULSE_BEAM" : event.kind;
        drawEvent({...event,kind,tiles:event.cells ?? event.tiles},at);
      }
    } else if (scene.playerInput || scene.settled) {
      const atVisible = (x,y,draw) => {
        if (visible.has(cellKey(x,y))) at(x,y,draw);
      };
      for (const event of events) {
        const kind = event.kind === "DRAGON_FIREBALL" ? "PULSE_BEAM" : event.kind;
        const visibleAtImpact = kind === "SIGNAL_STRIKE" || kind === "AREA_ATTACK"
          || (kind === "TRAP_TRIGGER" && Array.isArray(event.landing_cell));
        drawEvent({...event,kind,tiles:event.cells ?? event.tiles},visibleAtImpact ? at : atVisible);
      }
    }''',
        '    for (const entry of view.traps) at(entry.x,entry.y,() => trap(ctx,entry.type));': '''
    for (const entry of view.traps) at(entry.x,entry.y,() => {
      if (entry.visibility === "remembered" && visible?.has(cellKey(entry.x,entry.y))) ctx.globalAlpha=.32;
      trap(ctx,entry.type,entry.direction);
    });''',
        '  function trap(g, kind) {': '''  function trap(g, kind, direction) {
    if (kind === "TRAVEL_RUNE") {
      outlinedShape(g,"#36254e","#171021",
        [[10,3],[22,3],[29,10],[29,22],[22,29],[10,29],[3,22],[3,10]],1.5);
      outlinedShape(g,"#231739","#ae84ef",[[16,6],[26,16],[16,26],[6,16]],1.5);
      shape(g,"#9defff",[[16,10],[18,14],[22,16],[18,18],[16,22],[14,18],[10,16],[14,14]]);
      return;
    }
    if (!trapTypes.has(kind)) {
      rect(g,4,4,24,24,"#3b485c");
      if (kind.startsWith("BOUNCE_") && direction) {
        arrow(g,direction,"#ffcf65");
        return;
      }
      g.fillStyle="#d9e3fc"; g.font="bold 9px monospace"; g.textAlign="center";
      g.fillText(kind === "TRAPDOOR" ? "↓" : kind.startsWith("TEMPO") ? "♫" : "↗",16,20);
      return;
    }''',
        '    ["尖刺",g => trap(g,"SPIKE")],': '''    ["尖刺",g => trap(g,"SPIKE")],
    ["传送符文",g => trap(g,"TRAVEL_RUNE")],
    ["地面预警形成中",g => drawSignal(g,"FORMING")],
    ["地面预警即将结算",g => drawSignal(g,"IMMINENT")],
    ["上一拍影响范围",drawAffectedCell],''',
        '<div class="legend" id="enemy-legend"></div>': '''<div class="legend" id="enemy-legend"></div>
          <div class="legend" id="encounter-legend" hidden></div>''',
        '    return name+(bounce ? " · 弹板" : "")+glyph+position+amount;': '''
    if (event.type === "TRAVEL_RUNE" && (kind === "TRAP_ARMED" || kind === "TRAP_TRIGGER")) {
      return (kind === "TRAP_ARMED" ? "踏上传送符文" : "触发传送符文")+position;
    }
    if ((kind === "SIGNAL_STRIKE" || kind === "AREA_ATTACK") && Array.isArray(event.cells)) {
      return name+" · "+event.cells.length+" 格";
    }
    return name+(bounce ? " · 弹板" : "")+glyph+position+amount;''',
        '    setText("hud-depth",layerName(layer));': '''    setText("hud-depth",layerName(layer));
    const stock = view.shop_stock ?? [];
    const names = stock.map(sale => {
      const item = sale.drop ?? {};
      return (weaponDisplayName(item.weapon,item.native_type) ?? item.native_type ?? item.kind ?? "未知货品")
        + " " + (sale.price ?? "?") + " 金 (" + sale.x + ", " + sale.y + ")";
    });
    setText("classic-equipment", [player.shovel,player.armor,player.food,...names].filter(Boolean).join(" · "));''',
        '    renderHud(scene);': '''    renderHud(scene);
    renderMinimap(scene);
    renderEncounterLegend(scene);
    const published = scene.playerInput;
    byId("classic-input").hidden = !published;
    setText("classic-input-json",published ? JSON.stringify(published,null,2) : "");
    setText("classic-view-description", state.bot && state.meta.mode !== "original_observation" ?
      (published ? "动作前 · Bot 收到的公开观测" :
        scene.settled ? "动作后 · 本层结算" : "旧回放 · 未记录 Bot 的公开输入") : "");''',
        '  function render() {': '''  function renderEncounterLegend({view,visible}) {
    const panel = byId("encounter-legend");
    const entries = new Map();
    for (const enemy of view.enemies) {
      if (enemy.disguise || (visible && enemy.appeared === false)) continue;
      const type = classicEncounterType(enemy);
      if (!type) continue;
      const stone = type === "VariantE";
      const primed = stone && enemy.primed === true;
      const key = stone ? `${type}:${primed}` : type;
      const pose = stone ? (primed ? " · 蓄势" : " · 站立") : "";
      entries.set(key,[classicEncounterNames[type]+pose,g => drawEncounterEnemy(g,{primed},type)]);
    }
    panel.replaceChildren();
    panel.hidden = !entries.size;
    addLegend("encounter-legend",Array.from(entries.values()));
  }

  function renderMinimap(scene) {
    const {minimap,player} = scene.view;
    const visible = Array.isArray(minimap) && state.bot;
    byId("classic-minimap-panel").hidden = !visible;
    if (!visible) return;
    const canvas = byId("classic-minimap");
    const g = canvas.getContext("2d");
    g.fillStyle = "#181324";
    g.fillRect(0,0,canvas.width,canvas.height);
    let left=player.x,right=player.x,top=player.y,bottom=player.y;
    for (const cell of minimap) {
      left=Math.min(left,cell.x); right=Math.max(right,cell.x);
      top=Math.min(top,cell.y); bottom=Math.max(bottom,cell.y);
    }
    const columns=right-left+1, rows=bottom-top+1;
    const size=Math.min(7, (canvas.width-10)/columns, (canvas.height-10)/rows);
    const paddingX=(canvas.width-columns*size)/2, paddingY=(canvas.height-rows*size)/2;
    const paint = (cell,color) => {
      g.globalAlpha=cell.visibility === "remembered" ? .5 : 1;
      g.fillStyle=color;
      g.fillRect(paddingX+(cell.x-left)*size,paddingY+(cell.y-top)*size,Math.ceil(size),Math.ceil(size));
    };
    const colors = {
      floor:"#575270",water:"#4b8ca8",ice:"#a6dbed",hot_coals:"#c46049",stairs:"#d6e4ff",
      level_border:"#39334a",dirt:"#aa6f53",stone:"#68647a",catacomb:"#707b5f",shop:"#d6a650",
      door:"#d9815e",metal_door:"#a0aebb",item:"#addef1",shrine:"#f3c9ff",chest:"#eaaa70",
      trap:"#c582ed",enemy:"#f4796e",npc:"#92ddbc",
    };
    for (const marker of minimap) paint(marker,colors[String(marker.kind).toLowerCase()] ?? "#a59ebc");
    paint(player,"#f8f4fa");
  }

  function render() {''',
        "<h2>本拍记录</h2>": '''<p id="classic-equipment"></p>
          <div id="classic-minimap-panel" hidden><h2>小地图</h2>
            <canvas id="classic-minimap" width="200" height="96" aria-label="已见地形及玩家小地图标记"></canvas>
          </div>
          <h2>本拍记录</h2>
          <small id="classic-view-description"></small>
          <details id="classic-input" hidden><summary>动作前发送给 Bot 的 JSON</summary><pre id="classic-input-json" style="max-height:22rem;overflow:auto"></pre></details>''',
    }
    template = _player_perspective(_apply_markers(template, markers))
    template = embed_local_music(template, replay, music_dir, output=output)
    output.write_text(template, encoding="utf-8", newline="\n")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("replay", type=Path, help="Classic 原生回放 JSON")
    parser.add_argument("output", type=Path, nargs="?", help="观战 HTML，默认存到回放旁边")
    parser.add_argument("--music-dir", type=Path, default=None,
                        help="可选：仅限本地私用，内嵌 Steam data/music 中的 zone1_1~3 音乐（切勿上传公开仓库）")
    args = parser.parse_args()
    out = args.output if args.output is not None else spectator_path(args.replay)
    export_native_html(args.replay, out, music_dir=args.music_dir)


if __name__ == "__main__":
    main()
