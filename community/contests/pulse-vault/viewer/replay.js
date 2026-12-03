  "use strict";


  const byId = id => document.getElementById(id);
  const setText = (id, value) => { byId(id).textContent = value; };
  const map = byId("map");
  const viewport = byId("viewport");
  const ctx = map.getContext("2d");
  const beatCanvas = byId("beat-canvas");
  const beatCtx = beatCanvas.getContext("2d");
  const zoneTracks = {
    1: { label:"1-1", title:"Disco Descent",  bpm:115, offsetMs:0,  stepMs:60000/115 },
    2: { label:"1-2", title:"Crypteque",      bpm:130, offsetMs:12, stepMs:60000/130 },
    3: { label:"1-3", title:"Mausoleum Mash", bpm:140, offsetMs:25, stepMs:60000/140 },
  };
  const trackForLayer = layer => zoneTracks[layer] ?? zoneTracks[1];
  const state = {frames:[], index:0, bot:true, timer:null, loadId:0};
  let legendMode = false;
  const travel = {
    UNKNOWN_DIRECTION:[0,0], UP_LEFT:[-1,-1], UP_RIGHT:[1,-1], DOWN_LEFT:[-1,1], DOWN_RIGHT:[1,1],UP:[0,-1], DOWN:[0,1], LEFT:[-1,0], RIGHT:[1,0]};
  const angles = {UP:0, RIGHT:Math.PI/2, DOWN:Math.PI, LEFT:-Math.PI/2};
  const arrowText = {UP:"↑", DOWN:"↓", LEFT:"←", RIGHT:"→"};
  const weaponNames = {FISTS:"空手", UNKNOWN_WEAPON:"原版装备",
    SHORT_BLADE:"匕首", HEAVY_BLADE:"钛金匕首", CLEAVER:"阔剑", PIKE:"长矛", LANCE:"细剑",
    LONGSWORD:"长剑", CAT:"九尾鞭", WHIP:"长鞭", FLAIL:"连枷", BOW:"弓", CROSSBOW:"弩",
    BLUNDERBUSS:"散弹铳", RIFLE:"步枪",
  };
  function weaponDisplayName(kind, identity) {
    const label = weaponNames[kind];
    if (!label || typeof identity !== "string" || kind === "HEAVY_BLADE") return label;
    if (/Titanium/i.test(identity)) return "钛金" + label;
    if (/Obsidian/i.test(identity)) return "黑曜石" + label;
    return label;
  }
  const enemyNames = {
    STATIC_CORE:"绿史莱姆", AXIS_HOPPER:"蓝史莱姆", ORBIT_CUBE:"橙史莱姆",
    CADENCE_GUARD:"白骷髅", SPLIT_GUARD:"黄骷髅", ARMORED_SPLIT:"黑骷髅",
    PATROL_HUSK:"僵尸", DRIFT_WISP:"蓝蝙蝠", SHY_SHADE:"鬼魂", CLING_STALKER:"紫猴",
    PALE_STALKER:"白猴", DUSK_CHASER:"红黑幽灵",
    CHAOS_WISP_KING:"黄大蝙蝠", RAM_WARDEN:"轻型牛头人", BEAM_WYRM:"红龙",
  };
  const variantNames = {
    DRIFT_WISP:{RAPID:"红蝙蝠"},
    CHAOS_WISP_KING:{HEAVY:"棕大蝙蝠"},
    RAM_WARDEN:{HEAVY:"重型牛头人"},
    BEAM_WYRM:{BRAWLER:"绿龙"},
  };
  const actionNames = {
    OPENING:"开局", USE_STAIRS:"下楼", PREPARE_THROW:"准备投掷", RELOAD:"装填",
    THROW_LEFT:"向左投掷", THROW_RIGHT:"向右投掷", THROW_UP:"向上投掷", THROW_DOWN:"向下投掷",
    MOVE_UP:"向上移动", MOVE_DOWN:"向下移动", MOVE_LEFT:"向左移动", MOVE_RIGHT:"向右移动",
    USE_BOMB:"放置炸弹", USE_FOOD:"进食", WAIT:"等待", MISS_BEAT:"错过节拍",
  };
  const reasonNames = {
    DIED:"生命耗尽", SONG_END:"曲终离层", TRAPDOOR:"活板门离层",
    EVIDENCE_REQUIRED:"缺少原版数据", INPUT_EOF:"动作带结束", BOT_IO_TIMEOUT:"本机 Bot I/O 超时",
    CLEARED:"通关", DEAD:"生命耗尽", TIMEOUT_DEPTH:"本层拍数耗尽",
    BOT_TIMEOUT:"Bot 超时", BOT_EOF:"Bot 提前退出", BOT_CRASH:"Bot 崩溃",
  };
  const eventNames = {
    SIGNAL_STRIKE:"地面预警结算", AREA_ATTACK:"范围攻击（旧回放）",
    PRIMED:"骷髅举手", GRAB:"猴子附身", STUNNED:"牛头人眩晕", CHARGE:"牛头人冲锋",
    PULSE_BEAM:"红龙喷火", CHARGE_BEAM:"红龙蓄火", MISS_BEAT:"错过节拍",
    DAMAGE:"受到伤害", DEATH:"阵亡", SPLIT:"骷髅无头逃跑", RELEASE:"解除附身",
    COIN_DROP:"掉落金币", PICKUP:"拾取道具", BOMB_PLACED:"炸弹就位", TRAP_TRIGGER:"触发机关",
    CHEST_OPENED:"打开宝箱", FOOD_USED:"使用食物", EXPLOSION:"炸弹爆炸", RELOAD:"装填武器",
    TIMEOUT_DEPTH:"本层拍数耗尽", BOT_TIMEOUT:"Bot 超时", BOT_EOF:"Bot 提前退出",
    BOT_CRASH:"Bot 崩溃", WALL_BROKEN:"墙体破坏", CLEARED:"通关",
    ENEMY_MOVE:"怪物移动", PLAYER_MOVE:"角色移动",
    DOOR_OPENED:"打开门", DOOR_CLOSED:"弹簧门自动关上", WALL_DUG:"挖开墙体",
    WATER_ENTER:"陷入浅水", WATER_EXIT:"挣脱浅水", KNOCKBACK:"击退", AMBUSH_SPAWN:"红黑幽灵现身",
    STAIRS:"由楼梯离开本层", TRAPDOOR:"由活板门坠入下层", STAIRS_UNLOCKED:"楼梯解锁",
  };
  const terrainNames = {
    ".":"古墓石砖", "d":"泥墙", "s":"石墙", "#":"基岩", "+":"木门", "/":"开启的木门",
    "<":"锁住的楼梯", ">":"向下楼梯", "~":"浅水",
    "=":"关闭的金属门", "-":"开启的金属门",
  };

  function hash2(x, y) {
    return Math.abs(((x * 73856093) ^ (y * 19349663)) | 0);
  }

  function rect(g, x, y, w, h, color) {
    g.fillStyle = color;
    g.fillRect(x, y, w, h);
  }

  function shape(g, color, points) {
    g.fillStyle = color;
    g.beginPath();
    g.moveTo(...points[0]);
    for (const point of points.slice(1)) g.lineTo(...point);
    g.closePath();
    g.fill();
  }

  function outlinedShape(g, fill, stroke, points, width = 1.6) {
    g.beginPath();
    g.moveTo(...points[0]);
    for (const point of points.slice(1)) g.lineTo(...point);
    g.closePath();
    g.fillStyle = fill;
    g.fill();
    g.strokeStyle = stroke;
    g.lineWidth = width;
    g.lineJoin = "miter";
    g.stroke();
  }

  function star(g, x, y, color) {
    rect(g,x-3,y-1,7,3,color);
    rect(g,x-1,y-3,3,7,color);
    rect(g,x,y,1,1,"#fff9e2");
  }

  function arrow(g, direction, color, x = 16, y = 16, scale = 1) {
    if (!Object.hasOwn(angles, direction)) return;
    g.save();
    g.translate(x,y);
    g.rotate(angles[direction]);
    g.scale(scale,scale);
    outlinedShape(g,color,"#1a0d08",[[0,-9],[8,-1],[3,-1],[3,8],[-3,8],[-3,-1],[-8,-1]],1.2);
    g.restore();
  }

  function shadow(g, width = 22, y = 26) {
    g.save();
    g.fillStyle = "rgba(6,3,5,0.68)";
    g.beginPath();
    g.ellipse(16, y + 2, width / 2, Math.max(3, width * 0.16), 0, 0, Math.PI * 2);
    g.fill();
    g.restore();
  }

  function drawCobbleFloor(g, x, y) {
    const parity = ((x + y) & 1);
    const h = hash2(x, y);
    // Authentic Crypt of the NecroDancer Zone 1 dark warm-brown cobblestone tiles.
    rect(g,0,0,32,32,"#120908");
    const base = parity ? "#2a1714" : "#341d17";
    const mid = parity ? "#38201b" : "#44261e";
    const hi = parity ? "#4a2b23" : "#593327";
    const mortar = "#170b09";
    rect(g,1,1,30,30,base);
    // Cobblestone pavers with subtle organic variation.
    const stones = (h & 1)
      ? [[2,2,13,9],[17,2,13,8],[2,13,9,8],[13,12,17,9],[2,23,15,7],[19,23,11,7]]
      : [[2,2,10,8],[14,2,16,9],[2,12,16,9],[20,13,10,8],[2,23,12,7],[16,23,14,7]];
    for (let i = 0; i < stones.length; i++) {
      const [sx, sy, sw, sh] = stones[i];
      const shade = ((h + i * 3) % 3 === 0) ? hi : mid;
      rect(g, sx, sy, sw, sh, shade);
      rect(g, sx + 1, sy, sw - 2, 1, parity ? "#523228" : "#643c2e");
      rect(g, sx, sy + sh - 1, sw, 1, mortar);
    }
    // Subtle corner wear specks.
    if ((h % 5) === 0) rect(g, 6 + (h % 14), 7 + ((h >> 3) % 14), 2, 2, "#6a4232");
  }

  function terrain(g, tile, x, y) {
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
    }
    if (tile === "?") {
      rect(g,0,0,32,32,"#050406");
      return;
    }
    const h = hash2(x, y);
    const parity = ((x + y) & 1);
    drawCobbleFloor(g, x, y);

    if (tile === "d") {
      // Authentic Zone 1 warm ochre/amber 2.5D dirt wall with top cap, strata, and embedded pebbles/bones.
      rect(g,0,0,32,32,"#180e07");
      // Top earthen cap (y: 0..17)
      rect(g,0,0,32,18,"#7d5824");
      rect(g,1,1,30,15,"#91682d");
      rect(g,1,1,30,2,"#b5883e");
      rect(g,0,16,32,2,"#5f4018");
      // Organic dirt clumps on top face
      rect(g,3 + (h % 5),4,7,3,"#a87a35");
      rect(g,17 + ((h >> 2) % 4),6,8,4,"#7b5522");
      rect(g,6,11,9,3,"#724f1f");
      rect(g,20,11,7,3,"#a67834");
      // Occasional tiny buried bone or skull shard in Zone 1 dirt
      if ((h % 7) === 0) {
        rect(g,11,5,6,2,"#d7c7a5"); rect(g,10,4,2,4,"#efe3c5"); rect(g,16,4,2,4,"#efe3c5");
      } else if ((h % 11) === 0) {
        rect(g,21,4,4,4,"#d7c7a5"); rect(g,22,5,1,1,"#422a11"); rect(g,24,5,1,1,"#422a11");
      }
      // Front vertical earthen wall face (y: 18..31)
      rect(g,0,18,32,12,"#4e3315");
      rect(g,1,19,30,9,"#5c3c18");
      rect(g,4,21,8,3,"#6e491e");
      rect(g,16,22,10,3,"#472e12");
      rect(g,10,26,9,2,"#3d260f");
      rect(g,0,29,32,3,"#241409");
      rect(g,31,0,1,32,"#2a190a");
    }
    if (tile === "s") {
      // Authentic Zone 1 cobble/masonry stone wall: light pale-grey stones set in dark mortar.
      rect(g,0,0,32,32,"#181515");
      // Top masonry face (y: 0..18)
      rect(g,0,0,32,19,"#3b3532");
      const topBlocks = [
        [1,1,10,7,"#9e978d","#c6bfb3"],
        [13,1,11,6,"#8c857c","#b4ada1"],
        [25,1,6,8,"#a69f95","#cec7bb"],
        [1,10,7,7,"#888178","#aea79c"],
        [10,9,13,8,"#a59e94","#cfc8bc"],
        [24,11,7,6,"#918a80","#b9b2a6"],
      ];
      for (const [bx, by, bw, bh, body, hi] of topBlocks) {
        rect(g, bx, by, bw, bh, body);
        rect(g, bx, by, bw, 2, hi);
        rect(g, bx, by + bh - 1, bw, 1, "#5c554f");
      }
      // Front shaded stone face (y: 19..31)
      rect(g,0,19,32,11,"#2e2a28");
      rect(g,1,20,13,8,"#655f59"); rect(g,1,20,13,2,"#817a72");
      rect(g,16,20,15,8,"#58524d"); rect(g,16,20,15,2,"#746d66");
      rect(g,0,29,32,3,"#171414");
    }
    if (tile === "#") {
      // Heavy indestructible obsidian bedrock border.
      rect(g,0,0,32,32,"#0d0c11");
      rect(g,1,1,30,18,"#23232e");
      rect(g,2,2,28,3,"#393a4b");
      rect(g,3,6,12,10,"#1c1c26");
      rect(g,17,6,12,10,"#292a36");
      rect(g,1,19,30,11,"#15151d");
      rect(g,3,21,26,6,"#1b1b25");
      rect(g,0,30,32,2,"#09080c");
    }
    if (tile === "+") {
      // Solid banded oak dungeon door.
      rect(g,2,1,28,29,"#1e100a");
      rect(g,3,2,26,4,"#a46537");
      rect(g,3,5,4,25,"#6d3c1e"); rect(g,25,5,4,25,"#593018");
      rect(g,7,6,18,24,"#8b4a24");
      rect(g,11,6,2,23,"#592d15"); rect(g,19,6,2,23,"#592d15");
      rect(g,7,10,18,3,"#423c42"); rect(g,7,22,18,3,"#423c42");
      rect(g,8,10,16,1,"#787078"); rect(g,8,22,16,1,"#787078");
      rect(g,20,15,4,5,"#ffd062"); rect(g,21,16,2,3,"#9b631b");
    }
    if (tile === "/") {
      // Clean open wooden doorway: full cobblestone shows through, slim wooden jambs at sides.
      rect(g,1,3,4,26,"#522a15"); rect(g,2,4,3,24,"#8e4d27"); rect(g,2,4,3,2,"#c98349");
      rect(g,27,3,4,26,"#522a15"); rect(g,27,4,3,24,"#844723"); rect(g,27,4,3,2,"#c98349");
    }
    if (tile === "~") {
      // Clear Zone 1 shallow dungeon water pool.
      rect(g,0,0,32,32,"#123c58");
      rect(g,1,1,30,30,parity ? "#1d5d85" : "#226a96");
      rect(g,2,2,28,3,"#3b8ebb");
      for (const [wx, wy] of [[4,8],[15,17],[9,24],[20,10]]) {
        rect(g,wx,wy,7,1,"#a5eeff");
        rect(g,wx+2,wy+1,6,1,"#51b4db");
      }
    }
    if (tile === "=" || tile === "-") {
      rect(g,2,3,4,26,"#4f6375"); rect(g,26,3,4,26,"#4f6375");
      rect(g,2,3,4,3,"#b8d8e6"); rect(g,26,3,4,3,"#b8d8e6");
      if (tile === "=") {
        rect(g,6,4,20,25,"#1e2934");
        for (const barY of [6,11,16,21,26]) {
          rect(g,6,barY,20,3,"#6e879c"); rect(g,6,barY,20,1,"#b9d8e6");
        }
        rect(g,14,9,4,14,"#8faabd"); rect(g,15,13,2,4,"#ff6f5c");
      }
    }
    if (tile === "<" || tile === ">") {
      rect(g,2,2,28,28,"#0e090a");
      rect(g,3,3,26,2,tile === ">" ? "#5de2b0" : "#b86b52");
      for (let i = 0; i < 4; i++) {
        rect(g,5,8 + i * 5,22,4,i % 2 ? "#655854" : "#4a403e");
        rect(g,5,8 + i * 5,22,1,i % 2 ? "#94857e" : "#736661");
      }
      if (tile === "<") {
        // Heavy iron bars + golden padlock over locked exit stairs.
        for (const bx of [8,15,22]) rect(g,bx,4,2,24,"#8f9aa4");
        rect(g,10,12,12,11,"#3a2216");
        rect(g,12,9,8,5,"#ffd166"); rect(g,14,11,4,3,"#1a100c");
        rect(g,11,13,10,9,"#d98d36"); rect(g,15,15,2,4,"#2e170c");
      } else {
        rect(g,4,4,24,24,"rgba(76,229,172,0.16)");
        arrow(g,"DOWN","#8cffd4",16,17,.78);
      }
    }
  }

  function bomb(g, fuse, source) {
    shadow(g,22);
    const body = source === "trap" ? "#5c3340" : "#2f3246";
    const hi = source === "trap" ? "#8c4a5c" : "#59607d";
    outlinedShape(g,body,"#0d090b",[[10,11],[22,11],[26,15],[26,23],[22,27],[10,27],[6,23],[6,15]],1.5);
    rect(g,9,13,6,4,hi);
    rect(g,14,8,5,4,"#7a685b");
    rect(g,18,6,5,3,"#d99f62");
    rect(g,22,4,4,4,"#f0b878");
    star(g,26,5,fuse === 1 ? "#ff424e" : "#ffd262");
    if (fuse !== undefined) {
      g.fillStyle="#fff6dc";
      g.font="bold 12px monospace"; g.textAlign="center"; g.textBaseline="middle";
      g.fillText(String(fuse),16,20);
    }
  }

  function trap(g, kind, direction) {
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
    }
    rect(g,2,2,28,28,"#181111");
    rect(g,3,3,26,26,"#3c3330");
    rect(g,4,4,24,2,"#685c55");
    if (kind === "SPIKE") {
      for (const sx of [6,13,20]) {
        outlinedShape(g,"#e6eef5","#1c1416",[[sx,24],[sx+3,8],[sx+6,24]],1.1);
        rect(g,sx+1,22,4,2,"#b83a44");
      }
      return;
    }
    if (kind === "BOMB_TRAP") {
      rect(g,4,4,24,24,"#5c282e");
      g.save(); g.translate(3,2); g.scale(.84,.84);
      bomb(g,undefined,"trap"); g.restore();
      return;
    }
    arrow(g,kind.slice("BOUNCE_".length),"#ffd24c");
  }

  function chest(g) {
    shadow(g,26);
    rect(g,3,8,26,20,"#1c0d09");
    rect(g,4,9,24,18,"#9c4d28");
    rect(g,4,9,24,4,"#cf773c");
    rect(g,4,17,24,2,"#2a140c");
    rect(g,7,10,3,16,"#e6aa4c"); rect(g,22,10,3,16,"#e6aa4c");
    rect(g,13,15,6,8,"#ffe07d"); rect(g,15,17,2,3,"#472512");
  }

  function coin(g) {
    shadow(g,18,24);
    outlinedShape(g,"#f6b635","#47250a",[[9,7],[23,7],[26,11],[26,21],[23,25],[9,25],[6,21],[6,11]],1.5);
    rect(g,9,9,14,14,"#ffda66");
    rect(g,11,11,10,10,"#f5b231");
    rect(g,14,12,4,8,"#fff3b8");
    rect(g,9,10,3,5,"#fff7d0");
  }

  function food(g) {
    shadow(g,22);
    outlinedShape(g,"#f2e2c4","#2c150c",[[5,20],[9,21],[16,14],[20,18],[13,25],[14,28],[9,29],[8,25],[4,24]],1.3);
    outlinedShape(g,"#c94c38","#33120c",[[10,13],[13,6],[19,4],[25,6],[28,12],[26,18],[21,22],[15,21]],1.5);
    rect(g,16,7,7,4,"#f28452");
    rect(g,13,13,4,4,"#e86f46");
  }

  function flame(g) {
    outlinedShape(g,"#f04c2a","#2a0d08",[[13,29],[6,24],[4,17],[9,11],[11,15],[12,6],[17,2],[18,10],
      [23,13],[25,9],[28,17],[26,24],[21,29]],1.2);
    shape(g,"#ff9a35",[[13,27],[9,21],[14,13],[16,18],[19,9],[23,17],[23,24],[19,27]]);
    shape(g,"#ffe775",[[14,26],[13,21],[17,16],[19,20],[21,24],[18,27]]);
  }

  function wallTorch(g, beat = 0) {
    // Authentic dungeon wall-mounted torch: iron bracket, wooden stick, warm flickering flame.
    const sway = (beat & 1) ? 1 : 0;
    g.save();
    const glow = g.createRadialGradient(16, 10, 2, 16, 10, 15);
    glow.addColorStop(0, "rgba(255,196,72,0.34)");
    glow.addColorStop(1, "rgba(255,130,30,0)");
    g.fillStyle = glow;
    g.fillRect(0, 0, 32, 26);
    // Iron wall mount ring & wooden handle
    rect(g,12,22,8,4,"#1c171a");
    rect(g,13,23,6,2,"#6f7582");
    outlinedShape(g,"#7d4822","#1b0d07",[[13,15],[19,15],[18,27],[14,27]],1.2);
    rect(g,15,16,2,10,"#a66534");
    // Torch cup / iron collar
    outlinedShape(g,"#565c69","#161318",[[11,13],[21,13],[20,17],[12,17]],1.2);
    rect(g,12,14,8,1,"#a5b0c0");
    // Compact lively flame at tip
    outlinedShape(g,"#eb4b23","#260b07",[[12,13],[10,9],[13+sway,5],[16,2+sway],[19-sway,5],[22,9],[20,13]],1.1);
    shape(g,"#ffa938",[[13,13],[12,9],[16,5+sway],[20,9],[19,13]]);
    shape(g,"#fff096",[[14,13],[14,10],[16,7+sway],[18,10],[18,13]]);
    g.restore();
  }

  function enemyFacingLeft(enemy, player) {
    for (const dir of [enemy.facing, enemy.state_dir, enemy.patrol_dir, enemy.flee_dir]) {
      if (dir === "LEFT") return true;
      if (dir === "RIGHT") return false;
    }
    if (enemy._faceLeft !== undefined) return enemy._faceLeft;
    if (player && Number.isFinite(player.x) && Number.isFinite(enemy.x) && player.x !== enemy.x) {
      return player.x < enemy.x;
    }
    return false;
  }

  function weapon(g, kind) {
    if (kind === "FISTS" || !kind) return;
    if (!Object.hasOwn(weaponNames,kind) || kind === "UNKNOWN_WEAPON") {
      shape(g,"#b3b3d8",[[16,5],[25,16],[16,27],[7,16]]);
      return;
    }
    if (["CAT","WHIP","FLAIL","BOW","CROSSBOW","BLUNDERBUSS","RIFLE"].includes(kind)) {
      const stroke = (color, width, points) => {
        g.lineCap = "round"; g.lineJoin = "round";
        g.strokeStyle = color; g.lineWidth = width;
        g.beginPath();
        points.forEach(([x,y], index) => index ? g.lineTo(x,y) : g.moveTo(x,y));
        g.stroke();
      };
      g.save();
      if (kind === "CAT" || kind === "WHIP" || kind === "FLAIL") {
        stroke("#813f2a",5,[[7,26],[13,20]]);
        if (kind === "FLAIL") {
          stroke("#cfc6ae",2,[[13,20],[18,12],[23,10]]);
          outlinedShape(g,"#c8bacc","#231925",[[23,4],[27,6],[30,11],[26,16],[21,14],[18,9]],1.5);
        } else {
          stroke("#d89659",2.5,[[13,20],[16,14],[11,8],[15,4],[23,5],[27,10]]);
          if (kind === "CAT") {
            stroke("#f2c982",1.8,[[15,15],[21,12],[27,13],[28,17]]);
            stroke("#f2c982",1.8,[[15,15],[22,18],[24,23]]);
          } else {
            stroke("#f2c982",1.4,[[27,10],[26,14],[22,14]]);
          }
        }
      } else if (kind === "BOW") {
        stroke("#dca767",3.5,[[6,24],[9,15],[15,9],[24,6]]);
        stroke("#e0d2a9",1.5,[[6,24],[24,6]]);
        stroke("#d4e2e6",2,[[10,22],[25,19],[21,17],[25,19],[22,23]]);
      } else if (kind === "CROSSBOW") {
        stroke("#b97448",4,[[7,23],[25,7]]);
        stroke("#e2bf79",3.3,[[12,6],[20,7],[26,13],[27,20]]);
        stroke("#ddd6ba",1.4,[[12,6],[27,20]]);
        stroke("#e2e7f2",1.8,[[14,16],[25,6]]);
      } else {
        stroke("#995d31",5,[[7,24],[15,17],[23,10]]);
        stroke("#d9d5cc",kind === "BLUNDERBUSS" ? 5.5 : 2.8,[[16,16],[26,6]]);
        if (kind === "BLUNDERBUSS") stroke("#d9d5cc",4,[[24,4],[28,8]]);
        stroke("#755b42",2,[[10,21],[11,26],[15,25]]);
      }
      g.restore();
      return;
    }
    g.save();
    g.translate(16,16); g.rotate(Math.PI/4); g.translate(-16,-16);
    const metal = kind === "HEAVY_BLADE" ? "#9bf5f0" : "#ebe9f2";
    const edge = kind === "HEAVY_BLADE" ? "#3b8aa8" : "#6b667d";
    const size = {SHORT_BLADE:[5,10,17],HEAVY_BLADE:[7,8,17],CLEAVER:[11,5,19],
      PIKE:[5,2,12],LANCE:[4,2,21],LONGSWORD:[7,3,21]}[kind];
    const [width,top,bottom] = size;
    const left = Math.floor((32-width)/2);
    rect(g,13,bottom,6,28-bottom,"#1c110d");
    rect(g,14,bottom,4,27-bottom,kind === "PIKE" ? "#9c6238" : "#783f2e");
    if (kind === "LANCE") {
      outlinedShape(g,"#d99c45","#2b170b",[[10,22],[22,22],[21,27],[11,27]],1.2);
    } else {
      rect(g,left-3,bottom-1,width+6,5,"#2a180d");
      rect(g,left-2,bottom,width+4,3,"#f3bd59");
    }
    outlinedShape(g,edge,"#191620",[[16,top-2],[left+width,top+3],[left+width,bottom],[left,bottom],[left,top+3]],1.3);
    rect(g,left+1,top+3,Math.max(1,width-2),bottom-top-3,metal);
    rect(g,15,27,3,2,"#ffd073");
    g.restore();
  }


  function slime(g, kind, beat) {
    const [edge,body,light,shine] = {
      STATIC_CORE:["#14592c","#39b54a","#7be05b","#c8ffad"],
      AXIS_HOPPER:["#16477a","#2b8be0","#6ec5ff","#d0f2ff"],
      ORBIT_CUBE:["#8a3316","#ed6a26","#ffaa4c","#ffe49e"],
    }[kind];
    const bodyShape = {
      STATIC_CORE:[[4,25],[4,19],[7,14],[11,11],[21,11],[25,14],[28,19],[28,25],[24,28],[8,28]],
      AXIS_HOPPER:[[5,25],[6,18],[9,12],[13,8],[19,8],[23,12],[26,18],[27,25],[23,28],[9,28]],
      ORBIT_CUBE:[[5,24],[5,13],[9,9],[23,9],[27,13],[27,24],[23,28],[9,28]],
    }[kind];
    shadow(g,24);
    g.save();
    const odd = (beat & 1) === 1;
    if (kind === "AXIS_HOPPER") {
      g.translate(16, 28);
      g.scale(odd ? 0.92 : 1.04, odd ? 1.10 : 0.95);
      g.translate(-16, odd ? -30.5 : -28);
    } else if (kind === "STATIC_CORE") {
      g.translate(16, 28);
      g.scale(odd ? 1.06 : 0.97, odd ? 0.92 : 1.04);
      g.translate(-16, -28);
    } else {
      g.translate(16, 28);
      g.scale(odd ? 0.95 : 1.04, odd ? 1.06 : 0.95);
      g.translate(-16, odd ? -29.5 : -28);
    }
    outlinedShape(g,edge,"#0e0809",bodyShape,1.8);
    rect(g,9,14,14,11,body); rect(g,7,19,18,6,body);
    rect(g,11,12,10,3,light); rect(g,10,14,5,2,shine);
    rect(g,11,19,3,4,"#12090d"); rect(g,19,19,3,4,"#12090d");
    rect(g,12,19,1,1,"#fff"); rect(g,20,19,1,1,"#fff");
    g.restore();
  }

  function skeleton(g, enemy, beat, faceLeft) {
    const [bone,edge,shine] = {
      CADENCE_GUARD:["#ede6dc","#7c706b","#ffffff"],
      SPLIT_GUARD:["#f0b33e","#8a5219","#ffea94"],
      ARMORED_SPLIT:["#776b8a","#362c44","#beb2d4"],
    }[enemy.type];
    const primed = Boolean(enemy.primed) && enemy.awake !== false && !enemy.split;
    const windTell = enemy.ai_state === "WIND" && enemy.awake !== false;
    shadow(g,20);
    g.save();
    if (faceLeft) { g.translate(32,0); g.scale(-1,1); }
    const step = (beat & 1) ? 1 : 0;
    const crouch = primed ? 1 : 0;
    // Wind-pull spell telegraph aura for Black Skeleton Mage
    if (windTell) {
      g.save();
      g.strokeStyle = step ? "#a86eff" : "#78f0ff";
      g.lineWidth = 2;
      g.beginPath(); g.arc(16, 12, 13, 0.2, Math.PI * 1.4); g.stroke();
      g.strokeStyle = step ? "#78f0ff" : "#d7b3ff";
      g.beginPath(); g.arc(16, 12, 9, Math.PI * 0.9, Math.PI * 2.1); g.stroke();
      g.restore();
    }
    // Ribcage & legs with subtle alternating march stride.
    rect(g,11,13+crouch,10,11-crouch,"#120a0d");
    rect(g,12,14+crouch,8,9-crouch,edge);
    rect(g,13,15+crouch,6,2,bone); rect(g,13,19+crouch,6,2,bone);
    if (enemy.split) {
      // Headless panic sprint stride!
      rect(g,9+step*2,23,4,5,bone); rect(g,19-step*2,23,4,5,bone);
      rect(g,8+step*2,28,5,2,shine); rect(g,19-step*2,28,5,2,shine);
    } else {
      rect(g,11,23+step,4,5-step,bone); rect(g,17,24-step,4,4+step,bone);
      rect(g,10,28,5,2,shine); rect(g,17,28,5,2,shine);
    }
    if (primed || windTell) {
      // Iconic Crypt of the NecroDancer arms hoisted HIGH ABOVE the skull!
      outlinedShape(g,bone,"#120a0d",[[11,17],[5,12],[3,3],[5,-6],[10,-6],[10,-1],[8,4],[8,10],[12,14]],1.4);
      outlinedShape(g,bone,"#120a0d",[[21,17],[27,12],[29,3],[27,-6],[22,-6],[22,-1],[24,4],[24,10],[20,14]],1.4);
      // Crisp bright bony claws/fingers raised above the crown
      rect(g,5,-6,2,3,shine); rect(g,8,-6,2,3,shine);
      rect(g,22,-6,2,3,shine); rect(g,25,-6,2,3,shine);
    } else if (enemy.split) {
      // Headless frantic waving arms alternating high/low each beat!
      if (step) {
        outlinedShape(g,bone,"#120a0d",[[11,16],[4,11],[5,3],[9,4],[9,10],[12,14]],1.3);
        outlinedShape(g,bone,"#120a0d",[[21,15],[28,18],[27,24],[23,23],[23,19],[20,17]],1.3);
      } else {
        outlinedShape(g,bone,"#120a0d",[[11,15],[4,18],[5,24],[9,23],[9,19],[12,17]],1.3);
        outlinedShape(g,bone,"#120a0d",[[21,16],[28,11],[27,3],[23,4],[23,10],[20,14]],1.3);
      }
    } else {
      // Resting beat: arms relaxed at sides
      outlinedShape(g,bone,"#120a0d",[[7,15],[11,15],[11,24],[7,24]],1.3);
      outlinedShape(g,bone,"#120a0d",[[21,15],[25,15],[25,24],[21,24]],1.3);
    }
    if (enemy.split) {
      // Exposed spine bone stump at neck
      rect(g,14,11,4,3,bone); rect(g,15,11,2,2,shine);
      g.restore();
      return;
    }
    // Crisp skull facing slightly forward (shifted 1px right so left/right turn is immediately visible!).
    const sy = crouch;
    outlinedShape(g,bone,"#120a0d",[[10,4+sy],[22,4+sy],[23,13+sy],[20,15+sy],[12,15+sy],[9,13+sy]],1.5);
    rect(g,12,4+sy,8,2,shine);
    rect(g,13,8+sy,3,3,"#1a0d12"); rect(g,19,8+sy,3,3,"#1a0d12");
    if (primed) {
      // Chattering open jaw ready to strike!
      rect(g,13,13+sy,7,3,"#1a0d12");
      rect(g,14,13+sy,1,1,shine); rect(g,16,13+sy,1,1,shine); rect(g,18,13+sy,1,1,shine);
      rect(g,13,16+sy,7,2,bone);
    } else {
      rect(g,14,13+sy,6,2,edge);
    }
    if (enemy.type === "ARMORED_SPLIT") {
      // Clean steel helmet band integrated onto skull
      outlinedShape(g,"#4c3f63","#120a0d",[[9,3+sy],[23,3+sy],[24,7+sy],[8,7+sy]],1.3);
      rect(g,10,4+sy,12,2,"#9d8eb8");
      if (enemy.verticalShield) {
        const up = enemy.verticalShield === "UP", rim = up ? 2 : 30, inward = up ? 1 : -1;
        outlinedShape(g,"#5a677d","#120a0d",
          [[8,rim+4*inward],[9,rim],[23,rim],[24,rim+4*inward],[16,rim+8*inward]],1.4);
        rect(g,11,up ? rim+1 : rim-3,10,2,"#b0c1d6");
      } else if (enemy.shield) {
        outlinedShape(g,"#5a677d","#120a0d",[[22,12+sy],[29,12+sy],[29,24+sy],[25,27+sy],[22,24+sy]],1.4);
        rect(g,24,14+sy,3,9,"#b0c1d6");
      }
    }
    g.restore();
  }

  function zombie(g, enemy, beat, faceLeft) {
    shadow(g,22);
    g.save();
    if (faceLeft) { g.translate(32,0); g.scale(-1,1); }
    const step = (beat & 1) ? 1 : 0;
    const facingUp = (enemy.facing ?? enemy.patrol_dir) === "UP";
    g.translate(step ? 1 : 0, step ? -1 : 0);
    outlinedShape(g,"#89a853","#14120c",[[9,3],[23,3],[23,13],[9,13]],1.5);
    rect(g,10,4,12,3,"#435733");
    if (facingUp) {
      rect(g,10,7,12,5,"#6e8c3f");
    } else {
      rect(g,18,7,3,3,"#fff099"); rect(g,19,8,1,1,"#1f120d");
    }
    outlinedShape(g,"#73465a","#140c0f",[[9,13],[22,13],[22,25],[9,25]],1.5);
    rect(g,12,14,8,6,"#9e657a");
    if (!facingUp) outlinedShape(g,"#98b85e","#14120c",[[13,15+step],[30,14+step],[30,19+step],[13,20+step]],1.3);
    rect(g,11,24+step,4,5-step,"#544b48"); rect(g,17,24-step,4,4+step,"#423b3a");
    g.restore();
  }

  function bat(g, enemy, beat) {
    const boss = enemy.type === "CHAOS_WISP_KING";
    const heavy = enemy.variant === "HEAVY";
    const rapid = enemy.variant === "RAPID";
    const greenBat = enemy.native_id === 8 || enemy.native_type === "Bat3";
    const wingUp = (beat & 1) === 0;
    const tipY = wingUp ? 3 : 13;
    const midY = wingUp ? 9 : 16;
    const lowerY = wingUp ? 20 : 26;
    const bob = wingUp ? 1 : -1.5;
    // Authentic Crypt of the NecroDancer Bat & Direbat colors!
    const [outer,inner,light,body,eye] = heavy
      ? ["#5c341d","#9c5f35","#e0a668","#754223","#ff5544"]
      : boss
        ? ["#a37412","#e8b525","#ffe985","#c99218","#ff3d3d"]
        : greenBat
          ? ["#17662c","#34b852","#9effa8","#218f3d","#ffe866"]
          : rapid
            ? ["#9e2030","#e6424c","#ffaba0","#b82a38","#ffe770"]
            : ["#2163a8","#4aa5f0","#a8e5ff","#2a77c4","#fff6b8"];
    const scale = boss ? (legendMode ? 1.0 : (heavy ? 1.86 : 1.74)) : 0.84;
    shadow(g, boss ? (legendMode ? 26 : 42) : 18, boss ? 28 : 26);
    g.save();
    g.translate(16, 26 + bob);
    g.scale(scale, scale);
    g.translate(-16, -26);
    outlinedShape(g,outer,"#0d0709",[[-1,tipY],[6,midY],[10,midY-2],[12,15],[20,15],
      [22,midY-2],[26,midY],[33,tipY],[30,lowerY],[25,lowerY-4],[22,lowerY+1],
      [20,20],[18,26],[14,26],[12,20],[10,lowerY+1],[7,lowerY-4],[2,lowerY]],1.6);
    shape(g,inner,[[1,tipY+3],[7,midY+2],[10,midY],[12,18],[9,lowerY-3],[6,lowerY-6],[4,lowerY-3]]);
    shape(g,inner,[[31,tipY+3],[25,midY+2],[22,midY],[20,18],[23,lowerY-3],[26,lowerY-6],[28,lowerY-3]]);
    rect(g,10,8,4,7,outer); rect(g,18,8,4,7,outer);
    outlinedShape(g,body,"#12080a",[[10,12],[22,12],[22,24],[10,24]],1.3);
    rect(g,12,14,3,3,eye); rect(g,18,14,3,3,eye);
    rect(g,13,19,6,2,"#240d14");
    rect(g,13,20,2,3,"#fff6e5"); rect(g,17,20,2,3,"#fff6e5");
    if (boss) {
      rect(g,11,11,10,2,light);
      rect(g,0,tipY+1,4,2,light); rect(g,28,tipY+1,4,2,light);
    }
    g.restore();
  }

  function shade(g, phased, beat, faceLeft) {
    g.save();
    g.globalAlpha *= phased ? .34 : .92;
    if (faceLeft) { g.translate(32,0); g.scale(-1,1); }
    const sway = (beat & 1) ? 1 : -1;
    g.translate(0, sway);
    outlinedShape(g,phased ? "#8bbbc9" : "#8ed8e6","#1c364d",[[5,25],[5,13],[8,6],[13,3],[19,3],[24,6],[27,13],
      [27,26+sway],[22,22],[18,28-sway],[14,23],[9,28+sway]],1.5);
    shape(g,phased ? "#c8ecf5" : "#e3fdff",[[8,22],[8,14],[11,8],[14,6],[19,6],[23,9],[24,14],[24,22],[20,19],[16,24],[12,20]]);
    if (phased) {
      // Calm closed spectral eyes when phased/invulnerable
      rect(g,12,13,4,2,"#2c4e6b"); rect(g,20,13,4,2,"#2c4e6b");
    } else {
      // Menacing wide solid eyes when tangible and chasing!
      rect(g,12,11,4,6,"#132a47"); rect(g,20,11,4,6,"#132a47");
      rect(g,14,12,1,2,"#a8f4ff"); rect(g,22,12,1,2,"#a8f4ff");
      rect(g,16,19,4,3,"#28506e");
    }
    g.restore();
  }

  function ambusher(g, beat, faceLeft) {
    // Authentic red-hooded dark Wraith from NecroDancer!
    g.save();
    if (faceLeft) { g.translate(32,0); g.scale(-1,1); }
    const bob = (beat & 1) ? -1.5 : 1;
    g.translate(0, bob);
    outlinedShape(g,"#d92d2d","#140608",[[10,3],[22,3],[25,10],[22,15],[26,25],[20,28],[16,23],[12,28],[6,25],[10,15],[7,10]],1.6);
    shape(g,"#ff594d",[[11,4],[21,4],[23,10],[10,10]]);
    shape(g,"#2a0a0d",[[9,14],[23,14],[24,24],[16,21],[8,24]]);
    rect(g,13,8,3,3,"#fff7d6"); rect(g,19,8,3,3,"#fff7d6");
    rect(g,13,15,8,4,"#a82026");
    g.restore();
  }

  function monkey(g, enemy, beat, faceLeft) {
    const pale = enemy.type === "PALE_STALKER";
    const {grabbing} = enemy;
    const [fur,body,face,shine] = pale
      ? ["#f2eee4","#d4cec4","#f5c6a8","#ffffff"]
      : ["#9944c4","#762fa1","#f2b6c6","#cc84ed"];
    if (!grabbing) shadow(g,22);
    g.save();
    if (faceLeft) { g.translate(32,0); g.scale(-1,1); }
    const hop = grabbing ? 0 : ((beat & 1) ? -2 : 0);
    g.translate(0, hop);
    outlinedShape(g,fur,"#160a14",[[19,22],[25,20],[28,15-hop],[27,9-hop],[22,9-hop],[23,13-hop],[24,16],[20,19]],1.3);
    outlinedShape(g,body,"#160a14",[[8,16],[24,16],[24,27],[8,27]],1.4);
    outlinedShape(g,fur,"#160a14",[[6,8],[10,8],[10,14],[6,14]],1.2);
    outlinedShape(g,fur,"#160a14",[[22,8],[26,8],[26,14],[22,14]],1.2);
    outlinedShape(g,fur,"#160a14",[[9,5],[23,5],[23,19],[9,19]],1.5);
    rect(g,12,10,10,8,face);
    rect(g,11,6,10,2,shine);
    rect(g,13,11,2,3,"#1f0e21"); rect(g,19,11,2,3,"#1f0e21");
    rect(g,15,15,4,2,"#5e2b3e");
    if (grabbing) {
      outlinedShape(g,fur,"#160a14",[[5,18],[11,18],[11,23],[5,23]],1.1);
      outlinedShape(g,fur,"#160a14",[[21,18],[27,18],[27,23],[21,23]],1.1);
      star(g,7,5,"#ff9ef5"); star(g,25,21,"#ffe27a");
    }
    g.restore();
  }

  function minotaur(g, enemy, beat, faceLeft) {
    const heavy = enemy.variant === "HEAVY";
    const charging = enemy.ai_state === "CHARGING" && enemy.awake !== false;
    const stunned = enemy.ai_state === "STUNNED" && enemy.awake !== false;
    const flip = enemy.state_dir === "LEFT" ? true : enemy.state_dir === "RIGHT" ? false : faceLeft;
    const scale = legendMode ? 1.0 : (heavy ? 1.92 : 1.80);
    const step = (beat & 1) ? 1 : 0;
    shadow(g, legendMode ? 26 : 42, 28);
    g.save();
    g.translate(16, 28);
    g.scale(scale, scale);
    g.translate(-16, -28);
    const [hide,chestCol,mane,horn] = heavy
      ? ["#52414f","#756270","#2c202b","#f2e1c4"]
      : ["#9e5c3e","#c47d54","#5e301e","#fff0cf"];

    // Swirling dust puffs & fiery rush streaks behind hooves while charging!
    if (charging) {
      g.save();
      const dir = enemy.state_dir;
      if (dir === "UP") {
        rect(g,6,26,5,5,"rgba(242,206,148,0.82)"); rect(g,19,25,6,5,"rgba(242,206,148,0.75)");
        rect(g,3,18+step*2,2,10,"#ff9d42"); rect(g,27,16-step*2,2,10,"#ff9d42");
      } else if (dir === "DOWN") {
        rect(g,6,2,5,5,"rgba(242,206,148,0.80)"); rect(g,20,3,5,4,"rgba(242,206,148,0.72)");
        rect(g,3,4+step*2,2,10,"#ff9d42"); rect(g,27,6-step*2,2,10,"#ff9d42");
      } else {
        const backX = flip ? 26 : -2;
        const streakX = flip ? 24 : -4;
        rect(g,backX,22-step,6,6,"rgba(245,212,158,0.85)");
        rect(g,backX+(flip?3:-3),25,5,4,"rgba(232,175,112,0.75)");
        rect(g,streakX,11+step*2,9,2,"#ff9a38");
        rect(g,streakX,17-step*2,11,2,"#ffd56b");
      }
      g.restore();
    }

    g.save();
    if (flip) { g.translate(32,0); g.scale(-1,1); }
    if (charging) {
      // BULL-RUSH POSE: hunched muscular body leaning forward, head lowered, horns thrust aggressively ahead!
      g.translate(2, 2);
      outlinedShape(g,hide,"#140a08",[[3,11],[26,13],[24,23],[5,23]],1.6);
      rect(g,9,14,12,7,chestCol);
      if (heavy) {
        rect(g,4,11,8,5,"#8c93a8"); rect(g,19,12,7,5,"#8c93a8");
      }
      // Galloping legs
      rect(g,4+step*2,22,6,6,hide); rect(g,18-step*2,21,6,6,hide);
      rect(g,3+step*2,26,7,3,"#241612"); rect(g,18-step*2,25,7,3,"#241612");
      // Lowered bull head & forward-gouging curved horns!
      outlinedShape(g,hide,"#140a08",[[14,9],[29,11],[28,22],[14,20]],1.5);
      rect(g,14,9,11,3,mane);
      // Forward-aimed battering-ram horns
      outlinedShape(g,horn,"#24140c",[[20,12],[29,10],[35,6],[32,12],[24,15]],1.3);
      outlinedShape(g,horn,"#24140c",[[17,10],[23,7],[28,3],[26,8],[20,12]],1.2);
      // Blazing red rage eye + nostril snort puff!
      rect(g,22,13,4,2,"#ff2e2e"); rect(g,24,13,2,2,"#fff066");
      rect(g,18,17,10,5,"#d99c77");
      rect(g,23,18,2,2,"#3d1d14");
      rect(g,22,21,4,2,"#ffd25e");
      // Hot snorting steam clouds from nostrils
      rect(g,29,17+step,4,3,"rgba(255,244,225,0.85)");
      rect(g,32,15-step,3,2,"rgba(255,230,190,0.75)");
    } else {
      // Standard proud stance (or slumped dazed posture when stunned!)
      const slump = stunned ? 2 : 0;
      g.translate(0, slump);
      outlinedShape(g,hide,"#140a08",[[4,13],[28,13],[26,24],[6,24]],1.6);
      rect(g,10,15,12,8,chestCol);
      if (heavy) {
        rect(g,4,13,7,5,"#8c93a8"); rect(g,21,13,7,5,"#8c93a8");
      }
      rect(g,7,23+(stunned?0:step),6,6-(stunned?1:step),hide);
      rect(g,19,23+(stunned?0:1-step),6,6-(stunned?1:1-step),hide);
      rect(g,6,27-slump*0.5,7,3,"#241612"); rect(g,19,27-slump*0.5,7,3,"#241612");
      // Towering horned bull head
      const headDrop = stunned ? 2 : 0;
      outlinedShape(g,hide,"#140a08",[[9,5+headDrop],[25,5+headDrop],[24,16+headDrop],[10,16+headDrop]],1.5);
      rect(g,10,5+headDrop,14,3,mane);
      outlinedShape(g,horn,"#24140c",[[10,9+headDrop],[5,7+headDrop],[2,1+headDrop],[6,3+headDrop],[10,6+headDrop]],1.3);
      outlinedShape(g,horn,"#24140c",[[24,9+headDrop],[29,7+headDrop],[32,1+headDrop],[28,3+headDrop],[24,6+headDrop]],1.3);
      if (stunned) {
        // Dazed X-eyes!
        rect(g,12,9+headDrop,4,4,"#1f0d12"); rect(g,20,9+headDrop,4,4,"#1f0d12");
        rect(g,12,9+headDrop,1,1,"#ffe875"); rect(g,15,9+headDrop,1,1,"#ffe875");
        rect(g,13,10+headDrop,2,2,"#ffe875");
        rect(g,12,12+headDrop,1,1,"#ffe875"); rect(g,15,12+headDrop,1,1,"#ffe875");
        rect(g,20,9+headDrop,1,1,"#ffe875"); rect(g,23,9+headDrop,1,1,"#ffe875");
        rect(g,21,10+headDrop,2,2,"#ffe875");
        rect(g,20,12+headDrop,1,1,"#ffe875"); rect(g,23,12+headDrop,1,1,"#ffe875");
      } else {
        rect(g,12,10,4,2,"#ff3b3b"); rect(g,20,10,4,2,"#ff3b3b");
      }
      rect(g,12,13+headDrop,10,5,"#d99c77");
      rect(g,14,14+headDrop,2,2,"#3d1d14"); rect(g,18,14+headDrop,2,2,"#3d1d14");
      rect(g,15,17+headDrop,4,2,"#ffd25e"); // Golden nose ring
    }
    g.restore();

    // Orbiting golden dizzy stars overhead when STUNNED!
    if (stunned) {
      const phase = beat % 3;
      const pts = [[6,2],[16,-1],[26,2],[21,5],[11,5]];
      for (let i = 0; i < 3; i++) {
        const [sx, sy] = pts[(i * 2 + phase) % pts.length];
        star(g, sx, sy, i === 0 ? "#fff7a8" : "#ffd84d");
      }
    }
    // Crisp charge direction chevron ahead of hooves
    if (charging && enemy.state_dir) {
      const [dx, dy] = travel[enemy.state_dir] ?? [0, 0];
      arrow(g, enemy.state_dir, "#ffe066", 16 + dx * 12, 26 + dy * 4, .48);
    }
    g.restore();
  }

  function dragon(g, enemy, beat, faceLeft) {
    // Colossal Crypt of the NecroDancer Red (2.28x) & Green (2.08x) Dragon!
    const brawler = enemy.variant === "BRAWLER";
    const charging = !brawler && enemy.awake !== false && enemy.ai_state === "CHARGING_BEAM";
    const breathOpen = charging || Boolean(enemy._firing);
    const flip = enemy.state_dir ? enemy.state_dir === "LEFT" : faceLeft;
    const scale = legendMode ? 1.0 : (brawler ? 2.08 : 2.28);
    const beatOdd = (beat & 1) === 1;
    const wingLift = charging ? -2.5 : (beatOdd ? -1.5 : 1);
    const [tailCol,wingDark,wingLight,body,scales,head,jaw,belly,horn] = brawler
      ? ["#1d4f2d","#1c5c33","#4ca855","#2f7d41","#65c466","#4ca855","#348746","#cde380","#ffe49e"]
      : ["#7d1320","#8a1826","#d93434","#b82028","#e84a3c","#d93434","#a31a24","#ffbc59","#ffe29e"];
    shadow(g, legendMode ? 28 : 54, 29);
    g.save();
    g.translate(16, 29);
    g.scale(scale, scale);
    g.translate(-16, -29);
    if (charging) {
      // Incandescent heat aura gathering before fire breath!
      const aura = g.createRadialGradient(flip ? 6 : 26, 14, 2, flip ? 6 : 26, 14, 17);
      aura.addColorStop(0, beatOdd ? "rgba(255,220,90,0.62)" : "rgba(255,140,40,0.52)");
      aura.addColorStop(0.55, "rgba(255,60,20,0.28)");
      aura.addColorStop(1, "rgba(255,40,10,0)");
      g.fillStyle = aura;
      g.fillRect(-4, -4, 40, 36);
    }
    if (flip) { g.translate(32,0); g.scale(-1,1); }
    // Spiked tail sweeping behind
    outlinedShape(g,tailCol,"#140608",[[10,20],[3,19],[0,23],[1,27],[6,25],[11,24]],1.3);
    // Huge sweeping bat-like dragon wings with lively beat flap
    outlinedShape(g,wingDark,"#140608",[[8,19],[1,6+wingLift],[8,8+wingLift],[13,0+wingLift],[18,7+wingLift],[23,4+wingLift],[20,18]],1.5);
    shape(g,wingLight,[[8,17],[3,9+wingLift],[9,11+wingLift],[13,3+wingLift],[16,10+wingLift],[21,7+wingLift],[18,17]]);
    // Muscular dragon torso & plated belly (glowing hot orange when charging fire!)
    outlinedShape(g,body,"#140608",[[8,14],[22,14],[23,26],[9,26]],1.5);
    rect(g,10,16,10,8,charging ? "#ff6830" : scales);
    rect(g,15,18,6,7,charging ? "#ffe478" : belly);
    rect(g,15,20,6,1,charging ? "#ff7b24" : "#9e4b22");
    rect(g,15,23,6,1,charging ? "#ff7b24" : "#9e4b22");
    // Heavy clawed legs
    outlinedShape(g,tailCol,"#140608",[[9,24],[15,24],[15,30],[8,30]],1.2);
    outlinedShape(g,tailCol,"#140608",[[18,24],[24,24],[25,30],[18,30]],1.2);
    rect(g,9,29,2,2,"#fff0c9"); rect(g,13,29,2,2,"#fff0c9");
    rect(g,19,29,2,2,"#fff0c9"); rect(g,23,29,2,2,"#fff0c9");
    if (breathOpen) {
      // FIRE-BREATH PRE-FIRE WINDUP: Head reared back, jaw hinged WIDE OPEN, blazing throat + fireball orb!
      // Glowing molten throat inside wide-open jaws
      shape(g,"#ff551a",[[21,11],[31,10],[31,18],[21,17]]);
      shape(g,"#ffdf59",[[22,12],[29,12],[29,16],[22,16]]);
      rect(g,23,13,4,2,"#fffbe0");
      // Upper head & raised snout
      outlinedShape(g,head,"#140608",[[15,4],[27,4],[31,8],[31,12],[22,12],[16,13]],1.5);
      // Hinged-open lower jaw
      outlinedShape(g,jaw,"#140608",[[18,15],[31,17],[30,21],[19,19]],1.4);
      // Curved ivory horns
      outlinedShape(g,horn,"#24110b",[[15,5],[11,0],[17,2],[19,5]],1.1);
      outlinedShape(g,horn,"#24110b",[[20,5],[21,0],[24,2],[24,5]],1.1);
      // Fierce incandescent eye + upper & lower fangs
      rect(g,21,7,4,3,"#fff680"); rect(g,23,7,2,3,"#b81414");
      rect(g,26,11,2,2,"#fff8e6"); rect(g,29,11,2,2,"#fff8e6");
      rect(g,26,16,2,2,"#fff8e6"); rect(g,29,16,2,2,"#fff8e6");
      // Blazing charging fireball orb & sparks right at mouth tip!
      if (charging) {
        const r = beatOdd ? 5.2 : 4.2;
        g.fillStyle = "rgba(255,68,20,0.88)";
        g.beginPath(); g.arc(32, 14, r, 0, Math.PI * 2); g.fill();
        g.fillStyle = "#ffae2b";
        g.beginPath(); g.arc(32, 14, r * 0.68, 0, Math.PI * 2); g.fill();
        g.fillStyle = "#fffbe0";
        g.beginPath(); g.arc(32, 14, r * 0.36, 0, Math.PI * 2); g.fill();
        rect(g,33,7+(beatOdd?0:2),2,2,"#ffe470");
        rect(g,29,19-(beatOdd?1:0),2,2,"#ff7b24");
      }
    } else {
      // Standard fierce horned dragon head & closed snapping jaw
      outlinedShape(g,head,"#140608",[[16,6],[27,6],[28,15],[17,15]],1.5);
      outlinedShape(g,jaw,"#140608",[[22,11],[31,12],[31,18],[22,17]],1.4);
      // Curved ivory horns
      outlinedShape(g,horn,"#24110b",[[16,7],[13,2],[18,4],[20,7]],1.1);
      outlinedShape(g,horn,"#24110b",[[21,7],[22,2],[25,4],[25,7]],1.1);
      // Glowing fierce eye + fangs
      rect(g,22,9,4,3,"#ffe866"); rect(g,24,9,2,3,"#24080e");
      rect(g,25,16,2,2,"#fff8e6"); rect(g,28,16,2,2,"#fff8e6");
    }
    g.restore();
  }

  function drawRipples(g) {
    g.strokeStyle = "#a8f2ff";
    g.lineWidth = 1.6;
    for (const [width,height] of [[13,4.5],[9,2.5]]) {
      g.beginPath();
      g.ellipse(16,25,width,height,0,0,2*Math.PI);
      g.stroke();
    }
  }

  const classicEnemyStyle = {"0": ["STATIC_CORE", "STANDARD"], "1": ["AXIS_HOPPER", "STANDARD"], "2": ["ORBIT_CUBE", "STANDARD"], "3": ["CADENCE_GUARD", "STANDARD"], "4": ["SPLIT_GUARD", "STANDARD"], "5": ["ARMORED_SPLIT", "STANDARD"], "6": ["DRIFT_WISP", "STANDARD"], "7": ["DRIFT_WISP", "RAPID"], "9": ["CLING_STALKER", "STANDARD"], "10": ["PALE_STALKER", "STANDARD"], "11": ["SHY_SHADE", "STANDARD"], "12": ["PATROL_HUSK", "STANDARD"], "13": ["DUSK_CHASER", "STANDARD"], "400": ["CHAOS_WISP_KING", "STANDARD"], "401": ["CHAOS_WISP_KING", "HEAVY"], "402": ["BEAM_WYRM", "BRAWLER"], "403": ["BEAM_WYRM", "STANDARD"], "407": ["RAM_WARDEN", "STANDARD"], "408": ["RAM_WARDEN", "HEAVY"], "8": ["DRIFT_WISP", "RAPID"], "102": ["ARMORED_SPLIT", "STANDARD"], "105": ["ARMORED_SPLIT", "STANDARD"], "204": ["ARMORED_SPLIT", "STANDARD"]};
  const classicEnemyStyleByName = {"Green Slime": ["STATIC_CORE", "STANDARD"], "Blue Slime": ["AXIS_HOPPER", "STANDARD"], "Orange Slime": ["ORBIT_CUBE", "STANDARD"], "White Skeleton": ["CADENCE_GUARD", "STANDARD"], "Yellow Skeleton": ["SPLIT_GUARD", "STANDARD"], "Black Skeleton": ["ARMORED_SPLIT", "STANDARD"], "Blue Bat": ["DRIFT_WISP", "STANDARD"], "Red Bat": ["DRIFT_WISP", "RAPID"], "Green Bat": ["DRIFT_WISP", "RAPID"], "Purple Monkey": ["CLING_STALKER", "STANDARD"], "White Monkey": ["PALE_STALKER", "STANDARD"], "Ghost": ["SHY_SHADE", "STANDARD"], "Zombie": ["PATROL_HUSK", "STANDARD"], "Wraith": ["DUSK_CHASER", "STANDARD"], "Black Armored Skeleton": ["ARMORED_SPLIT", "STANDARD"], "Black Skeleton Mage": ["ARMORED_SPLIT", "STANDARD"], "Black Skeleton Knight": ["ARMORED_SPLIT", "STANDARD"], "Yellow DireBat": ["CHAOS_WISP_KING", "STANDARD"], "Brown DireBat": ["CHAOS_WISP_KING", "HEAVY"], "Green Dragon": ["BEAM_WYRM", "BRAWLER"], "Red Dragon": ["BEAM_WYRM", "STANDARD"], "Light Minotaur": ["RAM_WARDEN", "STANDARD"], "Dark Minotaur": ["RAM_WARDEN", "HEAVY"], "Slime": ["STATIC_CORE", "STANDARD"], "Slime2": ["AXIS_HOPPER", "STANDARD"], "Slime3": ["ORBIT_CUBE", "STANDARD"], "Skeleton": ["CADENCE_GUARD", "STANDARD"], "Skeleton2": ["SPLIT_GUARD", "STANDARD"], "Skeleton3": ["ARMORED_SPLIT", "STANDARD"], "SkeletonHeadless": ["CADENCE_GUARD", "STANDARD"], "Skeleton2Headless": ["SPLIT_GUARD", "STANDARD"], "Skeleton3Headless": ["ARMORED_SPLIT", "STANDARD"], "Armoredskeleton3": ["ARMORED_SPLIT", "STANDARD"], "Skeletonmage3": ["ARMORED_SPLIT", "STANDARD"], "Skeletonknight3": ["ARMORED_SPLIT", "STANDARD"], "Bat": ["DRIFT_WISP", "STANDARD"], "Bat2": ["DRIFT_WISP", "RAPID"], "Bat3": ["DRIFT_WISP", "RAPID"], "Monkey": ["CLING_STALKER", "STANDARD"], "Monkey2": ["PALE_STALKER", "STANDARD"], "BatMiniboss": ["CHAOS_WISP_KING", "STANDARD"], "BatMiniboss2": ["CHAOS_WISP_KING", "HEAVY"], "Dragon": ["BEAM_WYRM", "BRAWLER"], "DragonRed": ["BEAM_WYRM", "STANDARD"], "Dragon2": ["BEAM_WYRM", "STANDARD"], "Minotaur": ["RAM_WARDEN", "STANDARD"], "Minotaur2": ["RAM_WARDEN", "HEAVY"]};
  const classicPhaseState = {charge:"CHARGING", fire_tell:"CHARGING_BEAM", wind_tell:"WIND", stunned:"STUNNED"};
  const classicEncounterNames = {VariantA:"钉影虫", VariantB:"蓝蘑菇（旧版）", VariantC:"镜像",
    VariantD:"追击猎犬", VariantE:"石像"};
  function classicEncounterType(enemy) {
    const kind = enemy.native_type ?? enemy.type;
    return Object.hasOwn(classicEncounterNames,kind) ? kind : null;
  }
  function classicNormalizeEnemy(enemy) {
    if (enemy.disguise) return enemy;
    const style = classicEnemyStyleByName[enemy.native_type ?? enemy.type] ?? classicEnemyStyle[enemy.native_id];
    const ai_state = enemy.ai_state ?? classicPhaseState[enemy.phase];
    const extra = {ai_state, split:enemy.split ?? Boolean(enemy.headless)};
    if (style) {
      return {...enemy, ...extra, type:style[0], variant:style[1],
        is_boss:enemy.is_boss ?? (style[0] === "BEAM_WYRM" || style[0] === "RAM_WARDEN" || style[0] === "CHAOS_WISP_KING")};
    }
    return {...enemy, ...extra};
  }
  function drawFallingEnemy(g, enemy, beat, shift) {
    g.beginPath();
    g.rect(0,0,32,30);
    g.clip();
    g.translate(shift,10);
    drawEnemy(g,enemy,beat);
  }
  function drawEncounterEnemy(g, enemy, type) {
    const ready = enemy.telegraph === "IMMINENT";
    const winding = enemy.telegraph === "FORMING";
    shadow(g,25,28);
    if (type === "VariantA") {
      const lift = ready ? -5 : winding ? -2 : 0;
      outlinedShape(g,"#654479","#180d22",
        [[3,26],[6,18],[11,17],[12,12+lift],[19,12+lift],[21,17],[27,18],[29,26]],1.5);
      shape(g,"#cd8bdf",[[8,21],[13,17+lift],[19,17+lift],[24,21]]);
      rect(g,11,22,3,2,"#ffe38f"); rect(g,18,22,3,2,"#ffe38f");
    } else if (type === "VariantB") {
      const glow = ready ? "#b6fffa" : "#68cbcf";
      outlinedShape(g,"#52929e","#12222b",[[12,14],[20,14],[23,27],[9,27]],1.5);
      outlinedShape(g,glow,"#12222b",[[3,14],[8,7],[15,3],[23,6],[29,14],[23,18],[8,18]],1.5);
      rect(g,10,10,3,3,"#f0ffed"); rect(g,20,9,3,3,"#f0ffed");
      rect(g,13,19,2,2,"#143443"); rect(g,18,19,2,2,"#143443");
    } else if (type === "VariantC") {
      const side = enemy.facing === "LEFT" ? -1 : 1;
      g.save();
      g.translate(16,0); g.scale(side,1); g.translate(-16,0);
      outlinedShape(g,"#626981","#211c38",[[4,24],[5,17],[12,13],[17,17],[16,25]],1.4);
      outlinedShape(g,"#e2cbd5","#211c38",[[9,26],[11,16],[16,13],[22,14],[26,26]],1.5);
      outlinedShape(g,"#a68faf","#211c38",[[10,11],[12,5],[20,5],[24,10],[20,17],[13,15]],1.5);
      rect(g,18,9,4,2,"#fff4c3");
      g.restore();
    } else if (type === "VariantD") {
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
    } else if (type === "VariantE") {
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
    }
    g.save();
    rect(g,24,0,8,9,"#252035");
    g.fillStyle="#fff4d4"; g.font="bold 7px monospace"; g.textAlign="center"; g.textBaseline="middle";
    g.fillText(type.at(-1),28,4.8);
    g.restore();
  }
  function drawEnemy(g, enemy, beat) {
    if (enemy.disguise) { chest(g); return; }
    if (enemy.appeared === false && state.bot) return;
    const encounterType = classicEncounterType(enemy);
    if (encounterType) {
      drawEncounterEnemy(g,enemy,encounterType);
      return;
    }
    const style = classicEnemyStyleByName[enemy.native_type ?? enemy.type] ?? classicEnemyStyle[enemy.native_id];
    if (style) enemy = classicNormalizeEnemy(enemy);
    else if (!Object.hasOwn(enemyNames,enemy.type)) {
      const nm = String(enemy.native_type || enemy.type || "").toLowerCase();
      if (nm.includes("shopkeeper")) {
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
      }
      outlinedShape(g,"#4f3663","#120a14",[[6,5],[26,5],[26,28],[6,28]],1.4);
      g.fillStyle="#f6d8a4"; g.font="bold 11px sans-serif"; g.textAlign="center";
      g.fillText((enemy.native_type || enemy.type || "?").slice(0,2),16,20);
      return;
    }
    const faceLeft = enemyFacingLeft(enemy, state.currentPlayer);
    g.save();
    if (enemy.awake === false) g.globalAlpha = .62;
    switch (enemy.type) {
      case "STATIC_CORE": case "AXIS_HOPPER": case "ORBIT_CUBE":
        slime(g,enemy.type,beat); break;
      case "CADENCE_GUARD": case "SPLIT_GUARD": case "ARMORED_SPLIT":
        skeleton(g,enemy,beat,faceLeft); break;
      case "PATROL_HUSK": zombie(g,enemy,beat,faceLeft); break;
      case "DRIFT_WISP": case "CHAOS_WISP_KING":
        bat(g,enemy,beat); break;
      case "SHY_SHADE": shade(g,enemy.phased_out,beat,faceLeft); break;
      case "DUSK_CHASER": ambusher(g,beat,faceLeft); break;
      case "CLING_STALKER": case "PALE_STALKER":
        monkey(g,enemy,beat,faceLeft); break;
      case "RAM_WARDEN": minotaur(g,enemy,beat,faceLeft); break;
      case "BEAM_WYRM": dragon(g,enemy,beat,faceLeft); break;
    }
    g.restore();
    if (enemy.in_water) drawRipples(g);
    if (enemy.awake === false && !legendMode) {
      g.save();
      g.font="bold 10px monospace"; g.textAlign="center"; g.textBaseline="middle";
      g.lineWidth=2.5; g.strokeStyle="#120908"; g.strokeText("z",26,5);
      g.fillStyle="#ffe7ba"; g.fillText("z",26,5);
      g.restore();
    }
    if (enemy.is_boss && !legendMode && Number.isFinite(enemy.max_hp) && enemy.max_hp > 0) {
      const barW = enemy.type === "BEAM_WYRM" ? 46 : 36;
      const bx = 16 - barW / 2;
      rect(g,bx-1,30,barW+2,5,"#100709");
      rect(g,bx,31,barW,3,"#471a20");
      rect(g,bx,31,Math.max(0,barW*enemy.hp/enemy.max_hp),3,"#ff5240");
    }
  }

  function drawHeldWeapon(g, player) {
    const w = player.weapon;
    if (!w || w === "FISTS") return;
    g.save();
    if (player.facing === "LEFT") {
      g.translate(-2, 11);
      g.scale(-0.62, 0.62);
      g.translate(-16, 0);
    } else if (player.facing === "UP") {
      g.translate(18, 5);
      g.rotate(-0.45);
      g.scale(0.58, 0.58);
    } else if (player.facing === "DOWN") {
      g.translate(17, 13);
      g.rotate(0.45);
      g.scale(0.60, 0.60);
    } else {
      g.translate(18, 10);
      g.scale(0.62, 0.62);
    }
    weapon(g, w);
    g.restore();
  }

  function drawPlayer(g, player) {
    // Classic Cadence: golden hair, cobalt headband, crimson adventurer tunic, holding equipped weapon!
    shadow(g,23,27);
    const flip = player.facing === "LEFT";
    const backView = player.facing === "UP";
    const armor = String(player.armor || "").toLowerCase();
    const tunic = armor.includes("plate") || armor.includes("chain") ? "#95a1b3"
      : armor.includes("leather") ? "#8c5732" : "#cf3038";
    const tunicHi = armor.includes("plate") || armor.includes("chain") ? "#c8d4e3"
      : armor.includes("leather") ? "#b37342" : "#e84545";
    g.save();
    if (flip) { g.translate(32,0); g.scale(-1,1); }
    // Golden hair & ponytail silhouette
    outlinedShape(g,"#f2c544","#1a0e09",[[6,5],[12,2],[22,2],[25,6],[24,15],[8,15],[5,11]],1.5);
    // Blue headband
    rect(g,9,4,14,3,"#2e86de"); rect(g,10,4,10,1,"#78c2ff");
    if (backView) {
      // Back of golden hair & headband ribbon when facing UP
      rect(g,9,7,14,8,"#e5b334");
      rect(g,12,8,8,5,"#f7d059");
      rect(g,14,5,4,4,"#2e86de");
    } else {
      // Face (shifted slightly forward so left/right turn reads cleanly)
      rect(g,12,8,10,7,"#fbd0ab");
      rect(g,14,10,2,2,"#211414"); rect(g,19,10,2,2,"#211414");
    }
    // Adventurer tunic (or armor!) & belt
    outlinedShape(g,tunic,"#1a0a0c",[[9,15],[23,15],[24,25],[8,25]],1.5);
    rect(g,11,16,10,5,tunicHi);
    rect(g,9,21,14,2,"#d99f36"); rect(g,15,21,3,2,"#ffe485");
    // Boots
    rect(g,10,25,5,5,"#59341d"); rect(g,17,25,5,5,"#59341d");
    rect(g,10,28,5,2,"#26140b"); rect(g,17,28,5,2,"#26140b");
    g.restore();
    if (!legendMode) drawHeldWeapon(g, player);
    if (player.grabbed || player.grabbed_by != null) rect(g,9,24,14,3,"#d37be5");
  }

  function drawItem(g, item) {
    if (item.kind === "COINS") {
      coin(g);
      if (state.bot && Number.isInteger(item.amount)) {
        rect(g,11,22,20,9,"#37213e");
        g.fillStyle="#ffdc87"; g.font="bold 9px monospace"; g.textAlign="center"; g.textBaseline="middle";
        g.fillText(String(item.amount),21,26);
      }
    }
    else if (item.kind === "FOOD") food(g);
    else if (item.kind === "BOMB") bomb(g);
    else if (item.kind === "WEAPON") weapon(g,item.weapon);
    else shape(g,"#d6a9cd",[[16,8],[23,16],[16,24],[9,16]]);
  }


  const collections = ["enemies","traps","chests","ground_items","active_bombs"];
  const trapTypes = new Set(["SPIKE","BOMB_TRAP","BOUNCE_UP","BOUNCE_DOWN","BOUNCE_LEFT","BOUNCE_RIGHT"]);
  const cellKey = (x,y) => x + "," + y;
  const layerName = depth => "1-" + depth;

  function requireReplay(condition) {
    if (!condition) throw new Error("文件内容不符合 v1.2、v1.3 或 v1.4 回放格式。");
  }

  function validateView(view, rows, width, height, currentRules) {
    const onBoard = entity => Number.isSafeInteger(entity?.x) && entity.x >= 0 && entity.x < width &&
      Number.isSafeInteger(entity?.y) && entity.y >= 0 && entity.y < height;
    const player = view?.player;
    requireReplay(onBoard(player) && Object.hasOwn(weaponNames,player.weapon) && Object.hasOwn(travel,player.facing) &&
      Number.isInteger(player.hp) && Number.isInteger(player.max_hp) &&
      player.max_hp >= 1 && player.hp >= 0 &&
      (!currentRules || (player.max_hp <= 10 && player.hp <= player.max_hp)));
    requireReplay(Array.isArray(rows) && rows.length === height &&
      rows.every(row => typeof row === "string" && row.length === width && /^[?./+~=ds#<>wkGgcif-]+$/.test(row)));
    for (const name of collections) requireReplay(Array.isArray(view[name]) && view[name].every(onBoard));
    requireReplay(
      view.traps.every(entry => typeof entry.type === "string") &&
      view.ground_items.every(item => item.kind !== "WEAPON" || Object.hasOwn(weaponNames,item.weapon)));
  }

  function readReplay(replay) {
    requireReplay(replay?.schema_version === "classic-native-replay/v1" && typeof replay.meta?.bot_name === "string" &&
      typeof replay.meta.mode === "string" && typeof replay.meta.reason === "string" &&
      Array.isArray(replay.depths) && replay.depths.length > 0 && replay.depths.length <= 3);
    const currentRules = replay.schema_version !== "1.2";
    const frames = [];
    const options = [];
    for (const depth of replay.depths) {
      requireReplay(Number.isInteger(depth?.depth) && depth.depth >= 1 && depth.depth <= 3 &&
        Number.isSafeInteger(depth.width) && depth.width > 0 && Number.isSafeInteger(depth.height) && depth.height > 0 &&
        Number.isSafeInteger(depth.max_beats) && depth.max_beats > 0 &&
        Array.isArray(depth.frames) && !!depth.opening && !!depth.observation);
      const depthStart = frames.length;
      options.push(new Option(layerName(depth.depth),depthStart));
      const opening = { ...depth.opening, turn_id:depth.observation.turn_id, beat:depth.observation.beat,
        action:"OPENING", think_ms:0, timed_out:false, events:[], bot_view:depth.observation,
        observation:depth.observation, player_observation:depth.player_observation };
      const hasPublicFrames = true;
      let before = opening;
      for (const frame of hasPublicFrames ? depth.frames : [opening, ...depth.frames]) {
        validateView(frame,frame?.true_tiles,depth.width,depth.height,currentRules);
        const pair = cell => Array.isArray(cell) && cell.length === 2 && cell.every(Number.isInteger);
        requireReplay(Number.isInteger(frame.beat) && Number.isInteger(frame.turn_id) &&
          Array.isArray(frame.events) && frame.events.every(event => typeof event?.kind === "string" &&
            (event.tiles === undefined || (Array.isArray(event.tiles) && event.tiles.every(pair)))) &&
          Object.hasOwn(actionNames,frame.action));

        frames.push({depth,depthStart,frame,world:hasPublicFrames ? before : frame});
        before = frame;
      }
      if (hasPublicFrames && before.player_view) {
        frames.push({depth,depthStart,frame:before,world:before,settled:true});
      }
    }
    return {frames,options};
  }

  function classicWorldView(world) {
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

  function sceneAtCurrentFrame() {
    
    const {depth,depthStart,frame,world,settled} = state.frames[state.index];
    if (state.bot) {
      if (settled) return publicPlayerScene(frame.player_view,depthStart,true);
      if (frame.player_observation) return publicPlayerScene(frame.player_observation,depthStart,false);
      const view = classicWorldView(frame.observation);
      return {
        depth:view,depthStart,view,rows:view.tiles,beat:view.beat,layer:view.depth,
        visible:new Set(view.visible.map(([x,y]) => cellKey(x,y))),events:view.last_events,
        action:null,thinkMs:null,timedOut:false,
      };
    }
    return {
      depth,depthStart,view:classicWorldView(world),rows:world.true_tiles,beat:settled ? frame.player_view.beat : frame.beat,layer:depth.depth,visible:null,
      events:world.events,action:frame.action,thinkMs:frame.think_ms,timedOut:frame.timed_out,
    };
  }

  function chargingLane(enemy, rows, visible, at, beat) {
    const vector = travel[enemy.state_dir];
    if (!vector) return;
    const [dx,dy] = vector;
    const pulse = (beat & 1) === 1;
    let x=enemy.x+dx, y=enemy.y+dy;
    while ("./~-<>wif".includes(rows[y]?.[x] ?? "!") && (!visible || visible.has(cellKey(x,y)))) {
      at(x,y,() => {
        rect(ctx,0,5,32,22,pulse ? "rgba(255,64,22,0.42)" : "rgba(255,44,18,0.28)");
        rect(ctx,0,5,32,2,"rgba(255,196,80,0.85)");
        rect(ctx,0,25,32,2,"rgba(255,196,80,0.85)");
        rect(ctx,0,12,32,8,pulse ? "rgba(255,160,52,0.45)" : "rgba(255,120,38,0.32)");
        // Directional fire chevrons marching down the danger corridor
        const shift = pulse ? 4 : 0;
        for (const base of [6, 18]) {
          const cx = dx >= 0 ? base + shift : 32 - base - shift;
          const tip = dx >= 0 ? cx + 5 : cx - 5;
          shape(ctx,"#ffe67a",[[cx,11],[tip,16],[cx,21],[cx-(dx>=0?2:-2),19],[tip-(dx>=0?3:-3),16],[cx-(dx>=0?2:-2),13]]);
        }
      });
      x+=dx; y+=dy;
    }
  }

  function drawSignal(g, stage) {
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
    }
    if (event.kind === "PULSE_BEAM" || event.kind === "DRAGON_FIREBALL" || event.kind === "EXPLOSION") {
      const cells = event.tiles ?? event.cells ?? [];
      for (const [x,y] of cells) at(x,y,() => {
        if (event.kind === "PULSE_BEAM" || event.kind === "DRAGON_FIREBALL") {
          rect(ctx,0,3,32,26,"rgba(255,58,18,0.52)");
          rect(ctx,0,7,32,18,"rgba(255,108,34,0.85)");
          rect(ctx,0,11,32,10,"#ffd954");
          rect(ctx,0,14,32,4,"#fffbe0");
          rect(ctx,4,5,9,3,"#ff9a38"); rect(ctx,18,24,10,3,"#ff8a30");
          rect(ctx,12,2,4,2,"#ffe478"); rect(ctx,22,27,4,2,"#ffd25e");
        } else {
          rect(ctx,0,0,32,32,"#ff6e3088");
          star(ctx,16,16,"#fff6c4");
          rect(ctx,4,5,4,3,"#ffae70"); rect(ctx,25,4,3,4,"#ffae70");
          rect(ctx,25,24,4,4,"#ff8a69"); rect(ctx,3,24,4,3,"#ffb67a");
        }
      });
    } else if (event.kind === "DAMAGE") {
      at(event.x,event.y,() => {
        rect(ctx,16,-2,16,12,"#6b141c");
        ctx.fillStyle="#fff0cf";
        ctx.font="bold 9px monospace"; ctx.textAlign="center"; ctx.textBaseline="middle";
        ctx.fillText("−"+event.amount,24,4);
      });
    }
  }

  function firingDirection(enemy, beams) {
    for (const beam of beams) {
      const tiles = beam.tiles ?? beam.cells ?? [];
      if (!tiles.length) continue;
      const [x,y] = tiles[0];
      const dx = x-enemy.x;
      if (y !== enemy.y || Math.abs(dx) !== 1) continue;
      if (tiles.length > 1 && tiles[1][0]-x !== dx) continue;
      return dx < 0 ? "LEFT" : "RIGHT";
    }
    return null;
  }

  function drawMap(scene) {
    const {width,height} = viewport.getBoundingClientRect();
    const pixelRatio = window.devicePixelRatio || 1;
    const pixelWidth = Math.round(width*pixelRatio);
    const pixelHeight = Math.round(height*pixelRatio);
    if (map.width !== pixelWidth || map.height !== pixelHeight) {
      map.width=pixelWidth; map.height=pixelHeight;
    }
    ctx.setTransform(pixelRatio,0,0,pixelRatio,0,0);
    ctx.imageSmoothingEnabled = false;
    ctx.clearRect(0,0,width,height);
    if (!scene || width<24 || height<24) return;

    const {depth,view,rows,visible,events,beat} = scene;

    const camera = visible ? view.camera : null;
    const wide = !!scene.known || state.meta.mode === "original_observation";
    const columns = camera?.width ?? (wide ? 32 : 13), rowsOnScreen = camera?.height ?? (wide ? 17 : 9);
    const cell = visible ? Math.min(64,width/columns,height/rowsOnScreen) :
      Math.min(64,Math.floor(Math.min((width-22)/depth.width,(height-22)/depth.height)*pixelRatio)/pixelRatio);
    if (cell <= 0) return;

    const left = Math.round(camera ? (width-cell*columns)/2-cell*camera.x :
      visible ? width/2-cell*(view.player.x+.5) : (width-cell*depth.width)/2);
    const top = Math.round(camera ? (height-cell*rowsOnScreen)/2-cell*camera.y :
      visible ? height/2-cell*(view.player.y+.5) : (height-cell*depth.height)/2);
    const at = (x,y,draw) => {

      if (!Number.isInteger(x) || !Number.isInteger(y)) return;
      if (visible) {
        if (camera && (x<camera.x || y<camera.y || x>=camera.x+columns || y>=camera.y+rowsOnScreen)) return;
        const screenX = left + x*cell, screenY = top + y*cell;
        if (screenX + cell < 0 || screenY + cell < 0 || screenX >= width || screenY >= height) return;
      } else if (x<0 || y<0 || x>=depth.width || y>=depth.height) return;
      ctx.save();
      ctx.translate(left+x*cell,top+y*cell);
      ctx.scale(cell/32,cell/32);
      draw();
      ctx.restore();
    };

    const known = scene.known ?? (visible ? rows.flatMap((row,y) =>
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
    }

    for (const entry of view.traps) at(entry.x,entry.y,() => {
      if (entry.visibility === "remembered" && visible?.has(cellKey(entry.x,entry.y))) ctx.globalAlpha=.32;
      trap(ctx,entry.type,entry.direction);
    });

    // Only Bot memory is dimmed. Its unknown tiles stay blank and its live entities
    // are painted from the supplied Bot snapshot.
    if (visible) {
      for (const {x,y} of known) {
        if (!visible.has(cellKey(x,y))) at(x,y,() => rect(ctx,0,0,32,32,"#0c091ad1"));
      }
    }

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
    });
    for (const item of view.ground_items) at(item.x,item.y,() => drawItem(ctx,item));
    const beams = events.filter(event =>
      (event.kind === "PULSE_BEAM" || event.kind === "DRAGON_FIREBALL") && (event.tiles?.length || event.cells?.length));
    const player = view.player;
    state.currentPlayer = player;
    const prevFrame = state.index > 0 ? state.frames[state.index - 1] : null;
    const prevEnemies = (prevFrame && prevFrame.depth === depth)
      ? (state.bot ? (prevFrame.frame.player_observation?.enemies ?? prevFrame.frame.bot_view?.enemies ?? []) : (prevFrame.world?.enemies ?? prevFrame.frame.enemies ?? []))
      : [];
    const prevById = new Map();
    for (const pe of prevEnemies) if (pe.id != null) prevById.set(pe.id, pe);
    const actors = [];
    for (const enemy of view.enemies) {
      const beamWyrm = enemy.type === "BEAM_WYRM" && enemy.variant !== "BRAWLER" && enemy.awake !== false;
      if (beamWyrm && enemy.ai_state === "CHARGING_BEAM") chargingLane(enemy,rows,visible,at,beat);
      if (enemy.grabbing && !enemy.falling) continue;
      let faceLeft = enemy._faceLeft;
      if (faceLeft === undefined && enemy.id != null && prevById.has(enemy.id)) {
        const pe = prevById.get(enemy.id);
        if (enemy.x < pe.x) faceLeft = true;
        else if (enemy.x > pe.x) faceLeft = false;
      }
      const fireDir = beamWyrm && beams.length ? firingDirection(enemy,beams) : null;
      const sprite = fireDir
        ? {...enemy,state_dir:fireDir,_firing:true,_faceLeft:faceLeft}
        : (faceLeft !== undefined ? {...enemy,_faceLeft:faceLeft} : enemy);
      const isLarge = enemy.is_boss || enemy.type === "BEAM_WYRM" || enemy.type === "RAM_WARDEN" || enemy.type === "CHAOS_WISP_KING";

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
      }});
    }
    actors.push({
      y:player.y, order:1, x:player.x,
      draw:() => { drawPlayer(ctx,player); if (player.in_water) drawRipples(ctx); },
    });
    // Y-sort actors so towering Dragons / Minotaurs / Direbats overlap naturally in 2.5D!
    actors.sort((a,b) => a.y - b.y || a.order - b.order || a.x - b.x);
    for (const actor of actors) at(actor.x, actor.y, actor.draw);

    for (const enemy of view.enemies) {
      if (!enemy.grabbing || enemy.falling) continue;
      at(enemy.x,enemy.y,() => {
        ctx.translate(14,0); ctx.scale(.58,.58);
        drawEnemy(ctx,enemy,beat);
      });
    }
    for (const entry of view.active_bombs) at(entry.x,entry.y,() => {
      if ((entry.x === player.x && entry.y === player.y) ||
          view.enemies.some(enemy => entry.x === enemy.x && entry.y === enemy.y)) {
        ctx.translate(0,16); ctx.scale(.53,.53);
      }
      bomb(ctx,entry.fuse,entry.source);
    });
    // Bot snapshots report perceived event names but provide no event coordinates.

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
    }
  }

  function paintIcon(canvas, draw) {
    const g = canvas.getContext("2d");
    g.imageSmoothingEnabled = false;
    g.setTransform(canvas.width/32,0,0,canvas.height/32,0,0);
    g.clearRect(0,0,32,32);
    legendMode = true;
    try { draw(g); } finally { legendMode = false; }
  }

  function addLegend(id, entries) {
    const panel = byId(id);
    for (const [name,draw] of entries) {
      const row = document.createElement("div");
      row.className="legend-item";
      const icon = document.createElement("canvas");
      icon.width=32; icon.height=32;
      icon.setAttribute("aria-hidden","true");
      paintIcon(icon,draw);
      row.append(icon,document.createTextNode(name));
      panel.append(row);
    }
  }

  function eventLabel(event, view) {
    const kind = typeof event === "string" ? event : event.kind;
    const grabber = kind === "GRAB" ? view.enemies.find(enemy => enemy.grabbing) : null;
    const name = grabber ? enemyNames[grabber.type]+"附身" : (eventNames[kind] ?? kind);
    if (typeof event === "string") return name;
    const position = Number.isInteger(event.x) && Number.isInteger(event.y) ? "（"+event.x+", "+event.y+"）" : "";
    const amount = event.amount === undefined ? "" : " · "+event.amount;
    const bounce = kind === "TRAP_TRIGGER" && typeof event.type === "string" && event.type.startsWith("BOUNCE_");
    const direction = bounce ? event.type.slice("BOUNCE_".length) : event.direction;
    const glyph = Object.hasOwn(arrowText,direction) ? " "+arrowText[direction] : "";

    if (event.type === "TRAVEL_RUNE" && (kind === "TRAP_ARMED" || kind === "TRAP_TRIGGER")) {
      return (kind === "TRAP_ARMED" ? "踏上传送符文" : "触发传送符文")+position;
    }
    if ((kind === "SIGNAL_STRIKE" || kind === "AREA_ATTACK") && Array.isArray(event.cells)) {
      return name+" · "+event.cells.length+" 格";
    }
    const landing = event.landing_cell;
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
    return name+(bounce ? " · 弹板" : "")+glyph+position+amount+origin;
  }

  function renderHud({depth,depthStart,view,layer,beat,events,action,thinkMs,timedOut}) {
    const player = view.player;
    setText("hud-depth",layerName(layer));
    const stock = view.shop_stock ?? [];
    const names = stock.map(sale => {
      const item = sale.drop ?? {};
      return (weaponDisplayName(item.weapon,item.native_type) ?? item.native_type ?? item.kind ?? "未知货品")
        + " " + (sale.price ?? "?") + " 金 (" + sale.x + ", " + sale.y + ")";
    });
    setText("classic-equipment", [player.shovel,player.armor,player.food,...names].filter(Boolean).join(" · "));
    setText("hud-beat","第 "+beat+(depth.max_beats == null ? "" : " / "+depth.max_beats)+" 拍");
    const progress = byId("pulse");
    progress.hidden = !Number.isInteger(depth.max_beats);
    if (!progress.hidden) {
      progress.max=depth.max_beats;
      progress.value=beat;
    }
    const hearts = byId("hearts");
    const displayMaxHp = Math.min(player.max_hp,20);
    const halfHearts = Math.round(displayMaxHp*player.hp/player.max_hp);
    hearts.replaceChildren(...Array.from({length:Math.ceil(displayMaxHp/2)},(_,index) => {
      const heart = document.createElement("span");
      const remaining = halfHearts-index*2;
      heart.className=remaining>=2 ? "heart full" : remaining===1 ? "heart half" : "heart empty-heart";
      heart.setAttribute("aria-hidden","true");
      return heart;
    }));
    hearts.setAttribute("aria-label","生命值 "+player.hp+" / "+player.max_hp+" 半心");
    setText("hp-number",player.hp+" / "+player.max_hp);
    byId("water-status").hidden = !player.in_water;
    const weaponLabel = weaponDisplayName(player.weapon,player.weapon_item);
    setText("hud-weapon",Number.isInteger(player.weapon_ammo) ?
      weaponLabel + " · " + player.weapon_ammo + "/" + player.weapon_ammo_max : weaponLabel);
    paintIcon(byId("hud-weapon-icon"),g => weapon(g,player.weapon));
    setText("hud-bombs",player.bombs);
    setText("hud-food",player.foods);
    setText("hud-coins",player.coins);
    setText("hud-chain",player.multiplier == null ? "—" : "×"+player.multiplier);
    byId("hud-chain").title=player.chain_streak == null ? "" : "连续击杀 "+player.chain_streak+" 次";
    setText("hud-action",action ? actionNames[action] : "玩家可感知事件");
    const list = byId("events");
    const previous = state.bot ? view.previous_floor : null;
    const labels = [
      ...(previous?.last_events ?? []).map(event => `第 ${previous.depth} 层 · ${eventLabel(event,view)}`),
      ...events.map(event => eventLabel(event,view)),
    ];
    list.replaceChildren(...labels.map(text => {
      const item = document.createElement("li");
      item.textContent=text;
      return item;
    }));
    list.hidden=!labels.length;
    const viewpoint = state.bot ? "玩家视角" : "全图回放";
    map.setAttribute("aria-label",viewpoint+"，"+layerName(layer)+"，第 "+beat+" 拍");
    byId("depth").value=depthStart;
    byId("timeline").value=state.index;
    byId("prev").disabled=state.index===0;
    byId("next").disabled=state.index===state.frames.length-1;
    setText("frame-count",(state.index+1)+" / "+state.frames.length);
  }

  function renderEncounterLegend({view,visible}) {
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

  function render() {
    const scene = sceneAtCurrentFrame();
    drawMap(scene);
    renderHud(scene);
    renderMinimap(scene);
    renderEncounterLegend(scene);
    const published = scene.playerInput;
    byId("classic-input").hidden = !published;
    setText("classic-input-json",published ? JSON.stringify(published,null,2) : "");
    setText("classic-view-description", state.bot && state.meta.mode !== "original_observation" ?
      (published ? "动作前 · Bot 收到的公开观测" :
        scene.settled ? "动作后 · 本层结算" : "旧回放 · 未记录 Bot 的公开输入") : "");
    drawBeatBar();
  }

  function setStatus(message, error = false) {
    setText("status",message);
    byId("status").dataset.error=error;
  }

  function updateHeader() {
    const {meta} = state;
    setText("replay-name",meta.bot_name || "地牢回放");
    const context = `终场 ${meta.opening_id} · 三层通关`;
    setText("record-totals", `${meta.total_beats} 拍 · 终局钱包 ${meta.final_coins} 金 · 累计赚金 ${meta.picked} 金`);
    setText("replay-details",[context,state.bot ? "" : reasonNames[meta.reason]].filter(Boolean).join(" · "));
  }

  const playback = {
    layer:1, speed:1, anchorSongSec:0, anchorPerfSec:0,
    nextAdvanceSec:0, beatPhase:0, heartPulse:0, missFlash:0, lastBeatDrawSec:0,
  };

  function frameLayer(idx) {
    const entry = state.frames[idx];
    if (!entry) return 1;
    return entry.depth?.depth ?? entry.frame?.player_observation?.depth ?? 1;
  }

  function frameBeatIndex(idx) {
    const entry = state.frames[idx];
    if (!entry) return 0;
    if (entry.settled && idx > 0) return frameBeatIndex(idx - 1) + 1;
    const obs = entry.frame?.player_observation ?? entry.frame?.observation;
    if (Number.isInteger(obs?.beatmap_index)) return obs.beatmap_index;
    return Math.max(0, idx - (entry.depthStart ?? 0));
  }

  function beatTimeSec(layer, beatIdx) {
    const track = trackForLayer(layer);
    if (beatIdx <= 0) return 0;
    return (track.offsetMs + beatIdx * track.stepMs) / 1000;
  }

  function nextFrameSongSec(idx) {
    const layer = frameLayer(idx);
    const track = trackForLayer(layer);
    const curSec = beatTimeSec(layer, frameBeatIndex(idx));
    const tempo = state.frames[idx]?.frame?.player_observation?.tempo ?? state.frames[idx]?.frame?.tempo ?? 1;
    const safeTempo = (Number.isFinite(tempo) && tempo > 0) ? tempo : 1;
    const defaultStep = (track.stepMs / 1000) / safeTempo;
    if (idx + 1 < state.frames.length && frameLayer(idx + 1) === layer) {
      const nextSec = beatTimeSec(layer, frameBeatIndex(idx + 1));
      if (nextSec > curSec + 0.01) return nextSec;
    }
    return curSec + defaultStep;
  }

  function drawBeatBar() {
    const wrap = byId("beat-bar-wrap");
    if (!wrap || !state.frames.length) return;
    wrap.hidden = false;
    const {width, height} = wrap.getBoundingClientRect();
    if (width < 40 || height < 16) return;
    const dpr = window.devicePixelRatio || 1;
    const pw = Math.round(width * dpr), ph = Math.round(height * dpr);
    if (beatCanvas.width !== pw || beatCanvas.height !== ph) {
      beatCanvas.width = pw; beatCanvas.height = ph;
    }
    beatCtx.setTransform(dpr, 0, 0, dpr, 0, 0);
    beatCtx.clearRect(0, 0, width, height);

    const cx = width / 2;
    const cy = height * 0.56;
    const span = Math.min(width * 0.44, 420);
    const visibleBeats = 4;
    const phase = state.timer !== null ? playback.beatPhase : 0;
    const pulse = state.timer !== null ? playback.heartPulse : 0;
    const miss = playback.missFlash;

    // Subtle track baseline
    beatCtx.fillStyle = "rgba(255,210,140,0.10)";
    beatCtx.fillRect(cx - span, cy - 1, span * 2, 2);

    // Converging NecroDancer vertical cyan/gold beat bars from left & right edges toward center heart!
    for (let i = 0; i < visibleBeats; i++) {
      const distBeats = (i + 1) - phase;
      const t = distBeats / visibleBeats; // 1 = outer edge, 0 = dead center
      if (t <= 0.02 || t > 1.02) continue;
      const offset = t * span;
      const alpha = Math.min(1, (1.06 - t) * 1.45);
      const near = distBeats < 0.35;
      const barH = near ? 26 : 20;
      const barW = near ? 5 : 4;
      const glowColor = miss > 0.15 ? "rgba(255,80,85," + (alpha * 0.9) + ")"
        : near ? "rgba(255,220,105," + alpha + ")"
        : "rgba(92,245,212," + (alpha * 0.92) + ")";
      const coreColor = miss > 0.15 ? "#ffd0d0" : near ? "#fff7c8" : "#d9fff5";
      for (const side of [-1, 1]) {
        const bx = Math.round(cx + side * offset - barW / 2);
        const by = Math.round(cy - barH / 2);
        beatCtx.fillStyle = glowColor;
        beatCtx.fillRect(bx - 1, by - 1, barW + 2, barH + 2);
        beatCtx.fillStyle = coreColor;
        beatCtx.fillRect(bx + 1, by + 1, Math.max(2, barW - 2), barH - 2);
      }
    }

    // Center pulsing pixel Beat Heart!
    const hScale = 1 + pulse * 0.26;
    const shake = miss > 0.05 ? Math.sin(miss * 26) * 3.5 : 0;
    beatCtx.save();
    beatCtx.translate(cx + shake, cy);
    beatCtx.scale(hScale, hScale);
    if (pulse > 0.05 || miss > 0.05) {
      const aura = beatCtx.createRadialGradient(0, 0, 3, 0, 0, 24);
      aura.addColorStop(0, miss > 0.1 ? "rgba(255,55,70,0.58)" : "rgba(255,115,82," + (pulse * 0.55) + ")");
      aura.addColorStop(1, "rgba(255,60,40,0)");
      beatCtx.fillStyle = aura;
      beatCtx.fillRect(-24, -24, 48, 48);
    }
    const heartPts = [
      [-11,-6],[-8,-10],[-3,-10],[0,-6],[3,-10],[8,-10],[11,-6],
      [11,0],[0,11],[-11,0],
    ];
    outlinedShape(beatCtx, miss > 0.2 ? "#ff2e48" : (pulse > 0.35 ? "#ff6859" : "#e32c3b"), "#1a070b", heartPts, 1.8);
    rect(beatCtx, -7, -7, 4, 3, "#ffb4a8");
    rect(beatCtx, 4, -7, 3, 2, "#ff8c80");
    beatCtx.restore();

    // Compact floor & BPM label on left of beat bar
    const layer = frameLayer(state.index);
    const track = trackForLayer(layer);
    const speed = Number(byId("speed").value) || 1;
    beatCtx.save();
    beatCtx.font = "700 12px monospace";
    beatCtx.textAlign = "left";
    beatCtx.textBaseline = "middle";
    beatCtx.fillStyle = "rgba(255,226,162,0.82)";
    beatCtx.fillText(track.label + " · " + track.bpm + " BPM" + (speed !== 1 ? " (" + speed + "×)" : ""), 14, cy);
    beatCtx.restore();
  }

  function syncPlaybackClock() {
    const idx = state.index;
    const layer = frameLayer(idx);
    const speed = Number(byId("speed").value) || 1;
    const beatIdx = frameBeatIndex(idx);
    const songSec = beatTimeSec(layer, beatIdx);
    playback.layer = layer;
    playback.speed = speed;
    playback.anchorSongSec = songSec;
    playback.nextAdvanceSec = nextFrameSongSec(idx);
    playback.anchorPerfSec = performance.now() / 1000;
    playback.beatPhase = 0;
    playback.heartPulse = 1.0;

  }

  function currentSongSec() {
    return playback.anchorSongSec + Math.max(0, performance.now() / 1000 - playback.anchorPerfSec) * playback.speed;
  }

  function animationTick() {
    if (state.timer === null) return;
    const nowPerf = performance.now() / 1000;
    const dt = Math.min(0.1, Math.max(0, nowPerf - (playback.lastBeatDrawSec || nowPerf)));
    playback.lastBeatDrawSec = nowPerf;
    playback.heartPulse = Math.max(0, playback.heartPulse - dt * 3.4);
    playback.missFlash = Math.max(0, playback.missFlash - dt * 2.8);

    const songSec = currentSongSec();
    const curLayer = frameLayer(state.index);
    const curStartSec = beatTimeSec(curLayer, frameBeatIndex(state.index));
    const stepSpan = Math.max(0.05, playback.nextAdvanceSec - curStartSec);
    playback.beatPhase = Math.max(0, Math.min(0.999, (songSec - curStartSec) / stepSpan));

    if (songSec >= playback.nextAdvanceSec - 0.004) {
      if (state.index + 1 >= state.frames.length) {
        stop();
        return;
      }
      const prevLayer = curLayer;
      state.index++;
      const newLayer = frameLayer(state.index);
      render();
      playback.heartPulse = 1.0;
      if (state.index + 1 >= state.frames.length) {
        stop();
        return;
      }
      if (newLayer !== prevLayer) {
        syncPlaybackClock();
      } else {
        const beatIdx = frameBeatIndex(state.index);
        const beatStart = beatTimeSec(newLayer, beatIdx);
        playback.nextAdvanceSec = nextFrameSongSec(state.index);
        playback.beatPhase = Math.max(0, Math.min(0.999, (songSec - beatStart) / Math.max(0.05, playback.nextAdvanceSec - beatStart)));
          }
    }
    drawBeatBar();
    state.timer = requestAnimationFrame(animationTick);
  }

  function startReplay(replay, autoplay) {
    const {frames,options} = readReplay(replay);
    stop();
    state.frames=frames;
    state.meta=replay.meta;
    state.index=0;
    state.bot=true;
    byId("god-view").setAttribute("aria-pressed","false");
    byId("bot-view").setAttribute("aria-pressed","true");
    updateHeader();
    byId("timeline").max=frames.length-1;
    byId("depth").replaceChildren(...options);
    byId("empty").hidden=true;
    for (const id of ["depth","speed","timeline","god-view","bot-view"]) byId(id).disabled=false;
    byId("play").disabled=frames.length<2;
    setStatus("");
    render();
    if (autoplay) play();
  }

  function seek(index, pause = true) {
    if (pause) stop();
    state.index=Math.max(0,Math.min(state.frames.length-1,index));
    render();
  }

  function stop() {
    if (state.timer !== null) cancelAnimationFrame(state.timer);
    state.timer=null;
    playback.beatPhase = 0;
    playback.heartPulse = 0;
    setText("play","▶ 播放");
    byId("play").setAttribute("aria-pressed","false");
    drawBeatBar();
  }

  function enqueue() {
    if (state.timer !== null) cancelAnimationFrame(state.timer);
    syncPlaybackClock();
    playback.lastBeatDrawSec = performance.now() / 1000;
    state.timer = requestAnimationFrame(animationTick);
  }

  function play() {
    if (state.frames.length<2) return;
    if (state.index+1===state.frames.length) seek(0);
    setText("play","Ⅱ 暂停");
    byId("play").setAttribute("aria-pressed","true");
    enqueue();
  }

  function togglePlayback() {
    if (state.timer!==null) stop();
    else play();
  }

  function perspective(bot) {
    state.bot=bot;
    byId("god-view").setAttribute("aria-pressed",String(!bot));
    byId("bot-view").setAttribute("aria-pressed",String(bot));
    updateHeader();
    render();
  }

  byId("play").addEventListener("click",togglePlayback);
  byId("prev").addEventListener("click",() => seek(state.index-1));
  byId("next").addEventListener("click",() => seek(state.index+1));
  byId("depth").addEventListener("change",event => seek(Number(event.target.value)));
  byId("timeline").addEventListener("input",event => seek(Number(event.target.value)));
  byId("speed").addEventListener("change",() => {
    if (state.timer!==null) enqueue();
    else drawBeatBar();
  });
  byId("god-view").addEventListener("click",() => perspective(false));
  byId("bot-view").addEventListener("click",() => perspective(true));
  document.addEventListener("keydown",event => {
    if (!state.frames.length || event.altKey || event.ctrlKey || event.metaKey ||
      event.target.closest("input,select")) return;
    if (event.code==="Space") {
      if (event.target.closest("button,summary")) return;
      if (!event.repeat) togglePlayback();
    } else if (event.code==="ArrowLeft") seek(state.index-1);
    else if (event.code==="ArrowRight") seek(state.index+1);
 else return;
    event.preventDefault();
  });
  new ResizeObserver(() => {
    drawMap(state.frames.length ? sceneAtCurrentFrame() : null);
    drawBeatBar();
  }).observe(viewport);

  addLegend("enemy-legend",[
    ...Object.entries(enemyNames).flatMap(([type,name]) => [
      [name,g => drawEnemy(g,{type},0)],
      ...Object.entries(variantNames[type] ?? {}).map(([variant,label]) => [label,g => drawEnemy(g,{type,variant},0)]),
    ]),
    ["休眠",g => drawEnemy(g,{type:"CADENCE_GUARD",awake:false},0)],
    ["陷水涟漪",drawRipples],
  ]);
  addLegend("terrain-legend",[
    ...Object.entries(terrainNames).map(([tile,name]) => [name,g => terrain(g,tile,0,0)]),
    ["尖刺",g => trap(g,"SPIKE")],
    ["传送符文",g => trap(g,"TRAVEL_RUNE")],
    ["地面预警形成中",g => drawSignal(g,"FORMING")],
    ["地面预警即将结算",g => drawSignal(g,"IMMINENT")],
    ["上一拍影响范围",drawAffectedCell],
    ...Object.entries(arrowText).map(([direction,glyph]) => ["弹板 "+glyph,g => trap(g,"BOUNCE_"+direction)]),
    ["炸弹陷阱",g => trap(g,"BOMB_TRAP")],["宝箱",chest],["玩家",g => drawPlayer(g,{facing:"RIGHT",grabbed_by:null})],
  ]);
  for (const [id,draw] of [["bomb-icon",bomb],["food-icon",food],["coin-icon",coin],["chain-icon",flame]]) {
    paintIcon(byId(id),draw);
  }

  async function loadRecord() {
    try {
      const embedded = byId("replay-data").textContent.trim();
      if (typeof DecompressionStream === "undefined") {
        throw new Error("此浏览器缺少解压功能，请用较新的浏览器打开。");
      }
      const bytes = Uint8Array.from(atob(embedded), character => character.charCodeAt(0));
      const data = new Blob([bytes]).stream().pipeThrough(new DecompressionStream("gzip"));
      const nodes = JSON.parse(await new Response(data).text());
      const unpack = value => Array.isArray(value) ? nodes[value[0]] : value;
      for (let i = 0; i < nodes.length; i++) {
        const node = nodes[i];
        nodes[i] = Array.isArray(node)
          ? node.map(unpack)
          : Object.fromEntries(Object.entries(node).map(([key, value]) => [key, unpack(value)]));
      }
      startReplay(nodes.at(-1), false);
    } catch (error) {
      setStatus("无法读取内嵌回放。 " + error.message, true);
    }
  }
  void loadRecord();
