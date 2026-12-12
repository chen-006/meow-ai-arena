(() => {
  const ACCENT = "#ffca66";
  const PARTNER_COL = "#64d8ff";
  const UNIT = 64;
  let legendMode = false;
  const atlas = window.duetAtlas;
  const heroImg = new Image();
  const heroCache = new Map();
  let beat = 0;

  // --- Low-Level Drawing Helpers (64x64 Coordinate Space) ---
  function hash2(x, y) {
    let h = Math.imul(x + 37, 374761393) ^ Math.imul(y + 91, 668265263);
    h = Math.imul(h ^ (h >>> 13), 1274126177);
    return (h ^ (h >>> 16)) >>> 0;
  }
  function rect(g, x, y, w, h, c) { g.fillStyle = c; g.fillRect(x, y, w, h); }
  function poly(g, fill, pts) {
    g.beginPath(); g.moveTo(pts[0][0], pts[0][1]);
    for (let i = 1; i < pts.length; i++) g.lineTo(pts[i][0], pts[i][1]);
    g.closePath(); g.fillStyle = fill; g.fill();
  }
  function outPoly(g, fill, stroke, pts, lw = 2.6) {
    g.beginPath(); g.moveTo(pts[0][0], pts[0][1]);
    for (let i = 1; i < pts.length; i++) g.lineTo(pts[i][0], pts[i][1]);
    g.closePath(); g.fillStyle = fill; g.fill();
    g.strokeStyle = stroke; g.lineWidth = lw; g.lineJoin = "round"; g.stroke();
  }
  function ellipse(g, cx, cy, rx, ry, fill, stroke, lw = 2.4) {
    g.beginPath(); g.ellipse(cx, cy, rx, ry, 0, 0, Math.PI * 2);
    if (fill) { g.fillStyle = fill; g.fill(); }
    if (stroke) { g.strokeStyle = stroke; g.lineWidth = lw; g.stroke(); }
  }
  function shadow(g, w = 42, y = 55) {
    g.save();
    g.fillStyle = "rgba(5,3,10,0.62)";
    g.beginPath(); g.ellipse(32, y, w * 0.5, Math.max(5, w * 0.16), 0, 0, Math.PI * 2); g.fill();
    g.restore();
  }
  function star4(g, x, y, r, color) {
    g.fillStyle = color;
    g.beginPath();
    g.moveTo(x, y - r); g.lineTo(x + r * 0.32, y - r * 0.32);
    g.lineTo(x + r, y); g.lineTo(x + r * 0.32, y + r * 0.32);
    g.lineTo(x, y + r); g.lineTo(x - r * 0.32, y + r * 0.32);
    g.lineTo(x - r, y); g.lineTo(x - r * 0.32, y - r * 0.32);
    g.closePath(); g.fill();
    rect(g, x - 1.5, y - 1.5, 3, 3, "#ffffff");
  }
  function dirXY(d) {
    if (!d) return [0, 0];
    if (typeof d === "string") {
      return d === "LEFT" ? [-1, 0] : d === "RIGHT" ? [1, 0] : d === "UP" ? [0, -1] : d === "DOWN" ? [0, 1] : [0, 0];
    }
    return [d.dx ?? d.x ?? 0, d.dy ?? d.y ?? 0];
  }
  function dirArrow(g, dx, dy, color, cx = 32, cy = 32, scale = 1) {
    if (!dx && !dy) return;
    g.save();
    g.translate(cx, cy);
    g.rotate(Math.atan2(dy, dx) + Math.PI / 2);
    g.scale(scale, scale);
    outPoly(g, color, "#140908", [[0,-16],[14,-2],[5,-2],[5,14],[-5,14],[-5,-2],[-14,-2]], 2.4);
    g.restore();
  }

  // --- Terrain & Dungeon Architecture (64x64) ---
  function drawFloorTile(g, x, y, stage, beat) {
    const h = hash2(x, y);
    const odd = (x + y) & 1;
    const isDuet = stage === "duet";
    const mortar = isDuet ? "#111726" : "#15101c";
    const pal = isDuet
      ? (odd ? ["#1f2c47","#273759","#30446e","#3d5587"] : ["#253554","#2f4269","#3a5180","#4a669e"])
      : (odd ? ["#2a2338","#342c47","#403657","#50446b"] : ["#322a42","#3e3452","#4b3f63","#5c4e78"]);
    rect(g, 0, 0, 64, 64, mortar);
    // Rich beveled dungeon boss flagstone masonry (no flat grid)
    const stones = [
      [[2,2,28,28],[32,2,30,18],[32,22,30,22],[2,32,28,30],[32,46,30,16]],
      [[2,2,36,24],[40,2,22,24],[2,28,22,34],[26,28,36,16],[26,46,36,16]],
      [[2,2,22,30],[26,2,36,20],[26,24,36,22],[2,34,22,28],[26,48,36,14]],
    ][h % 3];
    for (let i = 0; i < stones.length; i++) {
      const [sx, sy, sw, sh] = stones[i];
      const v = (h + i * 5) % 3;
      const body = pal[v], hi = pal[v + 1];
      rect(g, sx + 1, sy, sw - 2, sh, body);
      rect(g, sx, sy + 1, sw, sh - 2, body);
      rect(g, sx + 2, sy + 1, sw - 4, 2, hi);
      rect(g, sx + 1, sy + 2, 2, sh - 5, hi);
      rect(g, sx + 1, sy + sh - 2, sw - 2, 2, mortar);
    }
    // Subtle gold-etched arena inlay on checkerboard
    if ((h % 7) === 0) {
      rect(g, 8 + (h % 36), 10 + ((h >> 3) % 36), 4, 2, isDuet ? "#4d679c" : "#5e4d78");
    }
    if (!odd && (x % 2 === 0 && y % 2 === 0)) {
      g.fillStyle = isDuet ? "rgba(116,176,255,0.08)" : "rgba(255,204,112,0.06)";
      g.fillRect(6, 6, 52, 52);
    }
  }

  function drawStageTile(g, x, y) {
    // Raised golden-trimmed wooden/obsidian performance stage for Conductor!
    rect(g, 0, 0, 64, 64, "#1a1118");
    rect(g, 1, 1, 62, 54, "#4b2c2a");
    for (let py = 3; py < 52; py += 11) {
      rect(g, 2, py, 60, 8, (py % 22 === 3) ? "#633b33" : "#56322d");
      rect(g, 2, py, 60, 2, "#7d4f41");
    }
    // Ornate golden trim molding along front edge of stage
    rect(g, 0, 52, 64, 12, "#241316");
    rect(g, 1, 53, 62, 5, "#d49b42");
    rect(g, 1, 53, 62, 2, "#ffe38c");
    rect(g, 1, 58, 62, 4, "#87571d");
    // Tiny brass stage footlight stud
    if ((x & 1) === 0) {
      rect(g, 26, 54, 12, 4, "#fff4b8");
    }
  }

  function drawWallTile(g, x, y, stage, hasTorch, beat) {
    const h = hash2(x, y);
    const isDuet = stage === "duet";
    const outer = "#0b0c14";
    const capDark = isDuet ? "#222f4d" : "#2e273d";
    const capMid  = isDuet ? "#354770" : "#443a59";
    const capHi   = isDuet ? "#566fa6" : "#6c5d8a";
    const faceDark= isDuet ? "#161f36" : "#1d1829";
    const faceMid = isDuet ? "#23304f" : "#2f2740";
    const trim    = isDuet ? "#90a9d9" : "#b89c78";

    rect(g, 0, 0, 64, 64, outer);
    // 2.5D top stone parapet (y: 0..38)
    rect(g, 1, 1, 62, 37, capDark);
    const blocks = [[2,2,28,16],[32,2,30,16],[2,20,18,16],[22,20,24,16],[48,20,14,16]];
    for (let i = 0; i < blocks.length; i++) {
      const [bx, by, bw, bh] = blocks[i];
      rect(g, bx, by, bw, bh, ((h + i) & 1) ? capMid : capDark);
      rect(g, bx, by, bw, 3, capHi);
      rect(g, bx, by, 2, bh, capHi);
      rect(g, bx, by + bh - 2, bw, 2, faceDark);
    }
    // Ornamental gold boss-room molding strip
    rect(g, 1, 36, 62, 4, "#14101b");
    rect(g, 2, 37, 60, 2, trim);
    // Shaded vertical south-facing wall facade (y: 40..62)
    rect(g, 1, 40, 62, 22, faceDark);
    rect(g, 3, 42, 27, 16, faceMid); rect(g, 3, 42, 27, 2, capMid);
    rect(g, 33, 42, 28, 16, faceMid); rect(g, 33, 42, 28, 2, capMid);
    rect(g, 0, 60, 64, 4, "#07080e");

    if (hasTorch) drawWallTorch(g, beat);
  }

  function drawWallTorch(g, beat) {
    const sway = (beat & 1) ? 2 : -1;
    g.save();
    const glow = g.createRadialGradient(32, 22, 4, 32, 22, 30);
    glow.addColorStop(0, "rgba(255,204,88,0.44)");
    glow.addColorStop(0.55, "rgba(255,118,34,0.16)");
    glow.addColorStop(1, "rgba(255,90,20,0)");
    g.fillStyle = glow; g.fillRect(0, 0, 64, 56);
    // Iron bracket & handle
    rect(g, 24, 43, 16, 7, "#16131c");
    rect(g, 26, 45, 12, 3, "#7a8599");
    outPoly(g, "#854b23", "#1b0d07", [[26,28],[38,28],[36,53],[28,53]], 2.2);
    rect(g, 30, 30, 4, 21, "#b8743d");
    outPoly(g, "#596273", "#14121a", [[22,24],[42,24],[40,32],[24,32]], 2.2);
    rect(g, 24, 26, 16, 2, "#b8c4d8");
    // Three-layered dancing flame
    outPoly(g, "#eb4820", "#290a06", [[24,24],[20,16],[26+sway,8],[32,2+sway*0.5],[38-sway,8],[44,16],[40,24]], 2);
    poly(g, "#ffad38", [[26,24],[24,16],[32,7+sway*0.5],[40,16],[38,24]]);
    poly(g, "#fff4a8", [[28,24],[28,17],[32,12+sway*0.5],[36,17],[36,24]]);
    g.restore();
  }

  function drawPillar(g, stage) {
    const isDuet = stage === "duet";
    shadow(g, 52, 57);
    // Carved stone base plinth
    outPoly(g, isDuet ? "#384b73" : "#493e5e", "#100c18", [[8,48],[56,48],[58,59],[6,59]], 2.4);
    rect(g, 10, 49, 44, 3, isDuet ? "#6d88bf" : "#7e6e9e");
    // Fluted marble/stone column shaft
    outPoly(g, isDuet ? "#566d9c" : "#675a82", "#100c18", [[14,16],[50,16],[50,50],[14,50]], 2.4);
    rect(g, 18, 18, 5, 30, isDuet ? "#8ca5d6" : "#9c8dbd");
    rect(g, 29, 18, 5, 30, isDuet ? "#7690c4" : "#8778a8");
    rect(g, 41, 18, 5, 30, isDuet ? "#3b4e75" : "#4a3e63");
    // Ornate carved capital + golden trim ring
    outPoly(g, isDuet ? "#7d97cc" : "#8e7eb0", "#100c18", [[6,6],[58,6],[54,18],[10,18]], 2.4);
    rect(g, 9, 8, 46, 3, isDuet ? "#bcd0f5" : "#cfc0eb");
    rect(g, 12, 17, 40, 3, "#e6b85c");
  }

  function drawDoorTile(g) {
    // Heavy sealed iron-and-gold portcullis gate
    rect(g, 2, 2, 60, 60, "#12101a");
    outPoly(g, "#59402d", "#140b09", [[4,4],[60,4],[60,60],[4,60]], 2.6);
    rect(g, 8, 8, 48, 48, "#291e2b");
    for (const bx of [14, 24, 34, 44]) {
      rect(g, bx, 8, 5, 48, "#77859c");
      rect(g, bx + 1, 8, 2, 48, "#bdcade");
    }
    for (const by of [18, 34, 48]) {
      rect(g, 8, by, 48, 5, "#596478");
      rect(g, 8, by, 48, 2, "#9aa9bf");
    }
    // Golden seal padlock center
    outPoly(g, "#f0b43c", "#261408", [[24,25],[40,25],[42,41],[22,41]], 2.4);
    rect(g, 29, 30, 6, 7, "#241309");
  }

  // --- Arena Mechanisms & Props (64x64) ---
  function drawButtonPlate(g, done, isEntrance, beat) {
    const pulse = (beat & 1) ? 1 : 0.72;
    const base = done ? "#1e5942" : isEntrance ? "#1c4a6b" : "#5e3e12";
    const glow = done ? "#5ef2b3" : isEntrance ? "#7ce4ff" : "#ffd866";
    const trim = done ? "#a8ffd9" : isEntrance ? "#d4f7ff" : "#fff4bd";
    outPoly(g, base, "#0c0a12", [[6,10],[58,10],[58,54],[6,54]], 2.4);
    rect(g, 10, 14, 44, 36, "#141926");
    g.save();
    g.globalAlpha = done ? 0.92 : pulse;
    outPoly(g, glow, "#120c14", [[32,16],[48,32],[32,48],[16,32]], 2);
    poly(g, trim, [[32,22],[41,32],[32,42],[23,32]]);
    g.restore();
    // Corner studs
    for (const [cx, cy] of [[10,14],[50,14],[10,46],[50,46]]) rect(g, cx, cy, 4, 4, trim);
  }

  function drawBell(g, bellInfo, beat) {
    const broken = Boolean(bellInfo?.broken);
    const state = bellInfo?.state || (bellInfo?.rung ? "black" : "gold");
    const isRed = state === "red" && !broken;
    const isDark = (state === "black" || bellInfo?.rung) && !broken && !isRed;

    if (broken) {
      // Shattered bronze bell fragments on floor
      shadow(g, 44, 52);
      outPoly(g, "#6b5438", "#170e09", [[12,44],[26,38],[34,48],[16,54]], 2);
      outPoly(g, "#8a6d47", "#170e09", [[36,40],[52,44],[48,54],[34,50]], 2);
      outPoly(g, "#4f3e29", "#170e09", [[24,28],[38,30],[36,39],[22,37]], 1.8);
      rect(g, 18, 45, 8, 2, "#b59260"); rect(g, 39, 44, 8, 2, "#b59260");
      return;
    }

    const sway = isRed ? ((beat & 1) ? -0.09 : 0.09) : 0;
    const [dark, mid, hi, rim] = isRed
      ? ["#8c1c20","#e03838","#ff8f70","#ffe07a"]
      : isDark
        ? ["#262a38","#464e66","#7b86a3","#a5b0cc"]
        : ["#8a5712","#de9b28","#ffd966","#fff6bd"];

    if (isRed) {
      const aura = g.createRadialGradient(32, 34, 6, 32, 34, 34);
      aura.addColorStop(0, "rgba(255,95,70,0.52)");
      aura.addColorStop(1, "rgba(255,60,40,0)");
      g.fillStyle = aura; g.fillRect(0, 0, 64, 64);
    }
    shadow(g, 48, 57);
    // Wooden bell gallows frame
    rect(g, 8, 12, 6, 44, "#472716"); rect(g, 50, 12, 6, 44, "#472716");
    rect(g, 9, 13, 2, 42, "#784629"); rect(g, 51, 13, 2, 42, "#784629");
    outPoly(g, "#693b21", "#1a0c08", [[4,8],[60,8],[60,16],[4,16]], 2.4);
    rect(g, 6, 9, 52, 2, "#9c5c36");

    g.save();
    g.translate(32, 15);
    g.rotate(sway);
    g.translate(-32, -15);
    // Bell crown loop
    outPoly(g, mid, "#140b08", [[26,14],[38,14],[36,20],[28,20]], 2);
    // Classic flared bell dome silhouette
    outPoly(g, dark, "#140b08", [
      [24,20],[40,20],[45,28],[48,42],[53,50],[11,50],[16,42],[19,28]
    ], 2.8);
    poly(g, mid, [[25,22],[39,22],[43,30],[45,42],[49,48],[15,48],[19,42],[21,30]]);
    poly(g, hi, [[25,23],[31,23],[29,44],[21,46],[23,31]]);
    rect(g, 14, 46, 36, 4, rim);
    // Clapper ball beneath rim
    ellipse(g, 32, 52, 5.5, 4.5, rim, "#140b08", 2);
    // Target pulse mark
    if (isRed) {
      g.strokeStyle = "#ffe580"; g.lineWidth = 2.4;
      g.beginPath(); g.arc(32, 35, 25 + (beat & 1) * 3, -0.5, 0.5); g.stroke();
      g.beginPath(); g.arc(32, 35, 25 + (beat & 1) * 3, Math.PI - 0.5, Math.PI + 0.5); g.stroke();
    }
    g.restore();
  }

  function drawCoffin(g, beat) {
    const pulse = (beat & 1) ? 1 : 0.65;
    shadow(g, 46, 57);
    // Heavy black obsidian coffin standing upright
    outPoly(g, "#1d1a29", "#08060d", [[19,6],[45,6],[53,22],[46,56],[18,56],[11,22]], 2.8);
    poly(g, "#322c45", [[22,10],[42,10],[48,22],[42,52],[22,52],[16,22]]);
    poly(g, "#4c4369", [[23,11],[31,11],[28,50],[21,50],[17,22]]);
    // Glowing necromantic cross rune on lid
    g.save(); g.globalAlpha = pulse;
    rect(g, 30, 17, 4, 24, "#d25eff");
    rect(g, 23, 24, 18, 4, "#d25eff");
    rect(g, 31, 18, 2, 22, "#f6d4ff");
    rect(g, 24, 25, 16, 2, "#f6d4ff");
    g.restore();
  }

  function drawGong(g, beat) {
    const pulse = (beat & 1) ? 1 : 0.78;
    const aura = g.createRadialGradient(32, 34, 6, 32, 34, 34);
    aura.addColorStop(0, "rgba(255,214,92,0.55)");
    aura.addColorStop(1, "rgba(255,170,40,0)");
    g.fillStyle = aura; g.fillRect(0, 0, 64, 64);
    shadow(g, 52, 57);
    // Crimson ceremonial wooden gong stand
    outPoly(g, "#8c2424", "#1b0708", [[4,8],[60,8],[57,16],[7,16]], 2.4);
    rect(g, 8, 9, 48, 3, "#d44a3b");
    rect(g, 9, 15, 6, 42, "#731d1d"); rect(g, 49, 15, 6, 42, "#731d1d");
    rect(g, 5, 53, 14, 5, "#541414"); rect(g, 45, 53, 14, 5, "#541414");
    // Hanging cords
    rect(g, 22, 16, 2, 9, "#ffd970"); rect(g, 40, 16, 2, 9, "#ffd970");
    // Gleaming golden boss gong disc
    ellipse(g, 32, 37, 17, 17, "#c7811c", "#1c0e06", 2.8);
    ellipse(g, 32, 37, 13.5, 13.5, "#f5be3d", "#874e0e", 1.8);
    ellipse(g, 32, 37, 6.5, 6.5, "#ffe98a", "#a36312", 1.5);
    rect(g, 27, 26, 6, 3, "#fff9d4");
    if (pulse > 0.85) star4(g, 45, 22, 7, "#fff4a8");
  }

  function drawGoldenLute(g, beat, large = true) {
    const bob = (beat & 1) ? -2.5 : 1.5;
    if (large) {
      const aura = g.createRadialGradient(32, 32, 4, 32, 32, 32);
      aura.addColorStop(0, "rgba(255,226,105,0.62)");
      aura.addColorStop(1, "rgba(255,180,45,0)");
      g.fillStyle = aura; g.fillRect(0, 0, 64, 64);
      shadow(g, 38, 56);
    }
    g.save();
    g.translate(32, 32 + bob);
    g.rotate(-0.55);
    g.translate(-32, -32);
    // Lute neck & tuning peghead
    outPoly(g, "#b87a1c", "#1f1006", [[28,6],[36,6],[35,28],[29,28]], 2.2);
    outPoly(g, "#ffe078", "#1f1006", [[25,3],[39,3],[37,10],[27,10]], 2);
    // Pear-shaped gleaming golden body
    ellipse(g, 32, 41, 14, 15, "#e8a525", "#1f1006", 2.6);
    ellipse(g, 30, 39, 9.5, 11, "#ffd859", null);
    ellipse(g, 32, 40, 4.5, 4.5, "#592d0c", "#fff3ad", 1.6);
    // Golden strings
    rect(g, 30, 10, 1.4, 36, "#fffbe0");
    rect(g, 33, 10, 1.4, 36, "#fffbe0");
    g.restore();
    if (large) {
      star4(g, 14, 16 + bob, 6, "#fff7ba");
      star4(g, 50, 22 - bob, 5, "#ffd966");
    }
  }

  function drawStageBomb(g, bomb, turnNow, beat) {
    const rem = Math.max(0, (bomb.resolves_on ?? turnNow) - turnNow);
    const hot = rem <= 1;
    const pulse = (beat & 1) ? 1.07 : 0.96;
    shadow(g, 42, 55);
    g.save();
    g.translate(32, 36);
    g.scale(pulse, pulse);
    g.translate(-32, -36);
    // Heavy cast-iron stage demolisher bomb
    ellipse(g, 32, 37, 18, 17, hot ? "#631b24" : "#2d2838", "#0b070d", 3);
    ellipse(g, 27, 31, 7, 5, hot ? "#bf3e47" : "#6c7691", null);
    outPoly(g, "#7d6858", "#120b0c", [[27,16],[37,16],[38,22],[26,22]], 2.2);
    // Curving burning fuse
    g.strokeStyle = "#e0b070"; g.lineWidth = 4; g.lineCap = "round";
    g.beginPath(); g.moveTo(32, 16); g.quadraticCurveTo(42, 6, 50, 11); g.stroke();
    star4(g, 51, 11, hot ? 11 : 8, hot ? "#ff4040" : "#ffd859");
    // Bold countdown badge
    g.fillStyle = "#fff8dc"; g.font = "900 22px monospace";
    g.textAlign = "center"; g.textBaseline = "middle";
    g.lineWidth = 4; g.strokeStyle = "#14080a";
    const txt = String(rem || "!");
    g.strokeText(txt, 32, 39); g.fillText(txt, 32, 39);
    g.restore();
  }

  function drawFireEffect(g, playersOnly, beat) {
    const s = (beat & 1) ? 3 : -3;
    const glow = g.createRadialGradient(32, 42, 4, 32, 42, 32);
    glow.addColorStop(0, playersOnly ? "rgba(255,110,190,0.42)" : "rgba(255,120,35,0.48)");
    glow.addColorStop(1, "rgba(255,60,20,0)");
    g.fillStyle = glow; g.fillRect(0, 0, 64, 64);
    // Glowing ember base
    ellipse(g, 32, 52, 22, 8, playersOnly ? "rgba(180,40,120,0.65)" : "rgba(195,45,18,0.70)", null);
    // Multi-tongue dancing pixel flames
    outPoly(g, playersOnly ? "#e83882" : "#ed451f", "#240709", [
      [14,54],[9,38],[18,26],[21,34],[26+s,14],[34,8],[38-s,22],[46,16],[54,34],[50,54]
    ], 2.2);
    poly(g, playersOnly ? "#ff88c2" : "#ffa130", [
      [19,52],[16,40],[24,28],[29+s*0.6,20],[36,28],[43,24],[47,40],[44,52]
    ]);
    poly(g, "#fff3a6", [[25,51],[24,41],[32,30],[40,41],[38,51]]);
  }

  // --- Weapons (64x64) ---
  function drawWeapon(g, kind) {
    if (!kind || kind === "fists") return;
    if (kind === "golden_lute") { drawGoldenLute(g, 0, false); return; }
    g.save();
    if (kind === "whip" || kind === "flail") {
      const strokePath = (col, lw, pts) => {
        g.strokeStyle = col; g.lineWidth = lw; g.lineCap = "round"; g.lineJoin = "round";
        g.beginPath(); pts.forEach(([x, y], i) => i ? g.lineTo(x, y) : g.moveTo(x, y)); g.stroke();
      };
      strokePath("#1a0c09", 11, [[12,54],[24,42]]);
      strokePath("#8c4529", 7, [[12,54],[24,42]]);
      if (kind === "flail") {
        strokePath("#1a1622", 6.5, [[24,42],[35,27],[45,20]]);
        strokePath("#cfd8e6", 3.2, [[24,42],[35,27],[45,20]]);
        // Spiked steel morningstar ball
        outPoly(g, "#9faec4", "#15121d", [
          [47,8],[53,13],[59,19],[55,28],[47,33],[39,28],[36,19],[41,12]
        ], 2.4);
        ellipse(g, 47, 20, 6, 6, "#d9e4f5", null);
      } else {
        strokePath("#241109", 7.5, [[24,42],[32,29],[23,17],[32,9],[48,12],[54,23],[45,29]]);
        strokePath("#d99252", 4.2, [[24,42],[32,29],[23,17],[32,9],[48,12],[54,23],[45,29]]);
        strokePath("#ffe09c", 2.0, [[48,12],[54,23],[45,29]]);
      }
      g.restore();
      return;
    }
    // Diagonal blade / spear
    g.translate(32, 32); g.rotate(Math.PI / 4); g.translate(-32, -32);
    const isBlade = kind === "blade";
    const isSpear = kind === "spear";
    const metal = isBlade ? "#8cf7f5" : "#eef2fa";
    const edge  = isBlade ? "#2d89ad" : "#6b738c";
    const [w, top, bot] = isSpear ? [10, 4, 24] : isBlade ? [14, 12, 38] : [10, 18, 38];
    const left = 32 - w / 2;
    rect(g, 28, bot, 8, (isSpear ? 59 : 54) - bot, "#1a0e0a");
    rect(g, 29.5, bot, 5, (isSpear ? 57 : 52) - bot, isSpear ? "#a86c3b" : "#7d4029");
    if (!isSpear) {
      outPoly(g, "#f2bc52", "#26140a", [[left - 6, bot - 2],[left + w + 6, bot - 2],[left + w + 5, bot + 5],[left - 5, bot + 5]], 2);
    }
    outPoly(g, edge, "#12101a", [[32, top - 4],[left + w, top + 6],[left + w, bot],[left, bot],[left, top + 6]], 2.4);
    poly(g, metal, [[32, top],[left + w - 2.5, top + 7],[left + w - 2.5, bot - 1],[left + 2.5, bot - 1],[left + 2.5, top + 7]]);
    rect(g, 29, isSpear ? 56 : 52, 6, 4, "#ffd470");
    g.restore();
  }

  // --- Authentic Multi-Tile Weapon Attack Swipes (Whip, Flail, Spear, Blade/Dagger, Golden Lute, Fists) ---
  function drawWeaponSwing(ctx, swing, left, top, cell, progress, isStatic = false) {
    const p = Math.max(0, Math.min(1, progress));
    const fade = isStatic ? 0.92 : (p < 0.55 ? 1 : Math.max(0, 1 - (p - 0.55) / 0.45));
    if (fade <= 0.01) return;

    const cx = x => left + (x + 0.5) * cell;
    const cy = y => top + (y + 0.5) * cell;
    const ox = cx(swing.from.x), oy = cy(swing.from.y);
    const kind = swing.weapon || "basic";
    const targets = swing.targets || [];
    if (!targets.length) return;

    const mainT = targets[0];
    let dx = swing.dx, dy = swing.dy;
    if (!dx && !dy) {
      dx = Math.sign(mainT.x - swing.from.x);
      dy = Math.sign(mainT.y - swing.from.y);
    }
    const baseAng = Math.atan2(dy || (mainT.y - swing.from.y), dx || (mainT.x - swing.from.x));

    const drawImpact = (tx, ty, col, blocked, scale = 1) => {
      const ix = cx(tx), iy = cy(ty);
      const r = cell * (0.18 + p * 0.28) * scale;
      ctx.save();
      ctx.globalAlpha *= fade;
      // Expanding hit ring
      ctx.strokeStyle = blocked ? "#9eeeff" : col;
      ctx.lineWidth = Math.max(2, cell * 0.075 * (1 - p * 0.45));
      ctx.beginPath(); ctx.arc(ix, iy, r, 0, Math.PI * 2); ctx.stroke();
      // Sharp 4-point impact crack/spark star
      const sr = cell * (0.28 - p * 0.10) * scale;
      if (sr > 2) {
        ctx.fillStyle = blocked ? "#d8fbff" : "#fffbe0";
        ctx.beginPath();
        ctx.moveTo(ix, iy - sr); ctx.lineTo(ix + sr * 0.28, iy - sr * 0.28);
        ctx.lineTo(ix + sr, iy); ctx.lineTo(ix + sr * 0.28, iy + sr * 0.28);
        ctx.lineTo(ix, iy + sr); ctx.lineTo(ix - sr * 0.28, iy + sr * 0.28);
        ctx.lineTo(ix - sr, iy); ctx.lineTo(ix - sr * 0.28, iy - sr * 0.28);
        ctx.closePath(); ctx.fill();
      }
      if (blocked) {
        // Metallic clang sparks on shield / boss armor
        ctx.strokeStyle = "#ffe680"; ctx.lineWidth = Math.max(1.8, cell * 0.055);
        for (let k = 0; k < 4; k++) {
          const a = k * Math.PI * 0.5 + Math.PI * 0.25 + p * 0.5;
          ctx.beginPath();
          ctx.moveTo(ix + Math.cos(a) * r * 0.65, iy + Math.sin(a) * r * 0.65);
          ctx.lineTo(ix + Math.cos(a) * r * 1.25, iy + Math.sin(a) * r * 1.25);
          ctx.stroke();
        }
      }
      ctx.restore();
    };

    ctx.save();
    ctx.globalAlpha = fade;
    ctx.lineCap = "round";
    ctx.lineJoin = "round";

    if (kind === "whip") {
      // 1) Wide sweeping golden wind-trail across the whip's 5-tile front strip!
      const lx = -dy, ly = dx; // perpendicular axis
      const sideMin = Math.min(-1.2, ...targets.map(t => (t.x - swing.from.x) * lx + (t.y - swing.from.y) * ly));
      const sideMax = Math.max(1.2, ...targets.map(t => (t.x - swing.from.x) * lx + (t.y - swing.from.y) * ly));
      const sx1 = ox + (dx * 0.92 + lx * sideMin * 0.85) * cell;
      const sy1 = oy + (dy * 0.92 + ly * sideMin * 0.85) * cell;
      const sx2 = ox + (dx * 0.92 + lx * sideMax * 0.85) * cell;
      const sy2 = oy + (dy * 0.92 + ly * sideMax * 0.85) * cell;
      const midX = ox + dx * 1.28 * cell, midY = oy + dy * 1.28 * cell;
      ctx.save();
      ctx.globalAlpha = fade * 0.34;
      ctx.strokeStyle = "#ffcb6b";
      ctx.lineWidth = Math.max(5, cell * 0.22 * (1 - p * 0.45));
      ctx.beginPath(); ctx.moveTo(sx1, sy1); ctx.quadraticCurveTo(midX, midY, sx2, sy2); ctx.stroke();
      ctx.restore();

      // 2) Dynamic cracking S-wave leather whip lashing straight from wielder's hand to each hit target!
      const reach = isStatic ? 1 : Math.min(1, p / 0.30);
      for (const t of targets) {
        const tx = cx(t.x), ty = cy(t.y);
        const vx = tx - ox, vy = ty - oy;
        const dist = Math.hypot(vx, vy) || 1;
        const nx = -vy / dist, ny = vx / dist;
        const sideSign = ((t.x - swing.from.x) * lx + (t.y - swing.from.y) * ly) >= 0 ? 1 : -1;
        const amp = cell * 0.26 * (1 - p * 0.45);
        const segs = 18;
        const pts = [];
        for (let i = 0; i <= segs; i++) {
          const u = (i / segs) * reach;
          const env = Math.sin(u * Math.PI);
          const wave = Math.sin(u * Math.PI * 2.4 - p * 7.5) * amp * env + Math.sin(u * Math.PI) * cell * 0.16 * sideSign;
          pts.push([ox + vx * u + nx * wave, oy + vy * u + ny * wave]);
        }
        const trace = () => {
          ctx.beginPath();
          pts.forEach(([x, y], i) => i ? ctx.lineTo(x, y) : ctx.moveTo(x, y));
          ctx.stroke();
        };
        // Dark outline -> caramel leather -> blazing golden highlight
        ctx.strokeStyle = "#1d0c07"; ctx.lineWidth = Math.max(5.5, cell * 0.18); trace();
        ctx.strokeStyle = "#d98236"; ctx.lineWidth = Math.max(3.4, cell * 0.11); trace();
        ctx.strokeStyle = "#fff1a8"; ctx.lineWidth = Math.max(1.5, cell * 0.048); trace();

        // Whip crack tip flash right on the target!
        if (reach >= 0.85) {
          const tip = pts[pts.length - 1];
          ctx.strokeStyle = "#ffffff"; ctx.lineWidth = Math.max(1.8, cell * 0.055);
          ctx.beginPath(); ctx.moveTo(tip[0] - nx * cell * 0.14, tip[1] - ny * cell * 0.14);
          ctx.lineTo(tip[0] + nx * cell * 0.14, tip[1] + ny * cell * 0.14); ctx.stroke();
          drawImpact(t.x, t.y, "#ffd866", t.blocked, 1.05);
        }
      }
    } else if (kind === "flail") {
      // Sweeping 180-degree steel morningstar crescent arc + taut iron chain + spiked ball!
      const rad = cell * 1.12;
      const span = Math.PI * 1.06;
      const startA = baseAng - span * 0.5;
      const endA = baseAng + span * 0.5;
      const curA = isStatic
        ? Math.atan2(cy(mainT.y) - oy, cx(mainT.x) - ox)
        : (startA + span * Math.min(1, p / 0.62));
      const trailStart = isStatic ? startA : Math.max(startA, curA - span * 0.72);

      // Thick crescent motion-blur smear (echoing Crypt's iconic swipe_flail.png!)
      ctx.save();
      ctx.globalAlpha = fade * 0.44;
      ctx.strokeStyle = "#7cc4ff";
      ctx.lineWidth = Math.max(7, cell * 0.34 * (1 - p * 0.4));
      ctx.beginPath(); ctx.arc(ox, oy, rad * 0.94, trailStart, isStatic ? endA : curA); ctx.stroke();
      ctx.globalAlpha = fade * 0.78;
      ctx.strokeStyle = "#f0f7ff";
      ctx.lineWidth = Math.max(3, cell * 0.12 * (1 - p * 0.35));
      ctx.beginPath(); ctx.arc(ox, oy, rad * 1.02, trailStart, isStatic ? endA : curA); ctx.stroke();
      ctx.restore();

      // Target ball position: whip right through hit tile or swinging arc tip
      const bx = isStatic ? cx(mainT.x) : (ox + Math.cos(curA) * rad);
      const by = isStatic ? cy(mainT.y) : (oy + Math.sin(curA) * rad);

      // Segmented steel chain from wielder to morningstar head
      ctx.strokeStyle = "#141824"; ctx.lineWidth = Math.max(5.5, cell * 0.15);
      ctx.beginPath(); ctx.moveTo(ox, oy); ctx.lineTo(bx, by); ctx.stroke();
      ctx.strokeStyle = "#dce6f5"; ctx.lineWidth = Math.max(2.6, cell * 0.075);
      ctx.setLineDash([Math.max(4, cell * 0.12), Math.max(3, cell * 0.08)]);
      ctx.beginPath(); ctx.moveTo(ox, oy); ctx.lineTo(bx, by); ctx.stroke();
      ctx.setLineDash([]);

      // Spiked steel morningstar head
      const br = Math.max(5, cell * 0.19);
      ctx.fillStyle = "#9fb3cc"; ctx.strokeStyle = "#121520"; ctx.lineWidth = Math.max(2, cell * 0.06);
      ctx.beginPath();
      for (let i = 0; i < 8; i++) {
        const a = (i * Math.PI) / 4 + p * 6;
        const rr = (i & 1) ? br * 1.38 : br * 0.88;
        const px = bx + Math.cos(a) * rr, py = by + Math.sin(a) * rr;
        if (i === 0) ctx.moveTo(px, py); else ctx.lineTo(px, py);
      }
      ctx.closePath(); ctx.fill(); ctx.stroke();
      ctx.fillStyle = "#f2f8ff";
      ctx.beginPath(); ctx.arc(bx - br * 0.22, by - br * 0.22, br * 0.36, 0, Math.PI * 2); ctx.fill();

      for (const t of targets) drawImpact(t.x, t.y, "#9be0ff", t.blocked, 1.0);
    } else if (kind === "spear" || kind === "longsword" || kind === "rapier") {
      // High-speed piercing lance thrust spanning 1 or 2 full tiles!
      const maxDist = Math.max(cell * 1.05, ...targets.map(t => Math.hypot(cx(t.x) - ox, cy(t.y) - oy)));
      const ext = isStatic ? 1.0 : (p < 0.34 ? (p / 0.34) * 1.08 : Math.max(0.25, 1.08 - (p - 0.34) * 0.95));
      const ang = Math.atan2(cy(mainT.y) - oy, cx(mainT.x) - ox);
      const len = maxDist * ext;
      const ux = Math.cos(ang), uy = Math.sin(ang);
      const nx = -uy, ny = ux;
      const tipX = ox + ux * (len + cell * 0.16), tipY = oy + uy * (len + cell * 0.16);
      const shaftStart = cell * 0.15;

      // Luminous piercing energy cone
      ctx.save();
      ctx.globalAlpha = fade * 0.45;
      ctx.fillStyle = kind === "rapier" ? "#ffe37a" : "#6eeeff";
      ctx.beginPath();
      ctx.moveTo(ox + ux * shaftStart + nx * cell * 0.08, oy + uy * shaftStart + ny * cell * 0.08);
      ctx.lineTo(tipX + ux * cell * 0.14, tipY + uy * cell * 0.14);
      ctx.lineTo(ox + ux * shaftStart - nx * cell * 0.08, oy + uy * shaftStart - ny * cell * 0.08);
      ctx.closePath(); ctx.fill();
      ctx.restore();

      // Wooden shaft + gleaming spearhead
      const headBase = Math.max(shaftStart, len - cell * 0.34);
      ctx.strokeStyle = "#1b0e0a"; ctx.lineWidth = Math.max(5.5, cell * 0.15);
      ctx.beginPath(); ctx.moveTo(ox + ux * shaftStart, oy + uy * shaftStart); ctx.lineTo(ox + ux * headBase, oy + uy * headBase); ctx.stroke();
      ctx.strokeStyle = "#b87a42"; ctx.lineWidth = Math.max(3, cell * 0.085);
      ctx.beginPath(); ctx.moveTo(ox + ux * shaftStart, oy + uy * shaftStart); ctx.lineTo(ox + ux * headBase, oy + uy * headBase); ctx.stroke();

      // Razor diamond spear blade
      const hw = cell * 0.17;
      const bx0 = ox + ux * headBase, by0 = oy + uy * headBase;
      const bx1 = ox + ux * (headBase + cell * 0.14), by1 = oy + uy * (headBase + cell * 0.14);
      ctx.fillStyle = "#e6fcff"; ctx.strokeStyle = "#13293d"; ctx.lineWidth = Math.max(2, cell * 0.055);
      ctx.beginPath();
      ctx.moveTo(tipX, tipY);
      ctx.lineTo(bx1 + nx * hw, by1 + ny * hw);
      ctx.lineTo(bx0, by0);
      ctx.lineTo(bx1 - nx * hw, by1 - ny * hw);
      ctx.closePath(); ctx.fill(); ctx.stroke();

      // Speed streak lines
      ctx.strokeStyle = "#ffffff"; ctx.lineWidth = Math.max(1.6, cell * 0.045);
      ctx.beginPath(); ctx.moveTo(ox + ux * (len * 0.25), oy + uy * (len * 0.25)); ctx.lineTo(tipX, tipY); ctx.stroke();

      for (const t of targets) drawImpact(t.x, t.y, "#7ef4ff", t.blocked, 1.0);
    } else if (kind === "golden_lute") {
      // Iconic Golden Lute harmonic shockwaves + pixel eighth-notes (echoing swipe_harp.png!)
      const srcX = cx(swing.to.x), srcY = cy(swing.to.y);
      ctx.save();
      ctx.globalAlpha = fade * 0.55;
      ctx.strokeStyle = "#ffe066";
      ctx.lineWidth = Math.max(2.2, cell * 0.07);
      ctx.beginPath(); ctx.arc(srcX, srcY, cell * (0.28 + p * 0.36), 0, Math.PI * 2); ctx.stroke();
      ctx.restore();

      for (const t of targets) {
        const tx = cx(t.x), ty = cy(t.y);
        const vx = tx - srcX, vy = ty - srcY;
        const dist = Math.hypot(vx, vy) || 1;
        const nx = -vy / dist, ny = vx / dist;
        // Vibrating golden lute string wave linking wielder to target
        ctx.strokeStyle = "#ffd859";
        ctx.lineWidth = Math.max(2.6, cell * 0.085 * (1 - p * 0.3));
        ctx.beginPath();
        for (let i = 0; i <= 14; i++) {
          const u = i / 14;
          const w = Math.sin(u * Math.PI * 3 - p * 10) * cell * 0.10 * Math.sin(u * Math.PI);
          const px = srcX + vx * u + nx * w, py = srcY + vy * u + ny * w;
          if (i === 0) ctx.moveTo(px, py); else ctx.lineTo(px, py);
        }
        ctx.stroke();

        // Concentric harmonic burst ring + glowing ♪ music note!
        const r = cell * (0.22 + p * 0.28);
        ctx.strokeStyle = "#fff4ad"; ctx.lineWidth = Math.max(2.6, cell * 0.085);
        ctx.beginPath(); ctx.arc(tx, ty, r, 0, Math.PI * 2); ctx.stroke();
        ctx.strokeStyle = "#ffae2b"; ctx.lineWidth = Math.max(1.8, cell * 0.055);
        ctx.beginPath(); ctx.arc(tx, ty, r * 0.66, 0, Math.PI * 2); ctx.stroke();

        ctx.fillStyle = "#fff9cc";
        ctx.strokeStyle = "#3b1c06"; ctx.lineWidth = Math.max(2.4, cell * 0.07);
        ctx.font = `900 ${Math.max(14, Math.round(cell * 0.48))}px sans-serif`;
        ctx.textAlign = "center"; ctx.textBaseline = "middle";
        const nyOff = -p * cell * 0.16;
        ctx.strokeText("♪", tx, ty + nyOff);
        ctx.fillText("♪", tx, ty + nyOff);
      }
    } else {
      // Razor crescent blade/dagger/broadsword/fists slash right between wielder and target!
      const isTitanium = kind === "blade" || kind === "broadsword";
      const isFists = kind === "fists";
      const edgeCol = isTitanium ? "#42f0ff" : isFists ? "#ffbe59" : "#ffe28a";
      const coreCol = isTitanium ? "#ebffff" : "#ffffff";
      const ang = Math.atan2(cy(mainT.y) - oy, cx(mainT.x) - ox);
      const sx = ox + Math.cos(ang) * cell * 0.42;
      const sy = oy + Math.sin(ang) * cell * 0.42;
      const arcR = cell * (kind === "broadsword" ? 1.05 : isTitanium ? 0.66 : 0.56);
      const sweep = isStatic ? 1.0 : Math.min(1, p / 0.45);
      const a0 = ang - 1.18, a1 = a0 + 2.36 * sweep;

      // Sculpted crescent swipe body (outer glow + sharp white inner edge)
      ctx.strokeStyle = "#121826"; ctx.lineWidth = Math.max(7, cell * (isTitanium ? 0.27 : 0.22) * (1 - p * 0.35));
      ctx.beginPath(); ctx.arc(sx, sy, arcR, a0, a1); ctx.stroke();
      ctx.strokeStyle = edgeCol; ctx.lineWidth = Math.max(4.5, cell * (isTitanium ? 0.19 : 0.15) * (1 - p * 0.38));
      ctx.beginPath(); ctx.arc(sx, sy, arcR, a0, a1); ctx.stroke();
      ctx.strokeStyle = coreCol; ctx.lineWidth = Math.max(2, cell * 0.075 * (1 - p * 0.35));
      ctx.beginPath(); ctx.arc(sx, sy, arcR * 1.04, a0 + 0.18, Math.max(a0 + 0.2, a1 - 0.06)); ctx.stroke();

      for (const t of targets) drawImpact(t.x, t.y, edgeCol, t.blocked, isTitanium ? 1.05 : 0.85);
    }

    ctx.restore();
  }

  // --- Equipment Slot Icons (64x64, matching Necro viewer's detailed pixel-art icon cards!) ---
  function drawFistsIcon(g) {
    outPoly(g, "#e0b08a", "#261412", [[16,28],[24,20],[44,20],[48,28],[48,44],[40,50],[22,50],[16,42]], 2.6);
    rect(g, 24, 22, 4, 14, "#b8825e"); rect(g, 32, 22, 4, 14, "#b8825e"); rect(g, 40, 23, 4, 13, "#b8825e");
    rect(g, 20, 38, 22, 5, "#f5cfb0");
  }

  function drawArmorIcon(g, kind) {
    if (!kind) {
      outPoly(g, "#232d42", "#0f1522", [[18,14],[26,12],[32,19],[38,12],[46,14],[50,28],[45,52],[19,52],[14,28]], 2.2);
      rect(g, 22, 30, 20, 4, "#4b5a78");
      return;
    }
    if (kind === "heavyplate") {
      // Ornate heavy steel & gold paladin plate armor
      outPoly(g, "#7c8fa8", "#121824", [[8,18],[18,10],[26,10],[32,17],[38,10],[46,10],[56,18],[54,33],[47,35],[46,54],[18,54],[17,35],[10,33]], 2.6);
      poly(g, "#c4d6ed", [[18,14],[26,14],[31,20],[30,48],[20,48],[20,28]]);
      poly(g, "#a6bdd9", [[38,14],[46,14],[44,28],[44,48],[34,48],[33,20]]);
      // Thick gilded pauldrons & chest trim
      outPoly(g, "#e8b94f", "#24140a", [[7,17],[19,12],[21,25],[9,29]], 2);
      outPoly(g, "#e8b94f", "#24140a", [[57,17],[45,12],[43,25],[55,29]], 2);
      rect(g, 29, 20, 6, 30, "#f2c85b");
      rect(g, 19, 34, 26, 5, "#d69e36");
      rect(g, 29, 34, 6, 5, "#fff2a8");
    } else if (kind === "chainmail") {
      // Interlocking steel chainmail hauberk (directly echoing Necro viewer!)
      outPoly(g, "#798c9e", "#141c26", [[8,18],[18,12],[26,12],[28,18],[36,18],[38,12],[46,12],[56,18],[58,34],[48,40],[46,32],[46,56],[18,56],[18,32],[16,40],[6,34]], 2.6);
      rect(g, 20, 12, 6, 6, "#cbd6de"); rect(g, 38, 12, 8, 6, "#cbd6de");
      rect(g, 26, 18, 12, 6, "#243242");
      for (let y = 26; y <= 48; y += 6) {
        for (let x = 20 + ((y - 26) % 4); x < 44; x += 8) {
          rect(g, x, y, 7, 5, "#455a6e");
          rect(g, x, y, 5, 2, "#dfeaf0");
          rect(g, x, y + 2, 2, 3, "#bdcdd9");
        }
      }
      rect(g, 10, 24, 6, 6, "#b8c7d4"); rect(g, 48, 24, 6, 6, "#b8c7d4");
    } else {
      // Classic supple leather armor with brass buckles
      outPoly(g, "#9e5c34", "#2e1914", [[16,14],[26,12],[32,22],[38,12],[48,14],[46,28],[50,52],[44,56],[20,56],[14,52],[18,28]], 2.6);
      poly(g, "#c78d54", [[20,16],[26,16],[30,24],[28,46],[20,48],[22,28]]);
      poly(g, "#bd7646", [[40,16],[44,16],[42,28],[46,48],[36,46],[34,24]]);
      rect(g, 30, 26, 4, 24, "#4f2c22");
      for (const y of [30, 38, 46]) rect(g, 28, y, 8, 2.5, "#f2bf72");
      rect(g, 18, 50, 28, 4, "#663f28");
    }
  }

  function drawFoodIcon(g, kind, count = 1) {
    if (!kind) {
      outPoly(g, "#232d42", "#0f1522", [[12,22],[52,22],[52,46],[44,54],[20,54],[12,46]], 2.2);
      rect(g, 22, 36, 20, 4, "#596a85");
      return;
    }
    if (kind === "apple") {
      outPoly(g, "#db3b3b", "#380d15", [[32,20],[22,16],[12,20],[8,30],[12,44],[20,54],[28,54],[32,50],[38,54],[46,52],[54,40],[56,28],[50,18],[42,16]], 2.8);
      poly(g, "#f05c4a", [[14,22],[24,20],[32,26],[44,20],[52,24],[50,36],[18,38],[12,32]]);
      rect(g, 16, 24, 8, 6, "#ffb285"); rect(g, 16, 30, 4, 8, "#ff8261");
      rect(g, 30, 8, 6, 14, "#75432a");
      outPoly(g, "#7cd45c", "#1b4228", [[34,16],[40,8],[54,6],[48,14],[42,18]], 2);
    } else if (kind === "cheese") {
      outPoly(g, "#e0962b", "#4a280d", [[8,34],[36,14],[56,26],[56,50],[8,50]], 2.8);
      outPoly(g, "#ffda66", "#7d4d22", [[8,34],[36,14],[56,26],[56,34]], 2);
      rect(g, 12, 38, 40, 8, "#f2b93f");
      ellipse(g, 26, 42, 4.5, 4.5, "#a35924", null);
      ellipse(g, 46, 44, 3.5, 3.5, "#b36924", null);
      ellipse(g, 41, 25, 3.5, 2.5, "#cc7f2c", null);
      rect(g, 14, 34, 12, 2.5, "#fff2ad");
    } else {
      // Roasted chicken drumstick!
      outPoly(g, "#f2e3c7", "#2b140b", [[10,40],[18,42],[32,28],[40,36],[26,50],[28,56],[18,58],[16,50],[8,48]], 2.4);
      outPoly(g, "#cc4c36", "#33110b", [[20,26],[26,12],[38,8],[50,12],[56,24],[52,36],[42,44],[30,42]], 2.8);
      rect(g, 32, 14, 14, 8, "#f58854");
      rect(g, 26, 26, 8, 8, "#eb7147");
    }
    if (count > 1) {
      outPoly(g, "#162033", "#ffd866", [[37,39],[61,39],[61,61],[37,61]], 2);
      g.fillStyle = "#fff5c4"; g.font = "900 17px monospace";
      g.textAlign = "center"; g.textBaseline = "middle";
      g.fillText("×" + count, 49, 51);
    }
  }

  function drawUtilityIcon(g, kind, count = 1) {
    if (!kind) {
      outPoly(g, "#232d42", "#0f1522", [[16,16],[48,16],[48,48],[16,48]], 2.2);
      rect(g, 22, 30, 20, 4, "#4b5a78");
      return;
    }
    if (kind === "scroll_fear") {
      outPoly(g, "#f0dfba", "#2e1c14", [[18,12],[46,12],[48,52],[16,52]], 2.6);
      outPoly(g, "#c79a5b", "#2e1c14", [[12,10],[52,10],[52,18],[12,18]], 2.2);
      outPoly(g, "#c79a5b", "#2e1c14", [[12,46],[52,46],[52,54],[12,54]], 2.2);
      // Glowing purple fear rune seal
      rect(g, 22, 24, 20, 4, "#9d46e8");
      rect(g, 26, 32, 12, 4, "#c97aff");
      ellipse(g, 32, 32, 6, 6, "#b854ff", "#240a38", 2);
    } else if (kind === "backpack") {
      outPoly(g, "#8c5128", "#241109", [[14,20],[22,12],[42,12],[50,20],[52,52],[12,52]], 2.6);
      outPoly(g, "#b8713b", "#241109", [[14,18],[50,18],[48,34],[16,34]], 2.2);
      rect(g, 22, 8, 20, 6, "#693818");
      rect(g, 28, 30, 8, 8, "#ffd45e"); rect(g, 30, 32, 4, 4, "#4a2510");
      rect(g, 18, 38, 28, 10, "#75411f");
    } else if (kind === "heart") {
      outPoly(g, "#e82e46", "#290710", [[32,54],[10,33],[10,20],[18,12],[27,12],[32,19],[37,12],[46,12],[54,20],[54,33]], 2.8);
      poly(g, "#ff7888", [[16,20],[24,16],[27,23],[18,28]]);
      rect(g, 18, 18, 5, 4, "#fff2f4");
    } else if (kind === "bomb") {
      ellipse(g, 30, 38, 16, 15, "#33394d", "#0c0a12", 2.6);
      ellipse(g, 25, 32, 6, 4.5, "#7c8ca8", null);
      rect(g, 26, 18, 8, 7, "#856e5c");
      g.strokeStyle = "#e0b070"; g.lineWidth = 3.5;
      g.beginPath(); g.moveTo(30, 18); g.quadraticCurveTo(40, 10, 48, 14); g.stroke();
      star4(g, 49, 14, 8, "#ffd859");
      if (count > 1) {
        outPoly(g, "#162033", "#ffd866", [[37,39],[61,39],[61,61],[37,61]], 2);
        g.fillStyle = "#fff5c4"; g.font = "900 17px monospace";
        g.textAlign = "center"; g.textBaseline = "middle";
        g.fillText("×" + count, 49, 51);
      }
    }
  }

  // --- Players: High-Res Atlas Contestants + Detailed Partner Dorian ---
  function drawAtlasHero(g, skin) {
    const sp = atlas?.sprites?.[skin];
    if (!heroImg.complete || !heroImg.naturalWidth || !sp?.map) return false;
    const [sx, sy, sw, sh] = sp.map;
    const scale = Math.min(58 / sh, 60 / sw);
    const dw = sw * scale, dh = sh * scale;
    let cached = heroCache.get(skin);
    if (!cached) {
      cached = document.createElement("canvas");
      cached.width = Math.max(1, Math.round(dw * 2));
      cached.height = Math.max(1, Math.round(dh * 2));
      const cg = cached.getContext("2d");
      cg.imageSmoothingEnabled = true; cg.imageSmoothingQuality = "high";
      cg.drawImage(heroImg, sx, sy, sw, sh, 0, 0, cached.width, cached.height);
      heroCache.set(skin, cached);
    }
    g.imageSmoothingEnabled = true; g.imageSmoothingQuality = "high";
    g.drawImage(cached, (64 - dw) / 2, 60 - dh, dw, dh);
    g.imageSmoothingEnabled = false;
    return true;
  }

  function drawDorianBody(g, beat) {
    // Detailed 16-bit armored blue knight Dorian (matching protagonist art fidelity!)
    const stepOff = (beat & 1) ? 1.5 : 0;
    // Flowing sapphire knight cape
    outPoly(g, "#1d4f8c", "#0c0a16", [[17,28],[46,28],[51,52+stepOff],[14,52-stepOff]], 2.5);
    poly(g, "#3275c2", [[20,30],[42,30],[45,49],[18,49]]);
    // Armored greaves & jumping boots (Dorian's iconic Boots of Leaping!)
    outPoly(g, "#4c5f7d", "#0e0c18", [[20,46],[29,46],[29,57-stepOff],[19,57-stepOff]], 2.2);
    outPoly(g, "#4c5f7d", "#0e0c18", [[35,46],[44,46],[45,57+stepOff],[35,57+stepOff]], 2.2);
    rect(g, 19, 54 - stepOff, 11, 5, "#e6b852"); rect(g, 34, 54 + stepOff, 11, 5, "#e6b852");
    // Steel cuirass with gold cross trim
    outPoly(g, "#597ea8", "#0e0c18", [[19,27],[45,27],[43,48],[21,48]], 2.5);
    rect(g, 24, 30, 16, 14, "#85b1de");
    rect(g, 30, 29, 4, 17, "#f5cc66"); rect(g, 22, 36, 20, 4, "#f5cc66");
    // Shoulder pauldrons
    ellipse(g, 18, 32, 6.5, 5.5, "#92bde8", "#0e0c18", 2.2);
    ellipse(g, 46, 32, 6.5, 5.5, "#7da8d4", "#0e0c18", 2.2);
    // Warm bearded knight face & crested azure steel helmet
    outPoly(g, "#edc198", "#140d0e", [[20,14],[44,14],[44,29],[20,29]], 2.2);
    // Beard & determined eyes
    poly(g, "#593d2e", [[21,23],[43,23],[41,30],[23,30]]);
    rect(g, 26, 18, 4, 4, "#15121d"); rect(g, 36, 18, 4, 4, "#15121d");
    rect(g, 27, 18, 2, 2, "#ffffff"); rect(g, 37, 18, 2, 2, "#ffffff");
    // Knight helmet + plume
    outPoly(g, "#4b7cb8", "#0e0c18", [[17,12],[23,5],[41,5],[47,12],[47,20],[41,17],[23,17],[17,20]], 2.5);
    rect(g, 23, 7, 18, 4, "#9fd2ff");
    outPoly(g, "#66e0ff", "#101e33", [[28,5],[32,-2],[37,5]], 2);
  }

  function drawHeldWeapon(g, p, isLead, skin) {
    if (!p.weapon || p.weapon === "fists") return;
    const face = p.last_move || "RIGHT";
    const left = face === "LEFT";
    g.save();
    if (isLead && atlas?.sprites?.[skin]?.grip) {
      const [gx32, gy32] = atlas.sprites[skin].grip;
      const gx = gx32 * 2, gy = gy32 * 2;
      g.translate(left ? 64 - gx : gx, gy);
      if (left) g.scale(-1, 1);
      g.rotate(face === "UP" ? -0.75 : face === "DOWN" ? 1.35 : 0.24);
      g.scale(0.62, 0.62);
      g.translate(-16, -48);
    } else {
      g.translate(left ? 16 : 48, 38);
      if (left) g.scale(-1, 1);
      g.rotate(face === "UP" ? -0.6 : face === "DOWN" ? 1.15 : 0.25);
      g.scale(0.58, 0.58);
      g.translate(-16, -46);
    }
    drawWeapon(g, p.weapon);
    g.restore();
  }

  function drawPlayer(g, p, idx, beat, skin, hideWeapon = false) {
    const isLead = idx === 0;
    const ringCol = isLead ? ACCENT : PARTNER_COL;
    const left = p.last_move === "LEFT";

    // Luminous role ring beneath feet
    g.save();
    const rg = g.createRadialGradient(32, 56, 4, 32, 56, 26);
    rg.addColorStop(0, isLead ? "rgba(255,210,110,0.28)" : "rgba(100,216,255,0.28)");
    rg.addColorStop(1, "rgba(0,0,0,0)");
    g.fillStyle = rg; g.fillRect(4, 38, 56, 26);
    g.strokeStyle = ringCol; g.lineWidth = 3.2;
    g.beginPath(); g.ellipse(32, 56, 22, 6.5, 0, 0, Math.PI * 2); g.stroke();
    g.restore();

    // Invulnerability golden shimmer halo
    if (p.invulnerable) {
      g.save();
      g.strokeStyle = "rgba(255,244,168,0.85)"; g.lineWidth = 2.6;
      g.setLineDash([5, 4]);
      g.beginPath(); g.arc(32, 32, 26, 0, Math.PI * 2); g.stroke();
      g.setLineDash([]);
      g.restore();
    }

    g.save();
    if (left) { g.translate(64, 0); g.scale(-1, 1); }
    if (isLead) {
      if (!drawAtlasHero(g, skin)) drawDorianBody(g, beat);
    } else {
      drawDorianBody(g, beat);
    }
    g.restore();

    if (!hideWeapon) drawHeldWeapon(g, p, isLead, skin);

    // Frozen crystal encasement
    if (p.frozen) drawFrozenBlock(g);

    // Inverted control swirling emblem floating cleanly above helmet plume
    if (p.inverted) {
      g.save();
      outPoly(g, "#3d1659", "#e08aff", [[13,-14],[51,-14],[51,2],[13,2]], 2);
      g.fillStyle = "#8af4ff"; g.font = "900 12px sans-serif";
      g.textAlign = "center"; g.textBaseline = "middle";
      g.fillText("⇄ 反向", 32, -6);
      g.restore();
    }
  }

  function drawFrozenBlock(g) {
    g.save();
    g.fillStyle = "rgba(125,228,255,0.42)";
    g.strokeStyle = "#d9fbff";
    g.lineWidth = 2.6;
    g.beginPath();
    g.moveTo(10, 14); g.lineTo(22, 6); g.lineTo(50, 8); g.lineTo(56, 24);
    g.lineTo(54, 56); g.lineTo(10, 56); g.closePath();
    g.fill(); g.stroke();
    poly(g, "rgba(255,255,255,0.45)", [[16,14],[26,10],[22,30],[14,34]]);
    poly(g, "rgba(255,255,255,0.35)", [[40,14],[49,18],[44,34],[36,30]]);
    g.restore();
  }

  // =========================================================================
  // HIGH-FIDELITY PIXEL ART MONSTERS & BOSSES WITH TELEGRAPH ANIMATIONS (64x64)
  // =========================================================================

  // 1) REFINED BATS (GIANT_BAT & RED_BAT/BAT — smooth arched bat wings, cute-fierce furry silhouette!)
  function drawBat(g, e, beat) {
    const giant = e.kind === "GIANT_BAT" || e.kind === "BROWN_DIREBAT";
    const red = e.kind === "RED_BAT";
    const scale = legendMode ? (giant ? 0.96 : 0.85) : (giant ? 1.56 : 0.96);
    const flapUp = (beat & 1) === 0;
    const bob = flapUp ? -3 : 3;

    const pal = giant
      ? { bone:"#2d1636", wing:"#5e2973", mem:"#9b42b8", hi:"#e8a6ff", body:"#3e1d4d", belly:"#783891", ear:"#f0a3c4", eye:"#ff4d5a", trim:"#ffd866" }
      : red
        ? { bone:"#4f0d16", wing:"#a81b2c", mem:"#e83c48", hi:"#ff9c94", body:"#7d1422", belly:"#c42938", ear:"#ffb5ad", eye:"#ffe96b", trim:"#ffba66" }
        : { bone:"#162b4d", wing:"#2a5fa6", mem:"#4d9bf0", hi:"#a8e0ff", body:"#214982", belly:"#3e7bc9", ear:"#9cd4ff", eye:"#fff4a8", trim:"#7ce8ff" };

    shadow(g, giant ? (legendMode ? 44 : 62) : 32, 57);
    g.save();
    g.translate(32, 46 + bob);
    g.scale(scale, scale);
    g.translate(-32, -46);

    const drawWing = (side) => {
      g.save();
      if (side < 0) { g.translate(64, 0); g.scale(-1, 1); }
      const tipX = flapUp ? 64 : 61;
      const tipY = flapUp ? 8 : 26;
      const elbowX = 48, elbowY = flapUp ? 16 : 24;
      const bot1X = 56, bot1Y = flapUp ? 36 : 49;
      const bot2X = 45, bot2Y = flapUp ? 40 : 51;
      // Outer scalloped membrane with smooth cubic/quadratic curves!
      g.beginPath();
      g.moveTo(39, 30);
      g.quadraticCurveTo(43, elbowY - 3, elbowX, elbowY);
      g.quadraticCurveTo(56, tipY - 4, tipX, tipY);
      g.quadraticCurveTo(60, (tipY + bot1Y) * 0.52, bot1X, bot1Y);
      g.quadraticCurveTo(50, bot1Y - 6, bot2X, bot2Y);
      g.quadraticCurveTo(40, bot2Y - 6, 37, 41);
      g.closePath();
      g.fillStyle = pal.wing; g.fill();
      g.strokeStyle = "#0e0610"; g.lineWidth = 2.6; g.lineJoin = "round"; g.stroke();

      // Inner translucent shaded membrane panels
      g.beginPath();
      g.moveTo(40, 32);
      g.quadraticCurveTo(46, elbowY + 2, elbowX, elbowY + 3);
      g.quadraticCurveTo(55, tipY + 3, tipX - 3, tipY + 5);
      g.quadraticCurveTo(57, bot1Y - 4, bot1X - 2, bot1Y - 3);
      g.quadraticCurveTo(49, bot1Y - 8, bot2X, bot2Y - 3);
      g.closePath();
      g.fillStyle = pal.mem; g.fill();

      // Curved wing bone ridge & finger struts
      g.strokeStyle = pal.bone; g.lineWidth = 2.2; g.lineCap = "round";
      g.beginPath();
      g.moveTo(39, 31); g.quadraticCurveTo(44, elbowY, elbowX, elbowY + 1);
      g.lineTo(tipX - 2, tipY + 2);
      g.moveTo(elbowX, elbowY + 1); g.lineTo(bot1X - 1, bot1Y - 2);
      g.moveTo(elbowX, elbowY + 1); g.lineTo(bot2X, bot2Y - 2);
      g.stroke();

      // Wing thumb hook claw + rim highlight
      g.strokeStyle = giant ? pal.trim : pal.hi; g.lineWidth = 1.6;
      g.beginPath(); g.moveTo(41, 29); g.quadraticCurveTo(45, elbowY - 1, elbowX + 1, elbowY + 1); g.stroke();
      outPoly(g, "#fff0cc", "#140a0c", [[elbowX - 1, elbowY],[elbowX + 3, elbowY - 5],[elbowX + 5, elbowY + 1]], 1.4);
      g.restore();
    };
    drawWing(-1);
    drawWing(1);

    // Pointed furry ears with inner pink earcups
    outPoly(g, pal.body, "#0e0610", [[20,25],[18,11],[28,20]], 2.4);
    outPoly(g, pal.body, "#0e0610", [[44,25],[46,11],[36,20]], 2.4);
    poly(g, pal.ear, [[21,23],[20,15],[26,21]]);
    poly(g, pal.ear, [[43,23],[44,15],[38,21]]);

    // Plump rounded furry bat body & head
    ellipse(g, 32, 36, 12.5, 13.5, pal.body, "#0e0610", 2.8);
    ellipse(g, 32, 39, 8.5, 8, pal.belly, null);
    // Soft fur tuft highlight on forehead
    poly(g, pal.hi, [[27,24],[32,21],[37,24],[32,27]]);
    if (giant) {
      // Ornate golden direbat crest crown!
      outPoly(g, pal.trim, "#1c0e06", [[25,22],[28,15],[32,20],[36,15],[39,22]], 1.8);
    }

    // Expressive fierce glowing bat eyes with specular shine
    outPoly(g, pal.eye, "#14060a", [[22,30],[29,32],[28,37],[23,36]], 1.5);
    outPoly(g, pal.eye, "#14060a", [[42,30],[35,32],[36,37],[41,36]], 1.5);
    rect(g, 24, 31, 2.2, 2.2, "#ffffff"); rect(g, 37, 31, 2.2, 2.2, "#ffffff");

    // Snout, mouth & crisp tiny fangs
    ellipse(g, 32, 38, 3, 2, pal.bone, null);
    outPoly(g, "#26080f", "#0e0610", [[26,41],[38,41],[36,45],[28,45]], 1.3);
    poly(g, "#ffffff", [[27,41],[30,41],[28.5,46]]);
    poly(g, "#ffffff", [[34,41],[37,41],[35.5,46]]);

    // Little tucked bat feet claws
    rect(g, 26, 48, 3, 4, "#f5d7b0"); rect(g, 35, 48, 3, 4, "#f5d7b0");
    g.restore();
  }

  // 2) REFINED DRAGONS (RED / BLUE / GREEN — sculpted horned head, S-neck, ribbed curved bat-wings, breath windup!)
  function drawDragon(g, e, beat, faceLeft) {
    const isRed = e.kind === "RED_DRAGON";
    const isBlue = e.kind === "BLUE_DRAGON";
    const tel = e.telegraph;
    const chargingFire = tel === "DRAGON_BREATH";
    const chargingIce = tel === "ICE_BREATH";
    const charging = chargingFire || chargingIce;
    const td = e.telegraph_data || {};
    const [tdx] = dirXY(td.direction);
    const flip = tdx < 0 ? true : tdx > 0 ? false : faceLeft;
    const scale = legendMode ? 0.96 : 1.72;
    const odd = (beat & 1) === 1;
    const wingLift = charging ? -6 : (odd ? -3.5 : 2.5);

    const pal = isBlue
      ? { deep:"#0e2d59", wing:"#194d8c", mem:"#4ca6f5", body:"#1f64b5", hi:"#70c8ff", head:"#297bd6", jaw:"#15447d", belly:"#d9f6ff", bellyLn:"#5b9ec9", horn:"#eef8ff", eye:"#fff070" }
      : isRed
        ? { deep:"#520b15", wing:"#801424", mem:"#e03a34", body:"#ad1c26", hi:"#f25a44", head:"#cc252d", jaw:"#7d121d", belly:"#ffd278", bellyLn:"#b85923", horn:"#ffefc2", eye:"#fff270" }
        : { deep:"#10381e", wing:"#18592f", mem:"#54c45c", body:"#257a3c", hi:"#6bd668", head:"#329c49", jaw:"#1c5e2d", belly:"#e6f299", bellyLn:"#769939", horn:"#fff1ba", eye:"#ffeb66" };

    shadow(g, legendMode ? 48 : 74, 59);
    g.save();
    g.translate(32, 58);
    g.scale(scale, scale);
    g.translate(-32, -58);

    // Charging elemental aura around dragon mouth
    if (charging) {
      const ax = flip ? 4 : 60, ay = 26;
      const aura = g.createRadialGradient(ax, ay, 4, ax, ay, 30);
      if (chargingFire) {
        aura.addColorStop(0, odd ? "rgba(255,235,105,0.78)" : "rgba(255,155,48,0.65)");
        aura.addColorStop(0.55, "rgba(255,62,22,0.34)");
        aura.addColorStop(1, "rgba(255,40,10,0)");
      } else {
        aura.addColorStop(0, odd ? "rgba(215,252,255,0.80)" : "rgba(110,218,255,0.68)");
        aura.addColorStop(0.55, "rgba(45,148,255,0.32)");
        aura.addColorStop(1, "rgba(30,110,255,0)");
      }
      g.fillStyle = aura; g.fillRect(-16, -8, 96, 76);
    }

    if (flip) { g.translate(64, 0); g.scale(-1, 1); }

    // Sweeping spiked dragon tail with barbed spade tip
    g.beginPath();
    g.moveTo(20, 44);
    g.quadraticCurveTo(8, 49, 2, 42);
    g.quadraticCurveTo(-5, 45, -2, 54);
    g.quadraticCurveTo(9, 55, 22, 50);
    g.closePath();
    g.fillStyle = pal.deep; g.fill();
    g.strokeStyle = "#100609"; g.lineWidth = 2.4; g.stroke();
    outPoly(g, pal.hi, "#100609", [[-6,46],[1,41],[3,49],[-2,54]], 1.8);

    // Far background wing for depth
    g.beginPath();
    g.moveTo(28, 30);
    g.quadraticCurveTo(32, 10 + wingLift, 44, 3 + wingLift);
    g.quadraticCurveTo(52, 12 + wingLift, 48, 22 + wingLift);
    g.quadraticCurveTo(40, 22 + wingLift, 36, 30);
    g.closePath();
    g.fillStyle = pal.deep; g.fill();
    g.strokeStyle = "#100609"; g.lineWidth = 2.2; g.stroke();

    // Sculpted arched foreground dragon wing with curved ribbed struts!
    g.beginPath();
    g.moveTo(22, 36);
    g.quadraticCurveTo(8, 25 + wingLift, 1, 9 + wingLift);
    g.quadraticCurveTo(10, 6 + wingLift, 17, 11 + wingLift);
    g.quadraticCurveTo(21, -2 + wingLift, 29, 3 + wingLift);
    g.quadraticCurveTo(36, 12 + wingLift, 36, 28);
    g.quadraticCurveTo(29, 28 + wingLift * 0.5, 25, 36);
    g.closePath();
    g.fillStyle = pal.wing; g.fill();
    g.strokeStyle = "#100609"; g.lineWidth = 2.6; g.lineJoin = "round"; g.stroke();

    // Inner wing membrane lobes & bone spines
    poly(g, pal.mem, [
      [21,33],[9,22+wingLift],[5,12+wingLift],[15,14+wingLift],
      [23,4+wingLift],[30,10+wingLift],[33,25],[26,28]
    ]);
    g.strokeStyle = "#1c090e"; g.lineWidth = 2.1; g.lineCap = "round";
    g.beginPath();
    g.moveTo(22, 34); g.lineTo(14, 13 + wingLift);
    g.moveTo(24, 32); g.lineTo(24, 5 + wingLift);
    g.moveTo(27, 30); g.lineTo(32, 13 + wingLift);
    g.stroke();
    outPoly(g, pal.horn, "#140908", [[1,9+wingLift],[-2,4+wingLift],[5,7+wingLift]], 1.4);

    // Muscular S-curved dragon torso & neck
    g.beginPath();
    g.moveTo(16, 48);
    g.quadraticCurveTo(13, 35, 22, 26);
    g.quadraticCurveTo(28, 18, 37, 19);
    g.quadraticCurveTo(44, 26, 45, 42);
    g.quadraticCurveTo(42, 54, 22, 53);
    g.closePath();
    g.fillStyle = pal.body; g.fill();
    g.strokeStyle = "#100609"; g.lineWidth = 2.8; g.stroke();

    // Dorsal neck & back spikes
    outPoly(g, pal.horn, "#180b08", [[24,23],[20,17],[28,19]], 1.6);
    outPoly(g, pal.horn, "#180b08", [[18,30],[13,26],[21,26]], 1.6);
    outPoly(g, pal.horn, "#180b08", [[15,38],[10,36],[17,34]], 1.6);

    // Highlighted shoulder scales, subtle scale facets & segmented chest/belly plates
    poly(g, pal.hi, [[19,39],[23,29],[32,27],[34,39],[26,45]]);
    rect(g, 21, 33, 4, 3, pal.deep); rect(g, 26, 36, 4, 3, pal.deep); rect(g, 20, 41, 4, 3, pal.deep);
    poly(g, chargingFire ? "#ffe882" : chargingIce ? "#e0fbff" : pal.belly, [
      [31,30],[41,31],[43,46],[34,51],[29,44]
    ]);
    const bLine = chargingFire ? "#ff7722" : chargingIce ? "#59bfff" : pal.bellyLn;
    for (const by of [35, 40, 45]) rect(g, 31, by, 10.5, 2, bLine);

    // Sculpted muscular clawed hind & front dragon legs (curved haunch + spread talons!)
    outPoly(g, pal.deep, "#100609", [[14,45],[26,45],[27,53],[24,57],[12,57],[15,51]], 2.4);
    outPoly(g, pal.body, "#100609", [[33,45],[44,45],[47,53],[46,57],[33,57],[34,51]], 2.4);
    poly(g, pal.hi, [[35,47],[42,47],[44,53],[36,53]]);
    for (const cx of [11, 16, 22, 33, 39, 45]) poly(g, "#fff6d8", [[cx,56],[cx+3.5,56],[cx+2.5,60]]);

    // Sculpted fierce dragon head (Roaring open-jaw breath pose vs proud closed-jaw pose)
    if (charging) {
      const throat = chargingFire ? "#ff4e14" : "#38b6ff";
      const core   = chargingFire ? "#ffe866" : "#d9fbff";
      poly(g, throat, [[38,19],[60,17],[60,35],[38,34]]);
      poly(g, core, [[41,22],[56,22],[56,31],[41,31]]);
      // Tilted upper snout + brow ridge
      outPoly(g, pal.head, "#100609", [[28,11],[39,6],[54,8],[63,16],[61,23],[44,21],[32,23]], 2.6);
      poly(g, pal.hi, [[36,8],[51,10],[58,15],[44,16]]);
      // Hinged-open lower jaw
      outPoly(g, pal.jaw, "#100609", [[36,30],[61,34],[59,41],[37,38]], 2.4);
      // Curved ivory dragon horns
      outPoly(g, pal.horn, "#1e0d08", [[32,10],[21,-2],[33,4],[38,8]], 2);
      outPoly(g, pal.horn, "#1e0d08", [[40,8],[38,-2],[48,4],[47,10]], 2);
      // Glowing fierce eye + fangs
      rect(g, 42, 12, 8, 5, pal.eye); rect(g, 46, 12, 3.5, 5, isBlue ? "#0c2b66" : "#9c0d14");
      for (const fx of [50, 57]) {
        poly(g, "#fffaf0", [[fx,21],[fx+3.5,21],[fx+1.8,26]]);
        poly(g, "#fffaf0", [[fx,34],[fx+3.5,34],[fx+1.8,29]]);
      }
      // Elemental orb charging right inside/ahead of jaws!
      const r = odd ? 9.5 : 7.5;
      if (chargingFire) {
        ellipse(g, 62, 27, r, r, "rgba(255,65,18,0.92)", null);
        ellipse(g, 62, 27, r * 0.68, r * 0.68, "#ffb92e", null);
        ellipse(g, 62, 27, r * 0.36, r * 0.36, "#fffee6", null);
        star4(g, 64, 15, 5, "#ffe46e");
      } else {
        ellipse(g, 62, 27, r, r, "rgba(68,184,255,0.88)", "#e6fcff", 1.8);
        star4(g, 62, 27, r * 1.1, "#ffffff");
        star4(g, 64, 15, 5, "#b3f3ff");
      }
    } else {
      outPoly(g, pal.head, "#100609", [[29,14],[40,10],[54,12],[62,20],[60,29],[44,31],[32,28]], 2.6);
      poly(g, pal.hi, [[38,12],[52,14],[58,20],[44,20]]);
      outPoly(g, pal.jaw, "#100609", [[42,26],[61,28],[59,35],[42,33]], 2.2);
      outPoly(g, pal.horn, "#1e0d08", [[32,12],[21,1],[35,6],[39,12]], 2);
      outPoly(g, pal.horn, "#1e0d08", [[41,11],[40,1],[50,6],[49,12]], 2);
      // Fierce brow, eye, nostril & fangs
      rect(g, 42, 16, 10, 2, "#140608");
      rect(g, 44, 18, 7, 5, pal.eye); rect(g, 47, 18, 3.5, 5, "#1a070d");
      rect(g, 56, 21, 3.5, 2, "#140608");
      poly(g, "#fffaf0", [[49,31],[53,31],[51,36]]);
      poly(g, "#fffaf0", [[55,31],[59,31],[57,36]]);
    }
    g.restore();
  }

  // 3) BOSS 1: BELL WARDEN (DEAD RINGER) — 1.8x Dark-Gold Armored Knight with 4 Distinct Windup Animations!
  function drawBellWarden(g, e, beat, phase, faceLeft) {
    const tel = e.telegraph || "";
    const raised = tel === "MALLET_RAISED";
    const chargeWind = tel === "RINGER_CHARGE";
    const charging = tel === "RINGER_CHARGING";
    const stunned = tel === "RINGER_STUNNED";
    const finale = phase === 2;
    const td = e.telegraph_data || {};
    const [tdx] = dirXY(td.direction);
    const flip = tdx < 0 ? true : tdx > 0 ? false : faceLeft;
    const scale = legendMode ? 0.98 : 1.76;
    const odd = (beat & 1) === 1;

    shadow(g, legendMode ? 48 : 74, 59);
    g.save();
    g.translate(32, 58);
    g.scale(scale, scale);
    g.translate(-32, -58);

    // Vulnerable stun ring or finale golden battle aura
    if (stunned) {
      const aura = g.createRadialGradient(32, 48, 6, 32, 48, 30);
      aura.addColorStop(0, "rgba(110,255,180,0.45)");
      aura.addColorStop(1, "rgba(70,220,140,0)");
      g.fillStyle = aura; g.fillRect(0, 18, 64, 50);
    } else if (raised || chargeWind || charging) {
      const aura = g.createRadialGradient(32, 30, 5, 32, 30, 34);
      aura.addColorStop(0, raised ? "rgba(255,222,95,0.55)" : "rgba(255,105,52,0.52)");
      aura.addColorStop(1, "rgba(255,80,30,0)");
      g.fillStyle = aura; g.fillRect(-4, -8, 72, 72);
    }

    // Speed lines & hoof dust during charge
    if (chargeWind || charging) {
      const bx = flip ? 50 : -4;
      rect(g, bx, 26 + (odd ? 3 : 0), 18, 3, "#ff9e42");
      rect(g, bx, 36 - (odd ? 3 : 0), 22, 3, "#ffe06b");
      ellipse(g, flip ? 54 : 10, 53, 8, 5, "rgba(245,215,165,0.75)", null);
    }

    g.save();
    if (flip) { g.translate(64, 0); g.scale(-1, 1); }
    const slump = stunned ? 7 : 0;
    const leanX = (chargeWind || charging) ? 4 : 0;
    g.translate(leanX, slump);

    // Billowing royal dark-indigo cape with gold hem
    outPoly(g, finale ? "#4d2359" : "#1f2447", "#0b0812", [
      [10,24],[52,24],[58,52-slump*0.6],[6,52-slump*0.6]
    ], 2.6);
    rect(g, 8, 48 - slump * 0.6, 48, 4, finale ? "#ffd966" : "#c7963c");

    // Heavy armored legs & bronze sabatons
    const stride = stunned ? 0 : (odd ? 2 : -2);
    outPoly(g, "#323b59", "#0c0914", [[18+stride,44],[29+stride,44],[28+stride,57-slump],[17+stride,57-slump]], 2.4);
    outPoly(g, "#323b59", "#0c0914", [[35-stride,44],[46-stride,44],[47-stride,57-slump],[36-stride,57-slump]], 2.4);
    rect(g, 16 + stride, 53 - slump, 13, 5, "#d49b3b");
    rect(g, 35 - stride, 53 - slump, 13, 5, "#d49b3b");

    // Massive ornate dark-steel & gold chestplate with bell crest!
    outPoly(g, "#3b4669", "#0c0914", [[14,22],[50,22],[47,47],[17,47]], 2.8);
    poly(g, "#596894", [[19,25],[45,25],[43,43],[21,43]]);
    // Golden bell emblem forged on breastplate
    outPoly(g, "#f2bc46", "#211208", [[29,28],[35,28],[38,39],[26,39]], 1.6);
    // Cracked armor golden fissure lines when damaged or phase 2
    if (finale || e.hp < e.max_hp) {
      g.strokeStyle = "#ffe880"; g.lineWidth = 2;
      g.beginPath(); g.moveTo(24, 28); g.lineTo(31, 35); g.lineTo(27, 42); g.stroke();
    }

    // Spiked bronze-trimmed pauldrons
    outPoly(g, "#4c5980", "#0c0914", [[6,20],[21,20],[20,33],[8,31]], 2.4);
    outPoly(g, "#4c5980", "#0c0914", [[43,20],[58,20],[56,31],[44,33]], 2.4);
    rect(g, 8, 21, 12, 3, "#f0be4d"); rect(g, 44, 21, 12, 3, "#f0be4d");

    // Horned Great-Helm
    const hy = stunned ? 5 : (chargeWind || charging ? 3 : 0);
    outPoly(g, "#374263", "#0c0914", [[19,6+hy],[45,6+hy],[47,24+hy],[32,28+hy],[17,24+hy]], 2.6);
    poly(g, "#6172a3", [[23,8+hy],[41,8+hy],[41,17+hy],[23,17+hy]]);
    // Sweeping gold-tipped helm horns
    outPoly(g, "#e8c468", "#1a0e08", [[19,13+hy],[9,9+hy],[5,0+hy],[13,4+hy],[20,9+hy]], 2.2);
    outPoly(g, "#e8c468", "#1a0e08", [[45,13+hy],[55,9+hy],[59,0+hy],[51,4+hy],[44,9+hy]], 2.2);
    // Visor slit & blazing eyes
    rect(g, 21, 15 + hy, 22, 5, "#100a14");
    if (stunned) {
      // Dazed flickering eyes
      rect(g, 24, 16 + hy, 5, 3, "#8ce8ff"); rect(g, 35, 16 + hy, 5, 3, "#8ce8ff");
    } else {
      const eyeC = (chargeWind || charging) ? "#ff3b30" : finale ? "#ffe96b" : "#ffba42";
      rect(g, 24, 16 + hy, 6, 3, eyeC); rect(g, 35, 16 + hy, 6, 3, eyeC);
      rect(g, 26, 16 + hy, 2, 2, "#ffffff"); rect(g, 37, 16 + hy, 2, 2, "#ffffff");
    }

    // SIGNATURE GIANT BRONZE BELL-MALLET (changes pose dramatically per telegraph!)
    if (raised) {
      // HOISTED HIGH OVERHEAD! Ready to smash the target bell!
      // Raised gauntleted arms
      outPoly(g, "#596894", "#0c0914", [[12,24],[10,4],[22,0],[24,10],[18,22]], 2.2);
      outPoly(g, "#596894", "#0c0914", [[52,24],[54,4],[42,0],[40,10],[46,22]], 2.2);
      // Giant bronze hammer hoisted overhead
      outPoly(g, "#8c5126", "#170b06", [[16,-2],[48,-2],[48,4],[16,4]], 2.2);
      outPoly(g, "#e6a632", "#1c0e06", [[20,-16],[44,-16],[46,-1],[18,-1]], 2.8);
      rect(g, 22, -14, 20, 4, "#fff2a8");
      rect(g, 22, -6, 20, 3, "#a86918");
      // Resonating golden sonic impact waves around raised mallet!
      g.strokeStyle = "#ffe978"; g.lineWidth = 2.6;
      g.beginPath(); g.arc(32, -8, 17 + (odd ? 4 : 0), Math.PI * 1.08, Math.PI * 1.92); g.stroke();
      star4(g, 13, -10, 6, "#fff7b8"); star4(g, 51, -10, 6, "#fff7b8");
    } else if (chargeWind || charging) {
      // BATTERING-RAM FORWARD THRUST POSE!
      outPoly(g, "#8c5126", "#170b06", [[24,30],[58,28],[58,34],[24,36]], 2.2);
      outPoly(g, "#f2b838", "#1c0e06", [[52,18],[66,18],[68,42],[52,42]], 2.8);
      rect(g, 55, 21, 8, 18, "#fff2a8");
      star4(g, 66, 30, 8, "#ff7b3b");
    } else if (stunned) {
      // Dropped heavy mallet resting limp on floor
      outPoly(g, "#7d4a26", "#170b06", [[46,35],[58,48],[54,52],[42,39]], 2);
      outPoly(g, "#b38029", "#1c0e06", [[52,44],[64,40],[66,53],[54,56]], 2.4);
    } else {
      // Proud combat ready stance holding mallet at right flank
      outPoly(g, "#8c5126", "#170b06", [[48,14],[54,14],[54,50],[48,50]], 2.2);
      outPoly(g, "#e0a22d", "#1c0e06", [[40,8],[62,8],[63,21],[39,21]], 2.6);
      rect(g, 42, 10, 18, 4, "#fff0a0");
    }
    g.restore();

    // Orbiting golden stun stars overhead when RINGER_STUNNED!
    if (stunned) {
      const pts = [[14,6],[32,1],[50,6],[41,12],[23,12]];
      for (let i = 0; i < 3; i++) {
        const [sx, sy] = pts[(i * 2 + (beat % 5)) % pts.length];
        star4(g, sx, sy, 6.5, i === 0 ? "#ffffff" : "#ffe059");
      }
    }
    g.restore();
  }

  // 4) BOSS 2: CONDUCTOR (NECRODANCER) — 1.8x Floating Necromancer with 7 Distinct Spell Windups!
  function drawConductor(g, e, beat, phase, faceLeft) {
    const tel = e.telegraph || "";
    const casting = Boolean(tel);
    const scale = legendMode ? 0.98 : 1.76;
    const odd = (beat & 1) === 1;
    const hover = (odd ? -3 : 2) - (casting ? 3 : 0);

    const SPELL_STYLE = {
      SUMMON:            { c1:"#38e88c", c2:"#b86bff", tag:"召唤" },
      PURPLE_BLAST:      { c1:"#d05eff", c2:"#ff5ec4", tag:"紫爆" },
      ICE:               { c1:"#59dbff", c2:"#e0fbff", tag:"冰扇" },
      REVERSE:           { c1:"#ff5ee0", c2:"#66f0ff", tag:"反转" },
      CROSS_FIRE:        { c1:"#ff7a2e", c2:"#ffe466", tag:"瞄火" },
      CROSS_FIRE_LOCKED: { c1:"#ff3b1f", c2:"#fff078", tag:"十字火" },
      DISSONANCE:        { c1:"#ffd24d", c2:"#c76eff", tag:"不协和" },
    }[tel];

    // Floating arcane floor shadow
    g.save();
    ellipse(g, 32, 59, legendMode ? 20 : 32, legendMode ? 6 : 9,
      casting && SPELL_STYLE ? "rgba(180,90,255,0.34)" : "rgba(40,15,65,0.52)", null);
    g.restore();

    g.save();
    g.translate(32, 57 + hover);
    g.scale(scale, scale);
    g.translate(-32, -57);

    // Radiant spellcasting magic circle & swirling energy behind Conductor!
    if (casting && SPELL_STYLE) {
      const aura = g.createRadialGradient(32, 20, 4, 32, 20, 36);
      aura.addColorStop(0, SPELL_STYLE.c1 + "aa");
      aura.addColorStop(0.55, SPELL_STYLE.c2 + "44");
      aura.addColorStop(1, "rgba(0,0,0,0)");
      g.fillStyle = aura; g.fillRect(-6, -18, 76, 76);

      g.save();
      g.strokeStyle = SPELL_STYLE.c1; g.lineWidth = 2.4;
      g.beginPath(); g.arc(32, 16, 22 + (odd ? 2 : 0), 0, Math.PI * 2); g.stroke();
      g.strokeStyle = SPELL_STYLE.c2; g.lineWidth = 1.6;
      g.setLineDash([6, 4]);
      g.beginPath(); g.arc(32, 16, 28, odd ? 0.4 : 0, Math.PI * 2 + (odd ? 0.4 : 0)); g.stroke();
      g.setLineDash([]);
      g.restore();
    }

    g.save();
    if (faceLeft) { g.translate(64, 0); g.scale(-1, 1); }

    // Billowing high-collar royal necromancer swallowtail cloak
    const flare = casting ? 5 : 0;
    outPoly(g, "#341754", "#0c0614", [
      [15,20],[49,20],[55+flare,52],[43,47],[32,55],[21,47],[9-flare,52]
    ], 2.6);
    poly(g, "#59288c", [[19,23],[45,23],[49+flare*0.6,49],[32,44],[15-flare*0.6,49]]);
    // Dramatic upturned vampire/maestro collar with gold trim
    outPoly(g, "#4c1f7a", "#0c0614", [[14,13],[24,23],[40,23],[50,13],[53,24],[11,24]], 2.2);
    rect(g, 20, 23, 24, 3, "#ffd460");

    // Tuxedo vest & golden rib-buttons
    outPoly(g, "#1d1530", "#0c0614", [[23,24],[41,24],[40,45],[24,45]], 2.2);
    rect(g, 30, 26, 4, 17, "#f0bd48");
    for (const by of [28, 33, 38]) {
      rect(g, 26, by, 3, 2, "#fff0a8"); rect(g, 35, by, 3, 2, "#fff0a8");
    }

    // Arms & Baton — DRAMATICALLY RAISED WHEN CASTING ANY SPELL!
    if (casting) {
      // Both sleeves & bony hands hoisted triumphantly high into the air!
      outPoly(g, "#59288c", "#0c0614", [[22,26],[9,15],[6,-2],[16,-4],[18,12],[25,22]], 2.3);
      outPoly(g, "#59288c", "#0c0614", [[42,26],[55,15],[58,-2],[48,-4],[46,12],[39,22]], 2.3);
      // Skeletal hands raised
      ellipse(g, 11, -5, 4.5, 4, "#f2ebdc", "#120a14", 1.8);
      ellipse(g, 53, -5, 4.5, 4, "#f2ebdc", "#120a14", 1.8);
      // Raised glowing conductor's golden staff + elemental spell orb!
      g.strokeStyle = "#ffe06e"; g.lineWidth = 3.2; g.lineCap = "round";
      g.beginPath(); g.moveTo(53, -4); g.lineTo(57, -21); g.stroke();
      const sc1 = SPELL_STYLE?.c1 || "#ffd866";
      const sc2 = SPELL_STYLE?.c2 || "#ffffff";
      ellipse(g, 57, -22, odd ? 7.5 : 6, odd ? 7.5 : 6, sc1, "#ffffff", 1.8);
      star4(g, 57, -22, 10, sc2);
      star4(g, 11, -12, 8, sc1);
      // Extra spell-specific iconography above crown!
      if (tel === "ICE") {
        star4(g, 32, -16, 11, "#aef5ff");
      } else if (tel === "PURPLE_BLAST") {
        ellipse(g, 32, -14, 9, 9, "#b845ff", "#ffe0ff", 2);
      } else if (tel === "CROSS_FIRE" || tel === "CROSS_FIRE_LOCKED") {
        outPoly(g, "#ff5520", "#ffe970", [[26,-10],[32,-24],[38,-10],[32,-6]], 1.8);
      } else if (tel === "REVERSE") {
        g.strokeStyle = "#7cf6ff"; g.lineWidth = 2.4;
        g.beginPath(); g.arc(32, -14, 8, 0.2, Math.PI * 1.7); g.stroke();
      } else if (tel === "DISSONANCE") {
        g.strokeStyle = "#ffe26b"; g.lineWidth = 2.2;
        g.beginPath(); g.arc(32, -12, 7, 0, Math.PI * 2); g.stroke();
        g.beginPath(); g.arc(32, -12, 13, 0, Math.PI * 2); g.stroke();
      }
    } else {
      // Elegant conducting stance: baton poised at right, spell hand gesturing left
      outPoly(g, "#59288c", "#0c0614", [[21,26],[11,31],[14,38],[24,33]], 2.2);
      outPoly(g, "#59288c", "#0c0614", [[43,26],[54,23],[55,31],[42,33]], 2.2);
      ellipse(g, 11, 35, 3.8, 3.5, "#f2ebdc", "#120a14", 1.6);
      ellipse(g, 54, 27, 3.8, 3.5, "#f2ebdc", "#120a14", 1.6);
      g.strokeStyle = "#ffe06e"; g.lineWidth = 3; g.lineCap = "round";
      g.beginPath(); g.moveTo(54, 27); g.lineTo(63, 12); g.stroke();
      star4(g, 63, 11, 5.5, "#fff29e");
    }

    // Crisp skeletal maestro head + golden spiked crown!
    outPoly(g, "#efe8da", "#120a14", [[22,6],[42,6],[44,19],[39,23],[25,23],[20,19]], 2.4);
    rect(g, 25, 7, 14, 3, "#ffffff");
    // Blazing cyan-violet soul eyes
    const eyeCol = casting && SPELL_STYLE ? SPELL_STYLE.c1 : (phase === 2 ? "#7df7ff" : "#d982ff");
    rect(g, 25, 12, 5, 5, "#15091f"); rect(g, 35, 12, 5, 5, "#15091f");
    rect(g, 26, 13, 3, 3, eyeCol); rect(g, 36, 13, 3, 3, eyeCol);
    // Grinning skull teeth
    rect(g, 26, 20, 12, 3, "#1a0d24");
    for (const tx of [27, 30, 33, 36]) rect(g, tx, 20, 2, 2, "#fffdf5");
    // Golden 3-peak necromancer crown
    outPoly(g, "#f2ba3d", "#1c0e06", [[20,8],[22,-2],[28,4],[32,-4],[36,4],[42,-2],[44,8]], 2.2);
    rect(g, 30, 2, 4, 4, "#e640ff");

    g.restore();
    g.restore();
  }

  // 5) OGRE (1.58x hulking green club giant — raises massive spiked club HIGH overhead on OGRE_SMASH!)
  function drawOgre(g, e, beat, faceLeft) {
    const smashing = e.telegraph === "OGRE_SMASH";
    const [tdx] = dirXY(e.telegraph_data?.direction);
    const flip = tdx < 0 ? true : tdx > 0 ? false : faceLeft;
    const scale = legendMode ? 0.96 : 1.56;
    const odd = (beat & 1) === 1;

    shadow(g, legendMode ? 46 : 68, 59);
    g.save();
    g.translate(32, 58);
    g.scale(scale, scale);
    g.translate(-32, -58);
    if (smashing) {
      const aura = g.createRadialGradient(32, 22, 6, 32, 22, 34);
      aura.addColorStop(0, "rgba(255,112,52,0.52)");
      aura.addColorStop(1, "rgba(255,60,20,0)");
      g.fillStyle = aura; g.fillRect(-4, -14, 72, 72);
    }
    if (flip) { g.translate(64, 0); g.scale(-1, 1); }

    const crouch = smashing ? -2 : (odd ? 1 : 0);
    // Thick legs & fur loincloth
    outPoly(g, "#4c7838", "#10170c", [[16,44],[28,44],[28,57],[15,57]], 2.5);
    outPoly(g, "#4c7838", "#10170c", [[36,44],[48,44],[49,57],[36,57]], 2.5);
    outPoly(g, "#6b4228", "#170c08", [[14,39],[50,39],[47,49],[17,49]], 2.4);
    // Massive barrel torso
    outPoly(g, "#5d9142", "#10170c", [[11,18+crouch],[53,18+crouch],[50,43],[14,43]], 2.8);
    poly(g, "#7fb856", [[17,22+crouch],[45,22+crouch],[43,37],[19,37]]);
    // Leather shoulder strap
    outPoly(g, "#75472a", "#170c08", [[17,19+crouch],[25,19+crouch],[45,41],[37,41]], 1.8);
    // Fierce tusked ogre head
    outPoly(g, "#689e48", "#10170c", [[20,7+crouch],[44,7+crouch],[46,23+crouch],[18,23+crouch]], 2.6);
    rect(g, 24, 9 + crouch, 16, 4, "#92cc64");
    // Angry eyes
    rect(g, 23, 13 + crouch, 6, 4, smashing ? "#ff382e" : "#ffe059");
    rect(g, 35, 13 + crouch, 6, 4, smashing ? "#ff382e" : "#ffe059");
    rect(g, 25, 14 + crouch, 2.5, 2.5, "#1a090c"); rect(g, 37, 14 + crouch, 2.5, 2.5, "#1a090c");
    // Snarling jaw with protruding tusks
    rect(g, 23, 19 + crouch, 18, 4, "#240d10");
    poly(g, "#fff6dc", [[24,22+crouch],[28,22+crouch],[26,16+crouch]]);
    poly(g, "#fff6dc", [[36,22+crouch],[40,22+crouch],[38,16+crouch]]);

    if (smashing) {
      // BOTH ARMS HOISTING MASSIVE SPIKED BOULDER-CLUB HIGH OVERHEAD!
      outPoly(g, "#689e48", "#10170c", [[12,24],[7,4],[19,-4],[22,6],[17,20]], 2.4);
      outPoly(g, "#689e48", "#10170c", [[52,24],[57,4],[45,-4],[42,6],[47,20]], 2.4);
      // Giant overhead war-club with iron spikes
      outPoly(g, "#784928", "#1a0d08", [[10,-12],[54,-16],[56,-2],[12,-1]], 2.8);
      rect(g, 14, -10, 38, 4, "#a86b3d");
      for (const sx of [16, 28, 40, 50]) poly(g, "#d8e2f0", [[sx,-12],[sx+4,-12],[sx+2,-19]]);
      star4(g, 56, -12, 8, "#ff9242");
    } else {
      // Arms & club slung at side
      outPoly(g, "#689e48", "#10170c", [[7,21],[16,21],[15,40],[6,39]], 2.4);
      outPoly(g, "#689e48", "#10170c", [[48,21],[57,21],[58,40],[49,39]], 2.4);
      outPoly(g, "#784928", "#1a0d08", [[52,18],[64,14],[62,48],[51,46]], 2.6);
      rect(g, 54, 21, 5, 22, "#a86b3d");
      for (const sy of [21, 30, 39]) poly(g, "#d8e2f0", [[62,sy],[62,sy+5],[68,sy+2.5]]);
    }
    g.restore();
  }

  // 6) HEAVY & LIGHT MINOTAUR (1.56x — charging head-down pose + stunned dizzy stars!)
  function drawMinotaur(g, e, beat, faceLeft) {
    const heavy = e.kind === "HEAVY_MINOTAUR";
    const charging = Boolean(e.charge_dir);
    const stunned = Boolean(e.stunned);
    const [cdx] = dirXY(e.charge_dir);
    const flip = cdx < 0 ? true : cdx > 0 ? false : faceLeft;
    const scale = legendMode ? 0.96 : (heavy ? 1.58 : 1.48);
    const odd = (beat & 1) === 1;
    const [hide, chest, mane, horn] = heavy
      ? ["#503f4f","#756275","#2a1e2b","#f2e1c4"]
      : ["#9e5b3d","#c77e54","#5e2f1d","#fff0cf"];

    shadow(g, legendMode ? 46 : 68, 59);
    g.save();
    g.translate(32, 58);
    g.scale(scale, scale);
    g.translate(-32, -58);

    if (charging) {
      const bx = flip ? 50 : -4;
      ellipse(g, flip ? 56 : 8, 52, 8, 5, "rgba(245,214,160,0.8)", null);
      rect(g, bx, 23 + (odd ? 3 : 0), 18, 3, "#ff9a38");
      rect(g, bx, 33 - (odd ? 3 : 0), 21, 3, "#ffe06b");
    }

    g.save();
    if (flip) { g.translate(64, 0); g.scale(-1, 1); }
    if (charging) {
      g.translate(4, 4);
      outPoly(g, hide, "#140a08", [[6,22],[52,26],[48,46],[10,46]], 2.8);
      rect(g, 18, 28, 24, 14, chest);
      if (heavy) { rect(g, 8, 22, 15, 9, "#8e97ad"); rect(g, 38, 24, 14, 9, "#8e97ad"); }
      rect(g, 9 + (odd ? 4 : 0), 44, 11, 12, hide); rect(g, 36 - (odd ? 4 : 0), 42, 11, 12, hide);
      rect(g, 7 + (odd ? 4 : 0), 53, 13, 5, "#241612"); rect(g, 36 - (odd ? 4 : 0), 51, 13, 5, "#241612");
      // Lowered bull head + forward ramming horns
      outPoly(g, hide, "#140a08", [[28,18],[58,22],[56,44],[28,40]], 2.6);
      rect(g, 28, 18, 22, 6, mane);
      outPoly(g, horn, "#24140c", [[40,24],[58,20],[70,12],[64,24],[48,30]], 2.4);
      rect(g, 44, 26, 8, 4, "#ff2e2e"); rect(g, 48, 26, 4, 4, "#fff066");
      rect(g, 36, 34, 20, 10, "#d99c77");
      rect(g, 44, 42, 8, 4, "#ffd25e");
      // Snorting steam clouds
      ellipse(g, 62, 36 + (odd ? 2 : -1), 5, 3.5, "rgba(255,244,225,0.85)", null);
    } else {
      const slump = stunned ? 5 : 0;
      g.translate(0, slump);
      outPoly(g, hide, "#140a08", [[9,26],[55,26],[52,48],[12,48]], 2.8);
      rect(g, 20, 30, 24, 15, chest);
      if (heavy) {
        outPoly(g, "#8c96ad", "#140c14", [[7,24],[22,24],[20,35],[8,34]], 2.2);
        outPoly(g, "#8c96ad", "#140c14", [[42,24],[57,24],[56,34],[44,35]], 2.2);
      }
      const st = stunned ? 0 : (odd ? 2 : 0);
      rect(g, 14, 46 + st, 12, 12 - st - slump * 0.6, hide);
      rect(g, 38, 46 + (2 - st), 12, 10 + st - slump * 0.6, hide);
      rect(g, 12, 54 - slump * 0.6, 14, 5, "#241612"); rect(g, 38, 54 - slump * 0.6, 14, 5, "#241612");
      const hd = stunned ? 4 : 0;
      outPoly(g, hide, "#140a08", [[18,10+hd],[50,10+hd],[48,32+hd],[20,32+hd]], 2.6);
      rect(g, 20, 10 + hd, 28, 6, mane);
      outPoly(g, horn, "#24140c", [[20,18+hd],[10,14+hd],[4,2+hd],[12,6+hd],[20,12+hd]], 2.4);
      outPoly(g, horn, "#24140c", [[48,18+hd],[58,14+hd],[64,2+hd],[56,6+hd],[48,12+hd]], 2.4);
      if (stunned) {
        g.strokeStyle = "#ffe875"; g.lineWidth = 2.6;
        for (const ex of [26, 42]) {
          g.beginPath(); g.moveTo(ex - 4, 18 + hd); g.lineTo(ex + 4, 24 + hd);
          g.moveTo(ex + 4, 18 + hd); g.lineTo(ex - 4, 24 + hd); g.stroke();
        }
      } else {
        rect(g, 24, 19, 8, 4, "#ff3b3b"); rect(g, 40, 19, 8, 4, "#ff3b3b");
      }
      rect(g, 24, 26 + hd, 20, 10, "#d99c77");
      rect(g, 28, 28 + hd, 4, 4, "#3d1d14"); rect(g, 36, 28 + hd, 4, 4, "#3d1d14");
      rect(g, 30, 34 + hd, 8, 4, "#ffd25e");
    }
    g.restore();

    if (stunned) {
      const pts = [[14,5],[32,0],[50,5],[42,11],[22,11]];
      for (let i = 0; i < 3; i++) {
        const [sx, sy] = pts[(i * 2 + (beat % 5)) % pts.length];
        star4(g, sx, sy, 6, i === 0 ? "#ffffff" : "#ffe059");
      }
    }
    g.restore();
  }

  // 7) ALL SKELETON VARIANTS (WHITE/YELLOW/BLACK × BASE / ARMORED+SHIELD / KNIGHT ON STEED / MAGE+WIND)
  function drawSkeleton(g, e, beat, faceLeft) {
    const k = e.kind;
    const isYellow = k.startsWith("YELLOW_");
    const isBlack = k.startsWith("BLACK_");
    const isArmored = k.includes("ARMORED");
    const isKnight = k.includes("KNIGHT");
    const isMage = k.includes("MAGE");
    const wind = e.telegraph === "MAGE_WIND";
    const headless = Boolean(e.headless);
    const [fdx, fdy] = dirXY(e.facing);
    const flip = fdx < 0 ? true : fdx > 0 ? false : faceLeft;
    const odd = (beat & 1) === 1;

    const [bone, shade, hi, cloth] = isBlack
      ? ["#8b7fa3","#433857","#cfc5e3","#302442"]
      : isYellow
        ? ["#f2ba44","#996018","#ffef9e","#6e4516"]
        : ["#efe8de","#877b75","#ffffff","#465266"];

    shadow(g, isKnight ? 54 : 38, 57);

    // Mounted Skeleton Knight on skeletal warhorse!
    if (isKnight) {
      g.save();
      const sc = legendMode ? 0.94 : 1.24;
      g.translate(32, 57); g.scale(sc, sc); g.translate(-32, -57);
      if (flip) { g.translate(64, 0); g.scale(-1, 1); }
      const bounce = odd ? -2 : 0;
      g.translate(0, bounce);
      // Skeletal warhorse body & prancing legs
      outPoly(g, shade, "#100a12", [[10,33],[46,31],[49,45],[12,45]], 2.4);
      // Flowing bony tail
      outPoly(g, bone, "#100a12", [[11,34],[4,39],[6,46],[12,42]], 1.8);
      // Horse legs with hooves
      rect(g, 13 + (odd ? 2 : -2), 45, 5, 11, bone); rect(g, 23 - (odd ? 2 : 0), 45, 5, 10, shade);
      rect(g, 36 + (odd ? 2 : 0), 45, 5, 10, shade); rect(g, 43 - (odd ? 2 : -2), 45, 5, 11, bone);
      rect(g, 12 + (odd ? 2 : -2), 54, 6, 3, "#1a1420"); rect(g, 43 - (odd ? 2 : -2), 54, 6, 3, "#1a1420");
      // Sculpted armored horse neck, ears & equine skull head
      outPoly(g, bone, "#100a12", [[38,32],[42,17],[48,14],[52,19],[61,24],[59,31],[50,31],[45,35]], 2.4);
      poly(g, shade, [[43,19],[48,17],[50,24],[44,27]]);
      rect(g, 50, 21, 4, 3, "#ff4a4a");
      // Royal heraldic caparison horse cloth
      outPoly(g, isBlack ? "#582a7d" : isYellow ? "#bd6f19" : "#3a6394", "#100a12", [[13,34],[44,33],[42,46],[15,46]], 2);
      rect(g, 16, 43, 25, 2.5, "#f5cc66");
      // Rider armored skeleton with crested helm & couched lance
      outPoly(g, cloth, "#100a12", [[19,16],[37,16],[36,34],[20,34]], 2.2);
      outPoly(g, bone, "#100a12", [[21,4],[36,4],[36,16],[21,16]], 2.2);
      outPoly(g, "#657494", "#100a12", [[19,2],[38,2],[39,9],[18,9]], 2);
      outPoly(g, isBlack ? "#d46bff" : isYellow ? "#ffd44f" : "#ff5c5c", "#140a14", [[25,2],[28,-5],[36,-2],[33,2]], 1.6);
      rect(g, 25, 10, 4, 3, "#140a10"); rect(g, 32, 10, 4, 3, "#140a10");
      // Long steel jousting lance pointing forward with pennant
      outPoly(g, "#d8e4f5", "#12101a", [[24,25],[66,20],[66,25],[24,29]], 2);
      poly(g, isBlack ? "#d46bff" : isYellow ? "#ffd44f" : "#ff5c5c", [[50,23],[58,22],[54,30]]);
      g.restore();
      return;
    }

    // High-contrast Crypt of the NecroDancer Tower Shield (drawn BEHIND when facing UP!)
    const shieldPal = isBlack
      ? { body:"#eb4a1c", hi:"#ff9c42", rim:"#ffe27a", emblem:"#450d0c" }   // Blazing crimson-orange shield on Black Skeleton!
      : isYellow
        ? { body:"#f5b822", hi:"#ffe975", rim:"#fff8c2", emblem:"#5a1c78" } // Bright golden shield with purple skull on Yellow!
        : { body:"#d4e0ed", hi:"#ffffff", rim:"#93b0cf", emblem:"#bd1e2c" }; // Gleaming steel tower shield with red skull on White!

    const hasShield = isArmored && e.shield !== false;
    if (hasShield && fdy < 0) {
      // Facing UP: big bold tower shield clearly rising behind/above the skeleton's shoulders!
      outPoly(g, shieldPal.body, "#0c070d", [[10,-2],[54,-2],[54,32],[32,42],[10,32]], 2.8);
      rect(g, 13, 0, 38, 6, shieldPal.hi);
      rect(g, 13, 6, 38, 3, shieldPal.rim);
      rect(g, 11, 2, 4, 28, shieldPal.rim); rect(g, 49, 2, 4, 28, shieldPal.rim);
    }

    g.save();
    if (flip) { g.translate(64, 0); g.scale(-1, 1); }

    // Wind spell aura behind Skeleton Mage
    if (wind) {
      g.strokeStyle = odd ? "#b570ff" : "#70f5ff"; g.lineWidth = 3;
      g.beginPath(); g.arc(32, 26, 25, 0.2, Math.PI * 1.4); g.stroke();
      g.strokeStyle = odd ? "#70f5ff" : "#e2b8ff";
      g.beginPath(); g.arc(32, 26, 18, Math.PI * 0.9, Math.PI * 2.2); g.stroke();
    }

    const stride = odd ? 2 : 0;
    if (isMage) {
      // Flowing wizard robe
      outPoly(g, isBlack ? "#3c1e5c" : isYellow ? "#7d4f16" : "#2e4266", "#0e0814",
        [[19,26],[45,26],[49,55],[15,55]], 2.5);
      rect(g, 29, 28, 6, 26, isBlack ? "#b96eff" : isYellow ? "#ffd966" : "#80d8ff");
    } else {
      // Crisp ribcage & pelvic bones
      outPoly(g, shade, "#120a0d", [[22,26],[42,26],[42,46],[22,46]], 2.4);
      rect(g, 25, 29, 14, 4, bone); rect(g, 25, 36, 14, 4, bone);
      // Legs
      if (headless) {
        rect(g, 19 + stride * 2, 46, 7, 10, bone); rect(g, 38 - stride * 2, 46, 7, 10, bone);
        rect(g, 17 + stride * 2, 55, 10, 4, hi); rect(g, 37 - stride * 2, 55, 10, 4, hi);
      } else {
        rect(g, 22, 46 + stride, 7, 10 - stride, bone); rect(g, 35, 48 - stride, 7, 8 + stride, bone);
        rect(g, 20, 55, 10, 4, hi); rect(g, 34, 55, 10, 4, hi);
      }
    }

    // Arms (Mage Wind-raise / Headless Panic / Standard)
    if (wind) {
      outPoly(g, bone, "#120a0d", [[20,32],[10,20],[10,4],[17,4],[17,18],[23,28]], 2.2);
      outPoly(g, bone, "#120a0d", [[44,32],[54,20],[54,4],[47,4],[47,18],[41,28]], 2.2);
      // Raised crystal staff unleashing wind vortex!
      g.strokeStyle = "#8a5632"; g.lineWidth = 4;
      g.beginPath(); g.moveTo(52, 42); g.lineTo(54, -4); g.stroke();
      ellipse(g, 54, -6, 6.5, 6.5, "#75f4ff", "#ffffff", 2);
      star4(g, 54, -6, 10, "#d28eff");
    } else if (headless) {
      if (odd) {
        outPoly(g, bone, "#120a0d", [[22,32],[9,22],[11,8],[18,10],[18,20],[24,28]], 2.2);
        outPoly(g, bone, "#120a0d", [[42,30],[55,36],[53,48],[46,46],[46,38],[40,34]], 2.2);
      } else {
        outPoly(g, bone, "#120a0d", [[22,30],[9,36],[11,48],[18,46],[18,38],[24,34]], 2.2);
        outPoly(g, bone, "#120a0d", [[42,32],[55,22],[53,8],[46,10],[46,20],[40,28]], 2.2);
      }
    } else {
      outPoly(g, bone, "#120a0d", [[14,29],[22,29],[22,46],[14,46]], 2.2);
      outPoly(g, bone, "#120a0d", [[42,29],[50,29],[50,46],[42,46]], 2.2);
      if (isMage) {
        g.strokeStyle = "#8a5632"; g.lineWidth = 3.6;
        g.beginPath(); g.moveTo(50, 52); g.lineTo(52, 16); g.stroke();
        ellipse(g, 52, 14, 5, 5, "#80efff", "#140a18", 1.8);
      }
    }

    if (headless) {
      rect(g, 28, 21, 8, 6, bone); rect(g, 30, 21, 4, 4, hi);
      g.restore();
      if (e.headless_dir) {
        const [hx, hy] = dirXY(e.headless_dir);
        dirArrow(g, hx, hy, "#ffe066", 32 + hx * 20, 12 + hy * 8, 0.55);
      }
      return;
    }

    // Sculpted Skull (shifted slightly forward so facing reads clearly!)
    outPoly(g, bone, "#120a0d", [[20,8],[45,8],[47,24],[41,29],[24,29],[18,24]], 2.6);
    rect(g, 24, 9, 17, 4, hi);
    rect(g, 26, 15, 6, 6, "#180a10"); rect(g, 38, 15, 6, 6, "#180a10");
    if (isMage) { rect(g, 28, 17, 2.5, 2.5, "#85f4ff"); rect(g, 40, 17, 2.5, 2.5, "#85f4ff"); }
    rect(g, 27, 25, 13, 3, shade);

    if (isMage) {
      // Pointed arcane wizard hat
      outPoly(g, isBlack ? "#482270" : isYellow ? "#996018" : "#3a5382", "#0e0814",
        [[11,12],[53,12],[42,5],[33,-7],[22,5]], 2.4);
      rect(g, 19, 8, 26, 3, "#ffd45e");
    } else if (isArmored) {
      // Heavy iron battle helm
      outPoly(g, "#59637d", "#100a14", [[17,6],[47,6],[49,14],[15,14]], 2.4);
      rect(g, 20, 8, 24, 3, "#b6c2db");
    }
    g.restore();

    // High-visibility directional Tower Shield for Armored Skeletons (DOWN / LEFT / RIGHT drawn boldly in front!)
    if (hasShield && fdy >= 0) {
      g.save();
      if (fdy > 0) {
        // Facing DOWN: massive front-facing heraldic tower shield with crisp skull crest!
        outPoly(g, shieldPal.body, "#0c070d", [[10,20],[54,20],[52,48],[32,61],[12,48]], 3.0);
        poly(g, shieldPal.hi, [[14,23],[32,23],[32,56],[16,46]]);
        rect(g, 13, 21, 38, 4, shieldPal.rim);
        // Iconic NecroDancer skull emblem painted right on the shield face!
        poly(g, shieldPal.emblem, [[24,30],[40,30],[41,42],[37,46],[27,46],[23,42]]);
        rect(g, 26, 35, 4, 4, shieldPal.hi); rect(g, 34, 35, 4, 4, shieldPal.hi);
        rect(g, 29, 43, 2, 3, shieldPal.hi); rect(g, 33, 43, 2, 3, shieldPal.hi);
      } else if (fdx < 0) {
        // Facing LEFT: bold angled tower shield projecting prominently past left edge!
        outPoly(g, shieldPal.body, "#0c070d", [[-4,12],[21,18],[21,52],[8,60],[-4,49]], 3.0);
        poly(g, shieldPal.hi, [[-1,15],[8,18],[8,54],[-1,47]]);
        rect(g, 16, 19, 3.5, 32, shieldPal.rim);
        // Side-profile skull crest
        rect(g, 2, 29, 10, 14, shieldPal.emblem);
        rect(g, 4, 33, 3, 4, shieldPal.hi); rect(g, 9, 33, 2, 4, shieldPal.hi);
      } else {
        // Facing RIGHT: bold angled tower shield projecting prominently past right edge!
        outPoly(g, shieldPal.body, "#0c070d", [[68,12],[43,18],[43,52],[56,60],[68,49]], 3.0);
        poly(g, shieldPal.hi, [[65,15],[56,18],[56,54],[65,47]]);
        rect(g, 44.5, 19, 3.5, 32, shieldPal.rim);
        rect(g, 52, 29, 10, 14, shieldPal.emblem);
        rect(g, 57, 33, 3, 4, shieldPal.hi); rect(g, 53, 33, 2, 4, shieldPal.hi);
      }
      g.restore();
    }
  }

  // 8) HELLHOUND (sleek charcoal hound with blazing fire mane!)
  function drawHellhound(g, e, beat, faceLeft) {
    const odd = (beat & 1) === 1;
    shadow(g, 46, 56);
    g.save();
    if (faceLeft) { g.translate(64, 0); g.scale(-1, 1); }
    // Fiery tail & dorsal flame mane
    outPoly(g, "#ff551e", "#240808", [[12,32],[2,20+(odd?-3:2)],[14,22],[22,12],[30,22],[38,14],[44,24]], 2);
    poly(g, "#ffd452", [[12,28],[8,22],[22,18],[32,24],[38,19]]);
    // Muscular obsidian hound body
    outPoly(g, "#2b2330", "#0b070e", [[14,28],[46,26],[50,42],[14,43]], 2.6);
    poly(g, "#45394f", [[18,30],[42,29],[44,37],[18,38]]);
    // Striding paws
    const s = odd ? 3 : -3;
    outPoly(g, "#241d29", "#0b070e", [[14+s,41],[22+s,41],[20+s,55],[13+s,55]], 2.2);
    outPoly(g, "#241d29", "#0b070e", [[40-s,41],[48-s,41],[50-s,55],[42-s,55]], 2.2);
    rect(g, 13 + s, 53, 8, 3, "#ff7838"); rect(g, 42 - s, 53, 8, 3, "#ff7838");
    // Snarling wolf head & pointed ears
    outPoly(g, "#342a3b", "#0b070e", [[38,16],[44,8],[48,17],[59,22],[58,31],[42,32]], 2.4);
    rect(g, 47, 21, 5, 4, "#ff382e"); rect(g, 49, 21, 2, 2, "#fff078");
    poly(g, "#fff8e8", [[51,30],[54,30],[52.5,35]]);
    poly(g, "#fff8e8", [[55,29],[58,29],[56.5,34]]);
    g.restore();
  }

  // 9) RIFT SPECTER (1.46x Mini-Boss inspired by NecroDancer's Ghoul — glowing spectral cyan-violet phantom!)
  function drawSpecter(g, e, beat, faceLeft) {
    const phased = Boolean(e.invulnerable);
    const odd = (beat & 1) === 1;
    const hover = odd ? -3.5 : 2.5;
    const scale = legendMode ? 0.96 : 1.46;

    // Spectral floating vortex ring beneath Ghoul mini-boss
    g.save();
    ellipse(g, 32, 58, legendMode ? 18 : 28, legendMode ? 5 : 8,
      phased ? "rgba(105,220,255,0.22)" : "rgba(72,240,225,0.30)", null);
    g.restore();

    g.save();
    g.translate(32, 56 + hover);
    g.scale(scale, scale);
    g.translate(-32, -56);
    g.globalAlpha *= phased ? 0.46 : 0.95;

    // Luminous ectoplasmic aura behind Mini-Boss
    const aura = g.createRadialGradient(32, 26, 5, 32, 26, 34);
    aura.addColorStop(0, phased ? "rgba(130,225,255,0.42)" : "rgba(108,255,235,0.48)");
    aura.addColorStop(0.55, "rgba(128,96,245,0.22)");
    aura.addColorStop(1, "rgba(70,40,180,0)");
    g.fillStyle = aura; g.fillRect(-4, -8, 72, 72);

    if (faceLeft) { g.translate(64, 0); g.scale(-1, 1); }

    const core = phased ? "#76b8d4" : "#78f5ec";
    const mid  = phased ? "#4d85ad" : "#3bc4d9";
    const deep = phased ? "#2f4e73" : "#3b56a6";
    const hi   = "#dcfffd";

    // Curled floating phantom legs (faithful to NecroDancer Ghoul silhouette!)
    outPoly(g, deep, "#090f1c", [[22,42],[30,42],[28,53],[20,56],[17,50]], 2.4);
    outPoly(g, deep, "#090f1c", [[34,42],[42,42],[47,51],[41,56],[36,51]], 2.4);

    // Tapered glowing spectral humanoid torso & outstretched clawed phantom arms
    outPoly(g, mid, "#090f1c", [
      [21,26],[43,26],[54,37+(odd?-2:2)],[50,43+(odd?-2:2)],[41,35],
      [42,46],[22,46],[23,35],[14,43+(odd?2:-2)],[10,37+(odd?2:-2)]
    ], 2.6);
    poly(g, core, [[24,27],[40,27],[39,42],[25,42]]);
    // Subtle spectral rib/energy shading
    rect(g, 28, 32, 8, 2.5, mid); rect(g, 29, 37, 6, 2.5, mid);
    // Wispy clawed fingertips
    poly(g, hi, [[10,39],[6,43],[12,42]]); poly(g, hi, [[54,39],[58,43],[52,42]]);

    // Oversized iconic round Ghoul phantom head!
    ellipse(g, 32, 16, 14.5, 13.5, core, "#090f1c", 2.8);
    ellipse(g, 29, 12, 8.5, 6.5, hi, null);
    // Faint ectoplasmic trail wisps drifting off crown
    poly(g, mid, [[19,9],[13,4],[22,5]]);
    poly(g, mid, [[44,9],[51,3],[42,5]]);

    if (odd && !phased) {
      // Iconic Ghoul shriek frame: gaping dark mouth + blazing white cross-flare eyes!
      ellipse(g, 33, 22, 4.8, 5.5, "#0d1021", null);
      ellipse(g, 25, 13, 4.2, 2.4, "#ffffff", "#122640", 1.2);
      ellipse(g, 40, 13, 4.2, 2.4, "#ffffff", "#122640", 1.2);
      // Iconic white Ghoul cross-star gleam across eyes!
      rect(g, 24, 5, 2.6, 16, "rgba(255,255,255,0.92)");
      rect(g, 18, 12, 14, 2.4, "rgba(255,255,255,0.92)");
      rect(g, 39, 5, 2.6, 16, "rgba(255,255,255,0.92)");
      rect(g, 33, 12, 14, 2.4, "rgba(255,255,255,0.92)");
    } else {
      // Haunting wide luminous oval Ghoul eyes!
      ellipse(g, 25, 16, 4.2, 5.8, "#ffffff", "#1c4a66", 1.5);
      ellipse(g, 39, 16, 4.2, 5.8, "#ffffff", "#1c4a66", 1.5);
    }

    if (phased) {
      g.strokeStyle = "#b8f4ff"; g.lineWidth = 2.4; g.setLineDash([5, 4]);
      g.beginPath(); g.arc(32, 28, 29, 0, Math.PI * 2); g.stroke();
      g.setLineDash([]);
    }
    g.restore();
  }

  // 10) MONKEY & WHITE MONKEY (faithful Crypt of the NecroDancer silhouette: high-raised lanky arms, curled tail, vibrant mask/hands/feet!)
  function drawMonkey(g, e, beat, faceLeft) {
    const pale = e.kind === "WHITE_MONKEY";
    const grabbing = Boolean(e.grabbing);
    const odd = (beat & 1) === 1;
    // Authentic NecroDancer palettes:
    // White Monkey: icy sky-blue & snow-white fur with crimson face/ears/hands/feet
    // Purple Monkey: vivid royal purple fur with toxic lime-green face/ears/hands/feet
    const pal = pale
      ? { fur:"#75ccff", shade:"#3889cf", hi:"#f2fbff", accent:"#db2727", accentHi:"#ff6654", eye:"#fff24d" }
      : { fur:"#7e36cf", shade:"#4b1a8a", hi:"#b880ff", accent:"#7de825", accentHi:"#bfff66", eye:"#fff24d" };

    const strokeCurve = (pts, w, col) => {
      g.save();
      g.strokeStyle = col; g.lineWidth = w; g.lineCap = "round"; g.lineJoin = "round";
      g.beginPath();
      g.moveTo(pts[0][0], pts[0][1]);
      if (pts.length === 3) g.quadraticCurveTo(pts[1][0], pts[1][1], pts[2][0], pts[2][1]);
      else if (pts.length === 4) g.bezierCurveTo(pts[1][0], pts[1][1], pts[2][0], pts[2][1], pts[3][0], pts[3][1]);
      else for (let i = 1; i < pts.length; i++) g.lineTo(pts[i][0], pts[i][1]);
      g.stroke();
      g.restore();
    };

    const drawPaw = (cx, cy, s = 1) => {
      g.save();
      g.translate(cx, cy); g.scale(s, s);
      // 3-fingered expressive monkey paw
      outPoly(g, pal.accent, "#120714", [[-4,2],[-6,-4],[-2,-6],[0,-2],[2,-6],[6,-4],[4,2],[0,5]], 2.0);
      rect(g, -2.5, -2.5, 5, 3, pal.accentHi);
      g.restore();
    };

    if (!grabbing) shadow(g, 38, 57);
    g.save();
    if (faceLeft) { g.translate(64, 0); g.scale(-1, 1); }

    const bounce = grabbing ? 0 : (odd ? -2.5 : 1.5);
    g.translate(0, bounce);

    // 1) Long curled S-spiral monkey tail whipping playfully behind!
    const tailTipY = odd ? 21 : 26;
    const tailPts = [[37, 45], [56, 46], [62, tailTipY - 4], [48, tailTipY + 2]];
    strokeCurve(tailPts, 7.2, "#120714");
    strokeCurve(tailPts, 3.8, pal.fur);
    strokeCurve([[39, 44], [54, 44], [59, tailTipY - 2], [50, tailTipY + 1]], 1.4, pal.hi);
    // Little inward curl tip
    strokeCurve([[48, tailTipY + 2], [45, tailTipY + 7], [51, tailTipY + 8]], 5.4, "#120714");
    strokeCurve([[48, tailTipY + 2], [45, tailTipY + 7], [51, tailTipY + 8]], 2.6, pal.fur);

    // 2) Signature lanky monkey arms raised HIGH above head (or clinging wide when grabbing!)
    if (grabbing) {
      // Clinging wide onto player with limbs splayed!
      const lArm = [[24, 34], [10, 26], [8, 12]];
      const rArm = [[40, 34], [54, 26], [56, 12]];
      for (const arm of [lArm, rArm]) {
        strokeCurve(arm, 8.6, "#120714");
        strokeCurve(arm, 5.0, pal.fur);
      }
      drawPaw(8, 11, 1.05);
      drawPaw(56, 11, 1.05);
    } else if (odd) {
      // Beat 1: Iconic NecroDancer overhead clap / high arch!
      const lArm = [[24, 35], [7, 22], [11, 7], [26, 4]];
      const rArm = [[40, 35], [57, 22], [53, 7], [38, 4]];
      for (const arm of [lArm, rArm]) {
        strokeCurve(arm, 8.4, "#120714");
        strokeCurve(arm, 4.8, pal.fur);
      }
      strokeCurve([[23, 33], [10, 21], [13, 9], [25, 5]], 1.6, pal.hi);
      strokeCurve([[41, 33], [54, 21], [51, 9], [39, 5]], 1.6, pal.hi);
      drawPaw(27, 4, 1.05);
      drawPaw(37, 4, 1.05);
    } else {
      // Beat 0: Iconic NecroDancer wide-open raised U/Y arms ready to pounce!
      const lArm = [[24, 36], [10, 28], [10, 10]];
      const rArm = [[40, 36], [54, 28], [54, 10]];
      for (const arm of [lArm, rArm]) {
        strokeCurve(arm, 8.4, "#120714");
        strokeCurve(arm, 4.8, pal.fur);
      }
      strokeCurve([[23, 34], [12, 26], [11, 12]], 1.6, pal.hi);
      strokeCurve([[41, 34], [52, 26], [53, 12]], 1.6, pal.hi);
      drawPaw(10, 9, 1.08);
      drawPaw(54, 9, 1.08);
    }

    // 3) Bent nimble monkey legs & vibrant green/red monkey feet (no boxy torso!)
    const crouch = (!grabbing && !odd) ? 2 : 0;
    const lLeg = [[25, 44], [17, 49 + crouch], [20, 54]];
    const rLeg = [[39, 44], [47, 49 + crouch], [44, 54]];
    for (const leg of [lLeg, rLeg]) {
      strokeCurve(leg, 8.4, "#120714");
      strokeCurve(leg, 4.8, pal.shade);
    }
    // Expressive splayed feet
    outPoly(g, pal.accent, "#120714", [[12,56],[16,51],[25,52],[26,57]], 2.0);
    outPoly(g, pal.accent, "#120714", [[38,52],[48,51],[52,56],[38,57]], 2.0);
    rect(g, 15, 53, 7, 2, pal.accentHi); rect(g, 41, 53, 7, 2, pal.accentHi);

    // 4) Lean pear-shaped monkey torso
    outPoly(g, pal.fur, "#120714", [[24,32],[40,32],[42,42],[38,48],[26,48],[22,42]], 2.4);
    poly(g, pal.shade, [[24,38],[30,38],[31,46],[26,46]]);
    ellipse(g, 33, 40, 5.5, 6, pal.hi, null);

    // 5) Big round monkey ears with vibrant inner ears
    ellipse(g, 18, 25, 6.2, 6.2, pal.fur, "#120714", 2.4);
    ellipse(g, 18, 25, 3.4, 3.6, pal.accent, null);
    ellipse(g, 46, 25, 6.2, 6.2, pal.fur, "#120714", 2.4);
    ellipse(g, 46, 25, 3.4, 3.6, pal.accent, null);

    // 6) Round monkey head with bright fur crown
    ellipse(g, 32, 25, 13.5, 11.5, pal.fur, "#120714", 2.6);
    poly(g, pal.hi, [[23,18],[28,14],[37,14],[41,19],[34,17],[27,18]]);

    // 7) Iconic NecroDancer monkey face mask (heart brow + wide protruding snout)
    outPoly(g, pal.accent, "#160812", [
      [21,25],[23,20],[29,21],[32,23],[35,21],[41,20],[43,25],[41,34],[32,36],[23,34]
    ], 1.8);
    poly(g, pal.accentHi, [[25,31],[39,31],[37,34],[27,34]]);

    // Mischievous slanted glowing yellow eyes!
    outPoly(g, pal.eye, "#120714", [[23,23],[29,25],[28,28],[23,27]], 1.4);
    outPoly(g, pal.eye, "#120714", [[41,23],[35,25],[36,28],[41,27]], 1.4);

    // Cheeky toothy grin
    outPoly(g, "#1d0914", "#120714", [[25,30],[32,29],[39,30],[37,33],[27,33]], 1.2);
    rect(g, 27, 30.2, 2.2, 1.8, "#ffffff");
    rect(g, 31, 29.8, 2.2, 2.0, "#ffffff");
    rect(g, 35, 30.2, 2.2, 1.8, "#ffffff");

    if (grabbing) {
      star4(g, 10, 6, 6, "#ffe46b");
      star4(g, 54, 42, 6, pale ? "#ff7070" : "#bfff66");
    }
    g.restore();
  }

  function drawEnemyEntity(g, e, beat, phase, enc, nearestP) {
    if (e.kind === "BELL") {
      const bi = (enc?.bells || []).find(b => b.x === e.x && b.y === e.y);
      drawBell(g, bi, beat);
      return;
    }
    if (e.kind === "COFFIN") { drawCoffin(g, beat); return; }
    const faceLeft = e._faceLeft !== undefined ? e._faceLeft
      : (nearestP ? nearestP.x < e.x : false);

    g.save();
    switch (e.kind) {
      case "BELL_WARDEN": drawBellWarden(g, e, beat, phase, faceLeft); break;
      case "CONDUCTOR":   drawConductor(g, e, beat, phase, faceLeft); break;
      case "RED_DRAGON": case "BLUE_DRAGON": case "GREEN_DRAGON":
        drawDragon(g, e, beat, faceLeft); break;
      case "GIANT_BAT": case "BROWN_DIREBAT": case "RED_BAT": case "BAT": case "BLACK_BAT": case "GREEN_BAT":
        drawBat(g, e, beat); break;
      case "OGRE": drawOgre(g, e, beat, faceLeft); break;
      case "HEAVY_MINOTAUR": case "LIGHT_MINOTAUR": drawMinotaur(g, e, beat, faceLeft); break;
      case "HELLHOUND": drawHellhound(g, e, beat, faceLeft); break;
      case "RIFT_SPECTER": drawSpecter(g, e, beat, faceLeft); break;
      case "MONKEY": case "WHITE_MONKEY": drawMonkey(g, e, beat, faceLeft); break;
      default:
        if (e.kind.includes("SKELETON")) drawSkeleton(g, e, beat, faceLeft);
        else drawSkeleton(g, e, beat, faceLeft);
    }
    if (e.frozen) drawFrozenBlock(g);
    if (e.fear_beats > 0) {
      outPoly(g, "#36144d", "#e38cff", [[20,-4],[44,-4],[44,11],[20,11]], 2);
      g.fillStyle = "#ffe89e"; g.font = "900 11px sans-serif";
      g.textAlign = "center"; g.textBaseline = "middle";
      g.fillText("恐惧", 32, 4);
    }
    g.restore();
  }

  const GROUPS = [
    ["一、守钟人 Boss（常规 & 全套抬手 / 冲锋 / 眩晕）", "ringer", [
      ["守钟人 · 常规战姿", "一阶段暗金重甲+青铜战锤", g => drawBellWarden(g, {kind:"BELL_WARDEN",hp:4,max_hp:4}, beat, 1, false)],
      ["守钟人 · 举锤敲钟抬手", "MALLET_RAISED 高举战锤+音波", g => drawBellWarden(g, {kind:"BELL_WARDEN",hp:4,max_hp:4,telegraph:"MALLET_RAISED"}, beat, 1, false)],
      ["守钟人 · 冲锋蓄力", "RINGER_CHARGE 低头前顶+尘烟", g => drawBellWarden(g, {kind:"BELL_WARDEN",hp:4,max_hp:4,telegraph:"RINGER_CHARGE",telegraph_data:{direction:{x:1,y:0}}}, beat, 2, false)],
      ["守钟人 · 撞锣眩晕破防", "RINGER_STUNNED 屈膝+绕头金星", g => drawBellWarden(g, {kind:"BELL_WARDEN",hp:2,max_hp:4,telegraph:"RINGER_STUNNED"}, beat, 2, false)],
      ["红钟（当前目标）", "脉冲发光微晃", g => drawBell(g, {state:"red"}, beat)],
      ["金钟 / 黑钟", "未敲金钟", g => drawBell(g, {state:"gold"}, beat)],
      ["金锣（二阶段破防）", "雕花红木锣架+金光圆锣", g => drawGong(g, beat)],
      ["黑石棺", "发光死灵符文", g => drawCoffin(g, beat)],
    ]],
    ["二、指挥家 Boss（常规 & 6 种施法抬手动画）", "duet", [
      ["指挥家 · 常规悬浮", "燕尾礼服+金冠+音符指挥杖", g => drawConductor(g, {kind:"CONDUCTOR",hp:6,max_hp:6}, beat, 2, false)],
      ["指挥家 · 召唤抬手", "SUMMON 双手高举+翠紫召灵阵", g => drawConductor(g, {kind:"CONDUCTOR",hp:6,max_hp:6,telegraph:"SUMMON"}, beat, 2, false)],
      ["指挥家 · 暗紫爆震抬手", "PURPLE_BLAST 5×5 紫爆聚能", g => drawConductor(g, {kind:"CONDUCTOR",hp:6,max_hp:6,telegraph:"PURPLE_BLAST"}, beat, 2, false)],
      ["指挥家 · 寒冰扇息抬手", "ICE 六角冰晶雪花法阵", g => drawConductor(g, {kind:"CONDUCTOR",hp:6,max_hp:6,telegraph:"ICE"}, beat, 2, false)],
      ["指挥家 · 十字烈焰抬手", "CROSS_FIRE_LOCKED 炽焰魔杖", g => drawConductor(g, {kind:"CONDUCTOR",hp:6,max_hp:6,telegraph:"CROSS_FIRE_LOCKED"}, beat, 2, false)],
      ["指挥家 · 不协和音抬手", "DISSONANCE 金紫音波涟漪", g => drawConductor(g, {kind:"CONDUCTOR",hp:6,max_hp:6,telegraph:"DISSONANCE"}, beat, 2, false)],
      ["指挥家 · 方向反转抬手", "REVERSE 扭曲反转音符环", g => drawConductor(g, {kind:"CONDUCTOR",hp:6,max_hp:6,telegraph:"REVERSE"}, beat, 1, false)],
      ["黄金鲁特琴 & 舞台炸弹", "二阶段核心破防神器", g => drawGoldenLute(g, beat, true)],
    ]],
    ["三、重点精修：三色巨龙 & 蝙蝠家族（告别抽象几何）", "ringer", [
      ["红龙 · 常规威姿", "弧形骨翼+鳞甲腹板+双弯角", g => drawDragon(g, {kind:"RED_DRAGON"}, beat, false)],
      ["红龙 · 喷火前摇抬手", "DRAGON_BREATH 张口聚火球", g => drawDragon(g, {kind:"RED_DRAGON",telegraph:"DRAGON_BREATH",telegraph_data:{direction:{dx:1,dy:0}}}, beat, false)],
      ["蓝龙 · 常规威姿", "冰蓝鳞甲+霜白腹甲", g => drawDragon(g, {kind:"BLUE_DRAGON"}, beat, false)],
      ["蓝龙 · 冰息前摇抬手", "ICE_BREATH 张口聚冰晶核", g => drawDragon(g, {kind:"BLUE_DRAGON",telegraph:"ICE_BREATH",telegraph_data:{direction:{dx:1,dy:0}}}, beat, false)],
      ["绿龙", "翠绿重装龙鳞+巨爪", g => drawDragon(g, {kind:"GREEN_DRAGON"}, beat, false)],
      ["巨蝠（展翼/振翅）", "流畅贝塞尔弧翼+皇冠耳饰", g => drawBat(g, {kind:"GIANT_BAT"}, beat)],
      ["巨蝠（俯冲拍）", "交替扇翅姿态", g => drawBat(g, {kind:"GIANT_BAT"}, beat ^ 1)],
      ["红蝙蝠", "圆润绒身+扇贝弧膜翼+獠牙", g => drawBat(g, {kind:"RED_BAT"}, beat)],
    ]],
    ["四、精英怪抬手 & 全系骷髅 / 小怪", "duet", [
      ["食人魔 · 常规", "绿肤巨怪+铆钉狼牙棒", g => drawOgre(g, {kind:"OGRE"}, beat, false)],
      ["食人魔 · 举棒重砸", "OGRE_SMASH 双手举棒过顶", g => drawOgre(g, {kind:"OGRE",telegraph:"OGRE_SMASH"}, beat, false)],
      ["重牛头人 · 冲锋", "低头顶角+喷汽+尘烟", g => drawMinotaur(g, {kind:"HEAVY_MINOTAUR",charge_dir:{dx:1,dy:0}}, beat, false)],
      ["重牛头人 · 眩晕", "屈膝X眼+绕头金星", g => drawMinotaur(g, {kind:"HEAVY_MINOTAUR",stunned:true}, beat, false)],
      ["黑骷髅骑士", "骑乘骨骼战马+长枪", g => drawSkeleton(g, {kind:"BLACK_SKELETON_KNIGHT"}, beat, false)],
      ["黑骷髅法师 · 引风抬手", "MAGE_WIND 举杖飓风漩涡", g => drawSkeleton(g, {kind:"BLACK_SKELETON_MAGE",telegraph:"MAGE_WIND"}, beat, false)],
      ["黄甲骷髅（金盾朝右）", "高反差鎏金大塔盾+骷髅徽", g => drawSkeleton(g, {kind:"YELLOW_ARMORED_SKELETON",facing:{dx:1,dy:0},shield:true}, beat, false)],
      ["黑甲骷髅（橙红盾朝下）", "炽烈橙红正盾+清晰防御面", g => drawSkeleton(g, {kind:"BLACK_ARMORED_SKELETON",facing:{dx:0,dy:1},shield:true}, beat, false)],
      ["无头黑骷髅", "断首挥手狂奔姿态", g => drawSkeleton(g, {kind:"BLACK_SKELETON",headless:true,headless_dir:{dx:1,dy:0}}, beat, false)],
      ["地狱猎犬", "烈焰鬃毛焦黑恶犬", g => drawHellhound(g, {kind:"HELLHOUND"}, beat, false)],
      ["裂界幽影（Mini-Boss）", "参考Ghoul 1.46×灵体+十字闪眼", g => drawSpecter(g, {kind:"RIFT_SPECTER"}, beat, false)],
      ["裂界幽影（惊啸拍）", "标志性白十字闪光眼+鬼啸", g => drawSpecter(g, {kind:"RIFT_SPECTER"}, beat ^ 1, false)],
      ["白猴（高举双臂）", "原版雪蓝毛+猩红脸手脚+卷尾", g => drawMonkey(g, {kind:"WHITE_MONKEY"}, beat, false)],
      ["紫猴（高举拍手）", "原版深紫毛+荧光绿脸手脚+卷尾", g => drawMonkey(g, {kind:"MONKEY"}, beat ^ 1, false)],
      ["白猴（抱人态）", "四肢张开死死扒住选手", g => drawMonkey(g, {kind:"WHITE_MONKEY",grabbing:true}, beat, false)],
      ["舞台炸弹 / 火焰", "3×3 倒计时爆破炸弹", g => drawStageBomb(g, {resolves_on:2}, 0, beat)],
    ]],
    ["五、选手造型与搭档 Dorian", "duet", [
      ["Astra 6.2（持钛金匕首）", "精准按 grip 坐标握持武器", g => drawPlayer(g, {id:"lead",weapon:"blade",last_move:"RIGHT"}, 0, beat, "astra")],
      ["Sol（持黄金鲁特琴）", "二阶段金琴破防形态", g => drawPlayer(g, {id:"lead",weapon:"golden_lute",last_move:"RIGHT"}, 0, beat, "sol")],
      ["Neon（持普通匕首）", "经典霓虹紫猫耳形象", g => drawPlayer(g, {id:"lead",weapon:"basic",last_move:"RIGHT"}, 0, beat, "neon")],
      ["Astra 6.3（共用 Astra 造型）", "同一自绘角色造型，独立参赛程序与成绩", g => drawPlayer(g, {id:"lead",weapon:"basic",last_move:"RIGHT"}, 0, beat, "astra")],
      ["搭档 Dorian（持连枷）", "64×64 精绘蓝甲跳跃骑士", g => drawPlayer(g, {id:"partner",weapon:"flail",last_move:"RIGHT"}, 1, beat, "sol")],
      ["Dorian（被冰冻）", "半透明立体冰晶块包裹", g => drawPlayer(g, {id:"partner",weapon:"spear",frozen:true,last_move:"RIGHT"}, 1, beat, "sol")],
      ["Dorian（方向反转）", "头顶洋红青色双向徽章", g => drawPlayer(g, {id:"partner",weapon:"whip",inverted:true,last_move:"LEFT"}, 1, beat, "sol")],
      ["地面火焰 & 壁挂火把", "摇曳三层像素火舌", g => { drawWallTile(g, 1, 0, "ringer", true, beat); }],
    ]],
    ["六、武器攻击动画一览（告别隔空打人！）", "duet", [
      ["长鞭 · 斜向远距抽击", "S形波浪皮鞭直抽斜前目标+横扫风压", g => {
        g.save(); g.translate(-50, -88); g.scale(164 / 210, 164 / 210);
        const c = 64, l = 9, t = 9;
        g.save(); g.translate(l + 0 * c, t + 2 * c); drawPlayer(g, {id:"partner",weapon:"whip",last_move:"RIGHT"}, 1, beat, "sol", true); g.restore();
        g.save(); g.translate(l + 2 * c, t + 1 * c); drawSkeleton(g, {kind:"YELLOW_SKELETON"}, beat, true); g.restore();
        drawWeaponSwing(g, {weapon:"whip",from:{x:0,y:2},to:{x:0,y:2},dx:0,dy:-1,targets:[{x:2,y:1,blocked:false}]}, l, t, c, 0.44, true);
        g.restore();
      }],
      ["连枷 · 180°铁链重锤", "宽扇面弧光+钢链+旋砸流星锤", g => {
        g.save(); g.translate(-50, -88); g.scale(164 / 210, 164 / 210);
        const c = 64, l = 9, t = 9;
        g.save(); g.translate(l + 1 * c, t + 1 * c); drawPlayer(g, {id:"partner",weapon:"flail",last_move:"RIGHT"}, 1, beat, "sol", true); g.restore();
        g.save(); g.translate(l + 2 * c, t + 2 * c); drawSkeleton(g, {kind:"BLACK_SKELETON"}, beat, true); g.restore();
        drawWeaponSwing(g, {weapon:"flail",from:{x:1,y:1},to:{x:1,y:1},dx:1,dy:0,targets:[{x:2,y:2,blocked:false}]}, l, t, c, 0.45, true);
        g.restore();
      }],
      ["长矛 · 2格贯通直刺", "超远直刺光矛+高速锥形穿刺流光", g => {
        g.save(); g.translate(-50, -88); g.scale(164 / 210, 164 / 210);
        const c = 64, l = 9, t = 9;
        g.save(); g.translate(l + 0 * c, t + 1 * c); drawPlayer(g, {id:"partner",weapon:"spear",last_move:"RIGHT"}, 1, beat, "sol", true); g.restore();
        g.save(); g.translate(l + 2 * c, t + 1 * c); drawHellhound(g, {kind:"HELLHOUND"}, beat, true); g.restore();
        drawWeaponSwing(g, {weapon:"spear",from:{x:0,y:1},to:{x:0,y:1},dx:1,dy:0,targets:[{x:2,y:1,blocked:false}]}, l, t, c, 0.42, true);
        g.restore();
      }],
      ["钛金匕首 · 冰青月牙斩", "双层炽白冰青弯月刀光", g => {
        g.save(); g.translate(-50, -88); g.scale(164 / 210, 164 / 210);
        const c = 64, l = 9, t = 9;
        g.save(); g.translate(l + 0.5 * c, t + 1 * c); drawPlayer(g, {id:"lead",weapon:"blade",last_move:"RIGHT"}, 0, beat, "sol", false); g.restore();
        g.save(); g.translate(l + 1.5 * c, t + 1 * c); drawBat(g, {kind:"RED_BAT"}, beat); g.restore();
        drawWeaponSwing(g, {weapon:"blade",from:{x:0.5,y:1},to:{x:0.5,y:1},dx:1,dy:0,targets:[{x:1.5,y:1,blocked:false}]}, l, t, c, 0.44, true);
        g.restore();
      }],
      ["黄金鲁特琴 · 金色音波", "震颤金弦连线+双环音符冲击波", g => {
        g.save(); g.translate(-50, -88); g.scale(164 / 210, 164 / 210);
        const c = 64, l = 9, t = 9;
        g.save(); g.translate(l + 0.5 * c, t + 1 * c); drawPlayer(g, {id:"lead",weapon:"golden_lute",last_move:"DOWN"}, 0, beat, "astra", false); g.restore();
        g.save(); g.translate(l + 1.5 * c, t + 0.5 * c); drawSkeleton(g, {kind:"BLACK_SKELETON"}, beat, true); g.restore();
        g.save(); g.translate(l + 1.5 * c, t + 1.5 * c); drawSkeleton(g, {kind:"YELLOW_SKELETON"}, beat, true); g.restore();
        drawWeaponSwing(g, {weapon:"golden_lute",from:{x:0.5,y:0.5},to:{x:0.5,y:1},dx:0,dy:1,targets:[{x:1.5,y:0.5,blocked:false},{x:1.5,y:1.5,blocked:false}]}, l, t, c, 0.45, true);
        g.restore();
      }],
    ]]
  ];

  function renderAll() {
    const root = document.getElementById("sections");
    root.innerHTML = "";
    for (const [heading, st, cards] of GROUPS) {
      const h2 = document.createElement("h2");
      h2.textContent = heading;
      const grid = document.createElement("div");
      grid.className = "grid";
      for (const [title, sub, fn] of cards) {
        const card = document.createElement("div");
        card.className = "card";
        const cv = document.createElement("canvas");
        cv.width = 272; cv.height = 272;
        const g = cv.getContext("2d");
        g.imageSmoothingEnabled = false;
        // Draw 3x3 tiled dungeon backdrop with generous headroom so raised Boss mallets/staves/clubs NEVER clip!
        g.save();
        g.scale(272 / 164, 272 / 164);
        for (let ty = 0; ty < 3; ty++) for (let tx = 0; tx < 3; tx++) {
          g.save(); g.translate(tx * 64 - 14, ty * 64 - 14);
          drawFloorTile(g, tx, ty, st, beat);
          g.restore();
        }
        g.translate(50, 88);
        legendMode = false;
        fn(g);
        g.restore();
        const stEl = document.createElement("strong"); stEl.textContent = title;
        const smEl = document.createElement("small"); smEl.textContent = sub;
        card.append(cv, stEl, smEl);
        grid.append(card);
      }
      root.append(h2, grid);
    }
  }

  heroImg.onload = renderAll;
  heroImg.src = atlas.src;
  document.getElementById("toggle-beat").onclick = () => {
    beat ^= 1;
    document.getElementById("toggle-beat").textContent = `切换节拍帧（当前：${beat ? "奇拍 1" : "偶拍 0"}）`;
    renderAll();
  };
  renderAll();
})();
