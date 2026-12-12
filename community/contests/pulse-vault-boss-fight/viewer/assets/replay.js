(() => {
  "use strict";

  const $ = id => document.getElementById(id);
  const board = $("board");
  const ctx = board.getContext("2d");
  const beatCanvas = $("beat-canvas");
  const beatCtx = beatCanvas.getContext("2d");

  const BPM = 140;
  const BEAT_SEC = 60 / BPM;
  const UNIT = 64; // High-detail 64x64 logical pixel art coordinate space per tile!

  const ACCENT = getComputedStyle(document.documentElement).getPropertyValue("--accent").trim() || "#ffca66";
  const PARTNER_COL = "#64d8ff";

  const ACTION_CN = {
    UP:"↑ 上", DOWN:"↓ 下", LEFT:"← 左", RIGHT:"→ 右", WAIT:"WAIT（原地等待）",
    USE_FOOD:"吃食物 1", USE_FOOD_2:"吃食物 2",
    USE_ITEM:"使用道具 1", USE_ITEM_2:"使用道具 2", USE_BOMB:"放炸弹",
    THROW_LEFT:"← 投掷", THROW_RIGHT:"→ 投掷", THROW_UP:"↑ 投掷", THROW_DOWN:"↓ 投掷",
  };
  const GEAR_CN = {
    basic:"普通匕首", blade:"钛金匕首", fists:"徒手", spear:"长矛", whip:"长鞭", flail:"连枷",
    golden_lute:"黄金鲁特琴", armor:"皮甲", chainmail:"锁子甲", heavyplate:"重型板甲",
    apple:"苹果", cheese:"奶酪", chicken:"鸡肉", heart:"心之容器", backpack:"背包",
    scroll_fear:"恐惧卷轴", scroll_fireball:"火球卷轴", throwing_stars:"飞镖",
  };
  const TELEGRAPH_CN = {
    MALLET_RAISED:"举锤砸钟", RINGER_CHARGE:"冲锋蓄力", RINGER_CHARGING:"高速冲锋", RINGER_STUNNED:"撞锣眩晕",
    SUMMON:"召唤亡灵", PURPLE_BLAST:"暗紫爆震", ICE:"寒冰扇息", REVERSE:"方向反转",
    CROSS_FIRE:"十字烈焰瞄准", CROSS_FIRE_LOCKED:"十字烈焰引爆", DISSONANCE:"不协和音",
    DRAGON_BREATH:"红龙喷火前摇", ICE_BREATH:"蓝龙冰息前摇", OGRE_SMASH:"食人魔挥击前摇", MAGE_WIND:"法师引风",
  };
  const EV_CN = {
    GONG_STRUCK:"守钟人撞锣破防！", LUTE_PICKED_UP:"主角拾取黄金鲁特琴！",
    BELL_BROKEN:"大钟被撞碎", BELL_RUNG:"敲响大钟", BELL_WAVE_SPAWNED:"钟声召怪",
    FOOD_USED:"进食回血", PLAYER_DAMAGED:"受到伤害", DAMAGE_BLOCKED:"无敌格挡",
    ENEMY_DEFEATED:"击倒敌人", BUTTON_PAIR_ACTIVATED:"双人同步踩板",
    THROW:"投掷武器", WEAPON_PICKED_UP:"拾回武器", ITEM_USED:"使用道具",
    GONG_REVEALED:"金锣显现！", ICE_HIT:"寒冰冻结", FROZEN:"被冰冻", THAWED:"解冻",
    RINGER_STUNNED:"守钟人眩晕破防", RINGER_WOKE:"守钟人苏醒", RINGER_CHARGE:"守钟人冲锋",
    ENEMY_DAMAGED:"命中伤害", STAGE_SECTION_COLLAPSED:"舞台轰塌！", STAGE_BOMB_ARMED:"舞台炸弹点燃",
    SKILL:"首领/精英施法", CONDUCTOR_TELEPORT:"指挥家瞬移", DISSONANCE_WIND:"不协和狂风",
    DUET_FINALE:"指挥家二阶段降临！", ENTRY_ACTIVATED:"双人踏板开门", ENTRY_SEALED:"大厅封门",
    STAGE_CHANGED:"进入双人指挥家战！", REVERSE:"搭档方向反转", MAGE_WIND:"法师引风拉扯",
    ENEMY_CHARGE:"牛头人冲锋", ENEMY_STUNNED:"牛头人撞晕", ENEMY_BEHEADED:"骷髅断首狂奔",
    ENEMY_DISMOUNTED:"骑士坠马", ENEMY_SHIELD_BLOCKED:"护盾格挡", ENEMY_SHIELD_BROKEN:"护盾击碎",
    GRAB:"猴子抱人", GRAB_STRUGGLE:"被抱住时挣扎", GRAB_RELEASE:"挣脱猴子", FIELD_RESOLVED:"场域技能结算",
  };

  // --- Global State ---
  let data = null;
  let atlas = null;
  const heroImg = new Image();
  const heroCache = new Map();
  let step = 0;
  let playing = false;
  let rafId = null;
  let legendMode = false;
  let cachedTerrainKey = "";
  const terrainCanvas = document.createElement("canvas");
  const terrainCtx = terrainCanvas.getContext("2d");

  const playback = {
    lastPerf: 0,
    beatPhase: 0,
    heartPulse: 0,
    stageStartStep: 0,
    anchorPerf: 0,
    anchorAudio: null,
    anchorBeat: 0,
    speed: 1,
    hopT: 1,
    hopDur: 0.18,
    prevPlayers: new Map(),
    prevEnemies: new Map(),
    lunges: new Map(),
    particles: [],
    slashes: [],
    swings: [],
    teleports: [],
    throws: [],
    rings: [],
    shake: 0,
    rng: 1,
    intermission: null, // { targetStep, startPerf, durationSec, beatsTotal, bannerAfterSec, leadHpText, defeatedBoss }
  };

  // --- Audio Engine (140 BPM Original Retro Boss Synth + Optional Local OST + Gentle Authentic NecroDancer SFX) ---
  const audio = {
    enabled: true,
    sfxEnabled: true,
    volume: 0.62,
    sfxLevel: 0.34, // Gentle, non-intrusive SFX balance ("声音不用太大")
    ctx: null,
    master: null,
    musicGain: null,
    musicDuck: null,
    sfxGain: null,
    noiseBuf: null,
    buffers: { ringer: null, duet: null },
    names: { ringer: "", duet: "" },
    kit: null,
    foley: null,
    stopBand: null,
    ostSource: null,
    ostStage: null,
    sfxRaw: null,
    sfxBuffers: new Map(),
    sfxPromise: null,
    sfxReadyCount: 0,
    lastVoiceStep: -99,
  };

  function ensureAudio() {
    if (!audio.ctx) {
      const AC = window.AudioContext || window.webkitAudioContext;
      if (!AC) return null;
      audio.ctx = new AC();
      audio.master = audio.ctx.createGain();
      audio.musicGain = audio.ctx.createGain();
      audio.sfxGain = audio.ctx.createGain();
      audio.musicDuck = audio.ctx.createGain();
      audio.musicGain.connect(audio.musicDuck);
      audio.musicDuck.connect(audio.master);
      audio.sfxGain.connect(audio.master);
      audio.master.connect(audio.ctx.destination);
      const len = Math.ceil(audio.ctx.sampleRate * 0.61);
      const nb = audio.ctx.createBuffer(1, len, audio.ctx.sampleRate);
      const ch = nb.getChannelData(0);
      // Stationary noise lets each instrument shape its own attack, body and tail.
      let seed = 70231;
      for (let i = 0; i < len; i++) {
        seed = (Math.imul(seed, 1664525) + 1013904223) >>> 0;
        ch[i] = seed / 2147483648 - 1;
      }
      audio.noiseBuf = nb;
      applyVolume();
      void decodeEmbeddedSfx();
    }
    return audio.ctx;
  }

  function applyVolume() {
    if (audio.master) audio.master.gain.value = audio.volume;
    if (audio.musicGain) audio.musicGain.gain.value = audio.enabled ? 0.42 : 0;
    if (audio.sfxGain) audio.sfxGain.gain.value = audio.sfxEnabled ? audio.sfxLevel : 0;
    const btn = $("audio-toggle");
    if (btn) {
      btn.setAttribute("aria-pressed", String(audio.enabled));
      btn.textContent = audio.enabled ? "🔊 音乐" : "🔇 音乐";
    }
    const sbtn = $("sfx-toggle");
    if (sbtn) {
      sbtn.setAttribute("aria-pressed", String(audio.sfxEnabled));
      sbtn.textContent = audio.sfxEnabled ? "💥 音效" : "🔇 音效";
    }
  }

  function decodeEmbeddedSfx() {
    if (audio.sfxPromise) return audio.sfxPromise;
    if (!audio.ctx || !audio.sfxRaw) return Promise.resolve();
    const entries = Object.entries(audio.sfxRaw);
    audio.sfxPromise = Promise.all(entries.map(async ([key, b64]) => {
      if (typeof b64 !== "string" || !b64 || audio.sfxBuffers.has(key)) return;
      try {
        const bin = atob(b64);
        const bytes = new Uint8Array(bin.length);
        for (let i = 0; i < bin.length; i++) bytes[i] = bin.charCodeAt(i);
        const buf = await audio.ctx.decodeAudioData(bytes.buffer.slice(0));
        audio.sfxBuffers.set(key, buf);
        audio.sfxReadyCount = audio.sfxBuffers.size;
      } catch (err) {
        console.warn("SFX decode failed:", key, err);
      }
    })).then(() => { updateAudioBadge(); });
    return audio.sfxPromise;
  }

  function playSfxSample(key, gain = 0.42, jitterPitch = 0.03) {
    if (!audio.sfxEnabled || !audio.ctx || audio.ctx.state !== "running") return false;
    const buf = audio.sfxBuffers.get(key);
    if (!buf) return false;
    const src = audio.ctx.createBufferSource();
    const g = audio.ctx.createGain();
    src.buffer = buf;
    if (jitterPitch > 0) src.playbackRate.value = 1 + (Math.random() * 2 - 1) * jitterPitch;
    g.gain.value = gain;
    src.connect(g);
    g.connect(audio.sfxGain);
    src.start(0);
    return true;
  }

  function stopOst() {
    if (audio.stopBand) { audio.stopBand(); audio.stopBand = null; }
    if (audio.ostSource) {
      try { audio.ostSource.stop(); } catch {}
      try { audio.ostSource.disconnect(); } catch {}
      audio.ostSource = null;
      audio.ostStage = null;
    }
  }

  function midiHz(n) { return 440 * Math.pow(2, (n - 69) / 12); }

  // Events are [sixteenth-note offset, MIDI note, gate in sixteenths, velocity].
  // The two-bar themes return after a four-bar lift and a two-bar reduction.
  const BOSS_SCORES = {
    ringer: {
      roots: [38, 38, 34, 36, 38, 41, 34, 33, 43, 34, 38, 36, 43, 34, 33, 33],
      qualities: ["m","m","M","M","m","M","M","7","m","M","m","M","m","M","7","7"],
      phrases: [
        [[0,62,2.5,1],[3,65,1,.77],[5,67,1,.84],[6,65,1.7,.76],[9,62,2,.99],[12,60,1,.69],[14,62,1,.9]],
        [[0,62,2,1],[3,65,1,.78],[6,69,2.6,1],[10,67,1,.8],[12,65,1,.71],[14,60,1.7,.81]],
        [[0,65,4.5,1],[6,62,1,.77],[8,65,1,.72],[10,70,2,.98],[14,69,1,.67]],
        [[0,67,3.5,.96],[6,64,1,.77],[8,60,2,.92],[12,64,1.3,.78],[14,61,1.5,.72]],
        [[0,74,4.5,1],[6,72,2.5,.87],[10,69,1.5,.83],[12,65,2.5,.84]],
        [[0,69,2.6,.88],[4,72,2,.84],[7,69,1.6,.7],[10,77,4.8,1]],
        [[0,77,2.5,.97],[4,74,2.5,.88],[8,70,1.7,.89],[12,65,3,.76]],
        [[0,69,3.4,.96],[5,67,1,.76],[7,64,2.3,.82],[12,61,1.5,.89],[14,57,1,.74]],
        [[2,67,6.7,.92],[12,65,2,.67]], [[0,62,4.5,.85],[10,65,3,.76],[15,60,.8,.81]],
        [[0,62,2.5,1],[3,65,1,.77],[5,67,1,.84],[6,65,1.7,.76],[9,62,2,.99],[12,60,1,.69],[14,74,1,.94]],
        [[0,72,2.5,1],[3,67,1,.78],[6,64,2.7,.9],[10,67,1,.78],[12,72,3,.94]],
        [[0,70,4.4,.94],[6,69,1,.78],[8,67,2,.94],[11,70,1.7,.82],[14,74,1.7,.9]],
        [[0,77,4.9,1],[6,74,2,.9],[9,70,1.9,.77],[12,69,2.6,.84]],
        [[0,69,2.7,.98],[4,64,2,.8],[7,67,1.5,.82],[10,61,3,.93]],
        [[0,57,4.5,.91],[6,61,1.8,.83],[9,64,2,.84],[12,57,1,.78]],
      ],
      finale: [
        [[0,74,5.6,1],[7,72,1.3,.82],[9,69,1.9,.86],[12,77,3.4,1]],
        [[0,76,3,.92],[4,74,5.1,1],[11,69,1.8,.86],[14,67,1.5,.73]],
        [[0,65,4.5,1],[6,69,1.6,.81],[8,70,1.7,.85],[11,74,4.3,.96]],
        [[0,72,3.8,1],[6,67,1.7,.8],[9,64,1.8,.82],[12,69,3.5,.92]],
        [[0,74,5.6,1],[7,72,1.5,.82],[9,69,1.9,.86],[12,77,3.7,1]],
        [[0,76,3,.88],[4,77,5.2,1],[11,72,1.9,.84],[14,69,1.5,.82]],
        [[0,77,3.8,.96],[6,74,1.6,.82],[8,70,2.3,.9],[12,74,3.3,.92]],
        [[0,73,3.6,.95],[5,69,1.4,.8],[7,67,2.6,.89],[12,64,2,.86]],
        [[0,67,5.2,.92],[7,70,1.6,.85],[9,74,4.3,.95]],
        [[0,77,5.1,1],[8,74,2.3,.89],[12,70,2,.81],[15,72,.8,.72]],
        [[0,74,5.6,1],[7,72,1.3,.82],[9,69,1.9,.86],[12,77,3.4,1]],
        [[0,76,3,.92],[4,74,5.1,1],[11,67,2,.85],[14,64,1.6,.75]],
        [[0,67,3.3,.93],[5,70,1.5,.83],[8,74,6.4,1]],
        [[0,77,4.6,.96],[6,74,2,.87],[9,70,2,.83],[12,69,3.4,.91]],
        [[0,73,3.6,1],[6,69,2,.86],[9,67,1.6,.81],[12,64,2.8,.87]],
        [[0,69,3.5,.94],[5,64,1.6,.8],[8,61,2.6,.91],[11,57,.8,.81]],
      ],
    },
    duet: {
      roots: [42, 38, 45, 40, 42, 38, 35, 37, 38, 40, 42, 45, 35, 38, 37, 37],
      qualities: ["m","M","M","M","m","M","m","7","M","M","m","M","m","M","7","7"],
      phrases: [
        [[0,66,1.9,1],[3,69,1.15,.8],[6,73,2.7,1],[10,71,1.5,.83],[12,68,2.45,.94]],
        [[0,69,2.8,.97],[4,66,1.5,.8],[7,61,1.1,.73],[9,64,2.8,.95],[13,66,2,.86]],
        [[0,69,3.5,.86],[5,73,1.7,.91],[8,76,4.5,1],[14,73,1.6,.78]],
        [[0,71,4,.96],[6,68,2,.85],[10,64,2.8,.81],[14,65,1.7,.74]],
        [[0,66,2,1],[3,69,1.2,.86],[6,73,2.3,.99],[10,76,1.7,.92],[12,78,3.9,1]],
        [[0,76,4.6,1],[6,74,2.5,.84],[9,73,2.6,.95],[13,69,2.3,.77]],
        [[0,71,3.8,.96],[5,74,2.8,.88],[9,78,5.7,.98]],
        [[0,77,4.8,1],[7,73,1.8,.83],[10,71,2.4,.8],[13,68,1.9,.77]],
        [[0,66,6.4,.92],[10,69,4.8,.86]], [[0,71,4.5,.95],[6,68,2.2,.85],[11,71,3.4,.96]],
        [[0,66,1.9,1],[3,69,1.15,.8],[6,73,2.8,.97],[10,76,1.6,.9],[12,78,3.7,1]],
        [[0,81,4.9,1],[6,80,1.9,.81],[9,76,2.4,.88],[12,73,3,.92]],
        [[0,74,5.4,.95],[7,73,1.8,.86],[10,71,4.9,.94]],
        [[0,69,3.7,.91],[5,74,2.9,.93],[10,78,5,.99]],
        [[0,77,4.2,.97],[6,73,2.2,.83],[9,71,2,.87],[12,68,2.8,.92]],
        [[0,73,4.7,.95],[6,71,1.8,.85],[9,68,1.8,.84],[12,65,2.1,.91]],
      ],
      finale: [
        [[0,78,6.4,1],[8,76,2.2,.86],[12,73,3.6,.91]],
        [[0,81,5.8,1],[7,78,2.1,.87],[10,76,2,.82],[13,74,2.7,.90]],
        [[0,73,4.2,.87],[6,76,2.05,.85],[9,81,5.9,1]],
        [[0,80,4.9,1],[6,76,2.1,.91],[9,71,2.7,.85],[13,73,2.6,.92]],
        [[0,78,6.4,1],[8,76,2.2,.86],[12,73,3.6,.91]],
        [[0,81,5.8,1],[7,78,2.1,.87],[10,76,2,.82],[13,74,2.7,.90]],
        [[0,74,3.4,.9],[5,78,2,.86],[8,83,6.9,1]],
        [[0,80,4.3,.97],[6,77,2,.88],[9,73,2,.92],[12,71,2.5,.83]],
        [[0,69,4.5,.91],[6,74,2.5,.91],[10,78,5.5,.97]],
        [[0,76,4.0,.95],[6,71,2.2,.86],[9,73,5.6,.93]],
        [[0,78,6.4,1],[8,76,2.2,.86],[12,73,3.6,.91]],
        [[0,81,5.6,1],[7,80,1.9,.86],[10,76,1.9,.84],[13,73,2.5,.91]],
        [[0,74,3.8,.94],[5,78,2.4,.86],[9,83,6.2,1]],
        [[0,81,4.9,.95],[6,78,2.1,.9],[9,74,2.4,.83],[13,69,2.5,.84]],
        [[0,77,4.5,.98],[6,73,2.3,.89],[9,71,2.0,.84],[12,68,3.3,.91]],
        [[0,73,4.5,.92],[6,71,1.7,.82],[9,68,1.55,.85],[11,65,.8,.83]],
      ],
    },
  };

  function makeBossKit(ac) {
    const sr = ac.sampleRate;
    const tau = 2 * Math.PI;
    let seed = 20261211;
    function noise() {
      seed = (Math.imul(1664525, seed) + 1013904223) >>> 0;
      return seed / 2147483648 - 1;
    }
    function sample(seconds, generator, rate = sr) {
      const wav = ac.createBuffer(1, Math.ceil(rate * seconds), rate);
      const channel = wav.getChannelData(0);
      for (let i = 0; i < channel.length; i++) channel[i] = generator(i / rate);
      return wav;
    }
    function bandNoise(hzLow, hzHigh) {
      const a = 1 - Math.exp(-tau * hzLow / sr), b = 1 - Math.exp(-tau * hzHigh / sr);
      let low = 0, high = 0;
      return () => {
        const white = noise();
        high += b * (white - high);
        low += a * (high - low);
        return high - low;
      };
    }
    const wires = bandNoise(980, 8500), metal = bandNoise(5300, 11200);
    const beater = bandNoise(420, 3400), cymbal = bandNoise(3800, 9800);
    const kick = sample(0.32, t => Math.min(1, t * 820) * (
      0.87 * Math.sin(tau * (47*t + 107*.023*(1-Math.exp(-t/.023)))) * Math.exp(-t/.075) +
      0.19 * Math.sin(tau * 105*t) * Math.exp(-t/.039) +
      0.27 * Math.sin(tau * 144*t) * Math.exp(-t/.030) + 0.39 * beater() * Math.exp(-t/.009)));
    const snare = sample(0.27, t => Math.min(1, t * 720) * (
      0.42 * Math.sin(tau*(175*t + 1.1*(1-Math.exp(-t/.022)))) * Math.exp(-t/.045) +
      0.16 * Math.sin(tau*328*t) * Math.exp(-t/.025) + 1.25 * wires() * Math.exp(-t/.066)));
    const hat = sample(0.22, t => Math.min(1, t * 1200) * (
      1.55 * metal() + .13 * Math.sin(tau*4271*t)*Math.sin(tau*6389*t)) * Math.exp(-t/.055));
    const tom = sample(0.39, t => Math.min(1, t * 730) * (
      .82 * Math.sin(tau*(82*t + 1.35*(1-Math.exp(-t/.042)))) * Math.exp(-t/.11) +
      .21 * Math.sin(tau*156*t) * Math.exp(-t/.054)));
    const crash = sample(0.65, t => Math.min(1, t * 220) * (
      1.26*cymbal() + .12*Math.sin(tau*3247*t)*Math.sin(tau*5371*t)) * Math.exp(-t/.17));

    // Independently picked strings feed an asymmetric overdrive and a
    // cabinet filter. Pick position and drive differ between the two takes.
    const guitars = new Map(), sineSize = 2048;
    const sine = Float32Array.from({length:sineSize+1},(_,i)=>Math.sin(tau*i/sineSize));
    function guitar(note, take = 0) {
      const key = note*2 + take;
      if (guitars.has(key)) return guitars.get(key);
      const freq = midiHz(note), rate = 24000;
      const position = take ? .081 : .139;
      const partials = Array.from({length:10}, (_,i) => {
        const n = i+1;
        const amplitude = Math.sin(Math.PI*n*position) / Math.pow(n,.77);
        const step = sineSize*freq/rate*n;
        return {
          amplitude, step, stiff:step*n*n*.000058,
          phase:(take ? n*.39 : n*.14)*sineSize/tau,
          decay:Math.exp(-(2.2+n*.38)/rate),
        };
      });
      let pickup = 0, cabinet = 0, body = 0, pick = 0;
      const wav = sample(1.28, t => {
        const bend = 1 + .004*Math.exp(-t/.042) + .0038*Math.sin(tau*5.7*t)*Math.min(1,t*4.5);
        let string = 0;
        for (const p of partials) {
          p.phase += p.step*bend + p.stiff;
          const whole = Math.floor(p.phase);
          const index = whole & (sineSize-1);
          const wave = sine[index]+(p.phase-whole)*(sine[index+1]-sine[index]);
          string += p.amplitude*wave;
          p.amplitude *= p.decay;
        }
        pickup += .041*(string-pickup);
        pick += .39*(noise()-pick);
        const drive = (take ? 8.1 : 7.3)*(string-.62*pickup) + .78*pick*Math.exp(-t/.017);
        const distortion = Math.tanh(drive + .15*Math.abs(drive));
        cabinet += .56*(distortion-cabinet);
        body += .038*(cabinet-body);
        return .62*(cabinet-.72*body)*Math.min(1,t*560)*Math.exp(-t*1.07);
      },rate);
      guitars.set(key,wav);
      return wav;
    }

    // Harmonic profiles approximate the body of each instrument. A short
    // filter envelope supplies bow pressure or the brighter beginning of a note.
    const profiles = {
      bass:[1,.37,.22,.12,.07,.047,.027],
      staccato:[1,.46,.48,.22,.13,.2,.1,.085,.11,.045,.045,.02],
      strings:[.53,.74,.52,.39,.27,.28,.14,.17,.095,.052,.046,.035,.022],
      horn:[.80,.92,.53,.48,.30,.15,.09,.057,.04],
      pizz:[1,.63,.32,.34,.22,.11,.071,.027],
    };
    const waves = Object.fromEntries(Object.entries(profiles).map(([name, levels]) => {
      const sine = Float32Array.from([0,...levels],(level,i)=>level*Math.cos(i*.37));
      const cosine = Float32Array.from([0,...levels],(level,i)=>level*Math.sin(i*.37));
      return [name,ac.createPeriodicWave(cosine,sine)];
    }));
    return { kick, snare, hat, tom, crash, guitar, waves };
  }

  function bossBand(ac, destination, kit) {
    const bus = ac.createGain(), glue = ac.createDynamicsCompressor();
    glue.threshold.value = -10; glue.knee.value = 9;
    glue.ratio.value = 2.8; glue.attack.value = .008; glue.release.value = .115;
    bus.connect(glue); glue.connect(destination);
    const room = ac.createBiquadFilter();
    room.type = "lowpass"; room.frequency.value = 1930; room.Q.value = .16;
    function pan(position, roomSend = 0) {
      const node = ac.createStereoPanner();
      node.pan.value = position; node.connect(bus);
      if (roomSend) {
        const send = ac.createGain();
        send.gain.value = roomSend; node.connect(send); send.connect(room);
      }
      return node;
    }
    // Quiet early reflections behind the players, with no accumulating feedback.
    for (const [seconds, position, level] of [
      [.024,.68,.28],[.039,-.67,.27],[.066,.38,.19],[.091,-.38,.17],
      [.128,.56,.10],[.157,-.46,.083],[.195,.29,.069],[.246,-.29,.047],
    ]) {
      const delay = ac.createDelay(.27), reflection = ac.createGain();
      delay.delayTime.value = seconds; reflection.gain.value = level;
      room.connect(delay); delay.connect(reflection); reflection.connect(pan(position));
    }
    const guitarL = pan(-.58,.10), guitarR = pan(.61,.10);
    const guitarLead = pan(-.25,.23), guitarDouble = pan(.31,.23);
    const guitarDelay = ac.createDelay(.4), guitarDelayColor = ac.createBiquadFilter(), guitarDelayWet = ac.createGain();
    guitarDelay.delayTime.value = BEAT_SEC*.75;
    guitarDelayColor.type = "lowpass"; guitarDelayColor.frequency.value = 1750; guitarDelayColor.Q.value = .13;
    guitarDelayWet.gain.value = .15;
    guitarLead.connect(guitarDelay); guitarDelay.connect(guitarDelayColor);
    guitarDelayColor.connect(guitarDelayWet); guitarDelayWet.connect(guitarDouble);
    const highStrings = pan(-.49,.34), lowStrings = pan(.50,.31), concertLead = pan(-.40,.47);
    const concertDouble = pan(.41,.46), violas = pan(.05,.49), brass = pan(.16,.38), pizz = pan(.57,.27);
    const drumL = pan(-.30,.12), drumR = pan(.32,.12), snare = pan(.01,.15);

    function hit(buffer,time,duration,level,out=bus,tuning=1,slide=1) {
      const source = ac.createBufferSource(), env = ac.createGain();
      source.buffer = buffer;
      source.playbackRate.setValueAtTime(tuning*slide,time);
      if (slide !== 1) source.playbackRate.exponentialRampToValueAtTime(tuning,time+Math.min(.082,duration*.45));
      const end = time + Math.min(buffer.duration/tuning, duration);
      env.gain.setValueAtTime(level,time);
      env.gain.setValueAtTime(level,Math.max(time,end-.023));
      env.gain.linearRampToValueAtTime(0,end);
      source.connect(env); env.connect(out); source.start(time); source.stop(end);
    }

    const shapes = {
      bass:[.007,.035,.60,420,.43],
      staccato:[.020,.066,.48,2060,.56],
      strings:[.066,.153,.76,2590,.72],
      horn:[.026,.108,.57,1550,.56],
      pizz:[.007,.056,.12,2310,.44],
    };
    function voice(name,note,time,duration,level,out=bus,cents=0,pressure=1) {
      const osc = ac.createOscillator(), color = ac.createBiquadFilter(), env = ac.createGain();
      const [attack,release,hold,cutoff,darker] = shapes[name];
      const freq = midiHz(note);
      const end = time+duration, onset = time+Math.min(attack*pressure,duration*.44);
      if (name === "strings" && duration > .25) {
        const vibrato = ac.createOscillator(), depth = ac.createGain();
        vibrato.frequency.value = 5.3 + cents*.035;
        depth.gain.setValueAtTime(0,time+.045);
        depth.gain.linearRampToValueAtTime(14*pressure,time+Math.min(.31,duration*.85));
        vibrato.connect(depth); depth.connect(osc.detune);
        vibrato.start(time); vibrato.stop(end+release+.004);
      }
      const peak = Math.max(freq*2.3,cutoff), tail = Math.max(freq*1.5,peak*darker);
      osc.setPeriodicWave(kit.waves[name]);
      osc.frequency.value = freq;
      osc.detune.value = cents;
      color.type = "lowpass"; color.Q.value = .42;
      color.frequency.setValueAtTime(peak,time);
      color.frequency.exponentialRampToValueAtTime(tail,Math.min(end,onset+.11));
      env.gain.setValueAtTime(0,time);
      env.gain.linearRampToValueAtTime(level,onset);
      env.gain.exponentialRampToValueAtTime(level*hold,end);
      env.gain.exponentialRampToValueAtTime(.0001,end+release);
      osc.connect(color); color.connect(env); env.connect(out);
      osc.start(time); osc.stop(end+release+.004);
    }

    // [subdivision, interval above bass root, gate, accent]. Guitar and bass
    // meet on key accents. Offbeats and the fifth answer the low downbeat.
    const rockBass = [
      [[0,0,2.5,1],[3,12,1,.64],[5,0,.85,.76],[6,7,1.1,.72],[8,0,2,1],[11,12,.9,.68],[14,0,1.7,.84]],
      [[0,0,2.5,1],[3,12,1,.71],[6,0,1.6,.86],[8,0,2,1],[11,7,1,.79],[13,12,.9,.65],[15,-1,.8,.77]],
    ];
    const danceBass = [
      [[0,0,2.2,1],[3,12,.8,.60],[6,0,1.55,.88],[8,0,1.9,1],[11,7,.85,.65],[14,12,1.1,.64]],
      [[0,0,2.3,1],[3,7,.8,.59],[6,12,1.25,.69],[8,0,2,1],[12,0,1.4,.85],[15,-1,.8,.66]],
    ];

    function beat(stage,index,time,sec,finale) {
      const ringer = stage === "ringer", chart = BOSS_SCORES[ringer ? "ringer" : "duet"];
      const bar = Math.floor(index/4)%chart.roots.length, pulse = index%4;
      const root = chart.roots[bar], quality = chart.qualities[bar];
      const third = quality === "m" ? 3 : 4;
      const backbeat = pulse === 1 || pulse === 3;
      const reduced = bar === 8 || bar === 9;
      const refrain = (bar >= 4 && bar < 8) || (bar >= 10 && bar < 15);
      const rest = bar === 15 && pulse === 3;
      const when = fraction => time+fraction*sec;
      const each = (events,play) => {
        for (const [step,note,gate,accent] of events) {
          const offset = step-pulse*4;
          if (offset >= 0 && offset < 4) play(note,when(offset*.25),gate*sec*.25,accent,step);
        }
      };

      hit(kit.kick,time,.30,backbeat ? .56 : .76,bus,ringer ? .94 : 1.05);
      if (backbeat) hit(kit.snare,time+.007,.24,ringer ? .58 : .55,snare,ringer ? .95 : 1.06);
      if (!rest) {
        const openHat = !reduced && (pulse === 3 || (ringer && finale && pulse === 1));
        hit(kit.hat,when(.51),openHat ? .19 : .062,ringer ? (openHat ? .46 : .34) : .29,drumR);
      }
      if (!reduced && !rest) {
        hit(kit.hat,time,.048,pulse%2 ? .13 : .19,drumL,1.12);
        if (finale || pulse === 1) hit(kit.hat,when(.76),.038,finale ? .22 : .13,drumL,1.18);
        if (finale && backbeat) hit(kit.snare,when(.25),.055,.22,drumR,1.14);
      }
      if (pulse === 0 && (bar === 4 || bar === 10 || (finale && bar%4 === 0))) {
        hit(kit.crash,time,.58,finale ? .38 : .24,drumL);
      }
      if (finale && !rest && (pulse === 0 || pulse === 2)) {
        hit(kit.kick,when(.75),.135,.39,bus,1.09);
        hit(kit.hat,when(.25),.042,.19,drumL,1.17);
      }
      if (pulse === 3 && (bar%4 === 3 || (finale && bar%4 === 1))) {
        if (finale) hit(kit.snare,when(.25),.085,.36,drumR,1.17);
        hit(kit.tom,when(.50),.17,finale ? .54 : .37,drumL,1.30);
        hit(kit.tom,when(.75),.23,finale ? .60 : .46,drumR,.89);
        if (ringer && finale && (bar === 7 || bar === 15)) {
          hit(kit.snare,when(.375),.052,.27,snare,1.10);
          hit(kit.tom,when(.875),.16,.44,bus,.73);
        }
      }
      if (rest) return;

      const bass = ringer ? rockBass : danceBass;
      const next = chart.roots[(bar+1)%chart.roots.length];
      each(reduced ? [[0,0,3,1],[4,0,2.5,.8],[8,0,3,1],[12,0,2.5,.82]] : bass[bar%2],
        (interval,t,dur,accent,step) => {
          const pitch = step === 15 ? next+interval : root+interval;
          const amp = (ringer ? .37 : .34)*accent*(reduced ? .82 : 1);
          // A short gap between kick and bass preserves the attack.
          voice("bass",pitch,t+.014,dur,amp);
        });

      if (ringer) {
        const chops = reduced ? [[0,0,3.7,.78],[8,0,2.3,.7]]
          : bar%2 ? [[0,0,2.5,1],[3,0,.8,.57],[6,0,1.2,.86],[9,0,1,.69],[12,0,.8,.68],[14,0,1.35,.85]]
          : [[0,0,2.35,1],[3,0,.8,.62],[5,0,.73,.64],[8,0,2.8,.98],[11,0,.9,.66],[14,0,1.4,.85]];
        each(chops,(_,t,dur,accent) => {
          hit(kit.guitar(root+12),t,dur,.31*accent,guitarL,.998);
          hit(kit.guitar(root+19,1),t+.011,dur,.25*accent,guitarR,1.002);
          if (finale) hit(kit.guitar(root+24,1),t+.016,dur,.089*accent,guitarR);
        });
        each((finale ? chart.finale : chart.phrases)[bar],(note,t,dur,accent) => {
          const ringing = dur > sec*.88;
          const slide = ringing || (finale && accent >= .97) ? .947 : 1;
          const leadLevel = finale ? .54 : .62;
          const doubleLevel = ringing ? (finale ? .31 : .36) : (finale ? .235 : .27);
          hit(kit.guitar(note),t,dur,leadLevel*accent,guitarLead,.997,slide);
          hit(kit.guitar(note,1),t+.016,dur*.94,doubleLevel*accent,guitarDouble,1.003,slide);
          if (ringing && (refrain || finale)) hit(kit.guitar(note-12,1),t+.025,dur*.84,.13*accent,guitarR);
        });
      } else {
        const chord = [root+12+third,root+19,root+24];
        const lowerBow = reduced ? [[0,0,2.2,.78],[8,1,2.4,.89]] : bar%2
          ? [[0,0,1.1,1],[2,1,1,.65],[5,2,.96,.84],[8,0,1.2,.94],[10,1,1,.68],[13,2,1.1,.92]]
          : [[0,0,1.2,1],[2,1,1,.72],[4,2,1,.78],[7,1,.8,.83],[8,0,1.35,.96],[11,1,.9,.70],[14,2,1,.85]];
        each(lowerBow,(tone,t,dur,accent) => {
          const bow = finale ? accent : Math.pow(accent,2)*1.08;
          voice("staccato",chord[tone],t,dur,.21*bow,lowStrings,-5);
          voice("staccato",tone === 2 ? chord[0]+12 : chord[tone]+12,t+.011,dur,.116*bow,highStrings,6);
        });
        if (!reduced || finale) each([[2,0,.75,.72],[5,1,.85,.77],[7,2,.95,.86],[10,0,.8,.64],[13,1,.85,.79],[15,2,.94,.87]],
          (tone,t,dur,accent) => voice("pizz",chord[tone]+12,t+.008,dur,.106*accent,pizz,2));
        if (refrain && (pulse === 0 || (finale && pulse === 2))) {
          voice("strings",chord[0],time+.033,sec*1.72,.095,lowStrings,7);
          voice("strings",chord[1],time+.047,sec*1.68,.080,highStrings,-9);
        }
        if ((pulse === 3 && bar%2) || (pulse === 2 && (bar === 0 || finale))) {
          voice("horn",root+7,when(.07),sec*.28,.25,brass,-3);
          voice("horn",root+12,when(.093),sec*.26,.15,lowStrings,4);
          voice("horn",root+12+third,when(.55),sec*.32,.23,brass,3);
          voice("horn",root+(quality === "7" ? 22 : 19),when(.57),sec*.30,.16,highStrings,-5);
        }
        each((finale ? chart.finale : chart.phrases)[bar],(note,t,dur,accent) => {
          const long = dur > sec*.65;
          voice(long ? "strings" : "staccato",note,t,dur,.27*accent,concertLead,-7,.88);
          voice("strings",note,t+.013,dur*.96,.203*accent,concertDouble,8,1.19);
          voice("strings",note-12,t+.031,dur*.94,(finale ? .21 : .155)*accent,violas,2,1.34);
          if (long && (refrain || finale)) {
            voice("strings",note,t+.039,dur*.88,.14*accent,highStrings,-16,1.58);
            voice("horn",note-12,t+.05,dur*.90,.11*accent,brass,-4);
          }
        });
      }
    }

    function stop() {
      const now = ac.currentTime;
      bus.gain.setValueAtTime(1,now); bus.gain.linearRampToValueAtTime(0,now+.017);
      setTimeout(()=>glue.disconnect(),45);
    }
    return {beat,stop};
  }

  // Schedule on the audio clock. At 2x/4x a musical beat spans two/four
  // simulation beats, keeping the instruments in tune and the accents aligned.
  function startBossMusic(stage, localBeat, rate) {
    const ac=audio.ctx;
    if (!audio.enabled || rate>4 || !ac || ac.state!=="running") return;
    audio.kit ??= makeBossKit(ac);
    const band = bossBand(ac,audio.musicGain,audio.kit);
    const stride=Math.max(1,rate);
    const sec=BEAT_SEC*stride/rate, position=localBeat/stride;
    let index=Math.ceil(position);
    const origin=playback.anchorAudio-position*sec;
    function schedule() {
      const now=ac.currentTime;
      index=Math.max(index,Math.ceil((now-origin-0.045)/sec));
      while (origin+index*sec<now+0.12) {
        const idx=playback.stageStartStep+index*stride;
        const frame=data.frames[Math.min(data.frames.length-1,idx)];
        if (!frame || frame.stage!==stage || frame.type==="result") break;
        band.beat(stage,index,Math.max(now,origin+index*sec),sec,frame.phase===2);
        index++;
      }
    }
    schedule();
    const timer=setInterval(schedule,35);
    audio.stopBand=()=>{ clearInterval(timer); band.stop(); };
  }

  function startOst(stage, localBeat, rate) {
    stopOst();
    if (!audio.enabled || !audio.ctx || audio.ctx.state !== "running") return false;
    const buf = audio.buffers[stage];
    if (!buf) return false;
    const src = audio.ctx.createBufferSource();
    src.buffer = buf;
    src.loop = true;
    src.playbackRate.value = Math.min(4, Math.max(0.25, rate));
    src.connect(audio.musicGain);
    const sec = (localBeat * BEAT_SEC) % buf.duration;
    try { src.start(0, Math.max(0, sec)); } catch { return false; }
    audio.ostSource = src;
    audio.ostStage = stage;
    return true;
  }

  // Physical-modeling acoustic foley sampler (100% original, zero copyrighted recordings!).
  // Pre-bakes high-fidelity 44.1kHz PCM AudioBuffers on first audio unlock using modal synthesis,
  // nonlinear plate bloom (gong), Karplus-Strong plucked strings (lute), and multi-body fracture impacts.
  function makeFoleyKit(ac) {
    const sr = ac.sampleRate;
    const tau = 2 * Math.PI;
    let seed = 13372026;
    const rand = () => {
      seed = (Math.imul(1664525, seed) + 1013904223) >>> 0;
      return seed / 2147483648 - 1;
    };
    const u01 = () => (rand() + 1) * 0.5;

    function bake(seconds, fn, tailReverb = 0) {
      const len = Math.max(64, Math.ceil(sr * seconds));
      const buf = new Float32Array(len);
      fn(buf, sr, len);
      // Subtle stone-dungeon early reflections for natural acoustic depth (zero "dry synth" feel)
      if (tailReverb > 0) {
        const taps = [
          [Math.round(sr * 0.019), 0.24 * tailReverb],
          [Math.round(sr * 0.037), -0.18 * tailReverb],
          [Math.round(sr * 0.061), 0.14 * tailReverb],
          [Math.round(sr * 0.097), -0.10 * tailReverb],
          [Math.round(sr * 0.143), 0.07 * tailReverb],
        ];
        const wet = new Float32Array(len);
        for (let i = 0; i < len; i++) {
          let s = buf[i];
          for (let k = 0; k < taps.length; k++) {
            const j = i - taps[k][0];
            if (j >= 0) s += buf[j] * taps[k][1];
          }
          wet[i] = s;
        }
        buf.set(wet);
      }
      // Normalize peaks softly with warm saturation so acoustic hits punch without clipping
      let peak = 0;
      for (let i = 0; i < len; i++) {
        const a = Math.abs(buf[i]);
        if (a > peak) peak = a;
      }
      const norm = peak > 0.001 ? Math.min(4.0, 0.88 / peak) : 1;
      const ab = ac.createBuffer(1, len, sr);
      const ch = ab.getChannelData(0);
      for (let i = 0; i < len; i++) ch[i] = Math.tanh(buf[i] * norm * 1.15);
      return ab;
    }

    // Add a damped resonant mode (sine with optional pitch drop & stereo beating pair)
    function addMode(buf, startSec, freq0, freq1, amp, decaySec, attackSec = 0.002, beatHz = 0, phase = 0) {
      const i0 = Math.max(0, Math.floor(startSec * sr));
      const maxLen = Math.min(buf.length - i0, Math.ceil((decaySec * 5.2 + attackSec) * sr));
      let ph1 = phase, ph2 = phase + 1.3;
      for (let k = 0; k < maxLen; k++) {
        const t = k / sr;
        const env = (t < attackSec ? t / attackSec : 1) * Math.exp(-t / decaySec);
        if (t >= attackSec && env < 0.0003) break;
        const f = freq1 === freq0 ? freq0 : freq1 + (freq0 - freq1) * Math.exp(-t / Math.max(0.03, decaySec * 0.45));
        ph1 += tau * f / sr;
        if (beatHz > 0) {
          ph2 += tau * (f + beatHz) / sr;
          buf[i0 + k] += (0.58 * Math.sin(ph1) + 0.42 * Math.sin(ph2)) * amp * env;
        } else {
          buf[i0 + k] += Math.sin(ph1) * amp * env;
        }
      }
    }

    // Add unconditionally-stable 2-stage 1-pole cascaded bandpass noise burst (NEVER diverges at any frequency!)
    function addNoise(buf, startSec, durSec, amp, fStart, fEnd, q = 1.2, attackSec = 0.003, decayRatio = 0.45) {
      const i0 = Math.max(0, Math.floor(startSec * sr));
      const n = Math.min(buf.length - i0, Math.ceil(durSec * sr));
      let lp1 = 0, hp1 = 0, lp2 = 0, hp2 = 0;
      const qClamped = Math.max(0.55, Math.min(6.0, q));
      for (let k = 0; k < n; k++) {
        const t = k / sr;
        const u = t / Math.max(0.001, durSec);
        const fc = Math.min(sr * 0.40, Math.max(40, fStart * Math.pow(fEnd / Math.max(25, fStart), u)));
        const halfBw = fc / (2 * qClamped);
        const fLo = Math.max(22, fc - halfBw);
        const fHi = Math.min(sr * 0.44, fc + halfBw);
        const aLo = 1 - Math.exp(-tau * fLo / sr);
        const aHi = 1 - Math.exp(-tau * fHi / sr);
        const x = rand();
        lp1 += aHi * (x - lp1);
        hp1 += aLo * (lp1 - hp1);
        const s1 = lp1 - hp1;
        lp2 += aHi * (s1 - lp2);
        hp2 += aLo * (lp2 - hp2);
        const out = (lp2 - hp2) * (1.2 + qClamped * 0.35);
        const atk = t < attackSec ? t / attackSec : 1;
        const env = atk * Math.exp(-u / Math.max(0.08, decayRatio));
        buf[i0 + k] += out * amp * env;
      }
    }

    // Add Karplus-Strong wooden-body plucked lute/harp string! (reverse=true creates dreamy backwards swell!)
    function addPluck(buf, startSec, freq, amp, durSec = 0.95, bright = 0.496, reverse = false) {
      const i0 = Math.max(0, Math.floor(startSec * sr));
      const n = Math.min(buf.length - i0, Math.ceil(durSec * sr));
      const period = Math.max(4, Math.round(sr / freq));
      const ring = new Float32Array(period);
      for (let i = 0; i < period; i++) ring[i] = rand();
      // Pick-position comb filter for warm lute timbre
      const pick = Math.max(1, Math.floor(period * 0.22));
      const orig = ring.slice();
      for (let i = 0; i < period; i++) ring[i] = (ring[i] - 0.55 * orig[(i + pick) % period]);
      const tmp = new Float32Array(n);
      let prev = 0;
      for (let k = 0; k < n; k++) {
        const idx = k % period;
        const cur = ring[idx];
        const next = ring[(idx + 1) % period];
        ring[idx] = bright * (cur + next);
        // Gentle wooden soundboard resonance body smoothing
        prev = prev * 0.18 + cur * 0.82;
        const t = k / sr;
        const env = Math.min(1, t * 480) * Math.exp(-t / (durSec * 0.42));
        tmp[k] = prev * amp * env;
      }
      if (reverse) {
        for (let k = 0; k < n; k++) {
          const fadeOut = k > n - Math.ceil(sr * 0.015) ? (n - k) / Math.ceil(sr * 0.015) : 1;
          buf[i0 + k] += tmp[n - 1 - k] * fadeOut;
        }
      } else {
        for (let k = 0; k < n; k++) buf[i0 + k] += tmp[k];
      }
    }

    // Add realistic turbulent flame body + ignition flash + organic crackling sparks (NEVER sounds like wind/hairdryer!)
    function addFlame(buf, startSec, durSec, opts = {}) {
      const {
        amp = 1.0,
        whooshAmp = 1.0,     // Low-mid roaring flame body (120-650Hz)
        lickAmp = 0.62,      // Hot flickering upper-mid flame tongues (700-2200Hz)
        boomAmp = 0.85,      // Initial combustion pressure "WHOOMP!"
        crackleCount = 22,   // Sharp random ember pops & crackles
        crackleAmp = 0.72,
        flickerRate = 14,    // Irregular flame lapping speed (Hz)
        attackSec = 0.012,
        blastDrive = 1.8,    // Warm nonlinear combustion crunch on ignition
      } = opts;
      const i0 = Math.max(0, Math.floor(startSec * sr));
      const n = Math.min(buf.length - i0, Math.ceil(durSec * sr));
      // Filter states for dark red-noise roar, mid flame lick, and turbulent low-frequency LFO
      let r1 = 0, r2 = 0, rHp = 0;
      let m1 = 0, m2 = 0, mHp = 0;
      let turb1 = 0, turb2 = 0, turb3 = 0;
      let phBoom = 0;
      const aTurb1 = 1 - Math.exp(-tau * (flickerRate * 0.65) / sr);
      const aTurb2 = 1 - Math.exp(-tau * (flickerRate * 1.45) / sr);
      const aTurb3 = 1 - Math.exp(-tau * (flickerRate * 2.6) / sr);

      for (let k = 0; k < n; k++) {
        const t = k / sr;
        const u = t / Math.max(0.001, durSec);
        // Generate organic irregular flame-tongue modulation (multi-rate filtered random walk, never periodic!)
        const rx = rand();
        turb1 += aTurb1 * (rx - turb1);
        turb2 += aTurb2 * (rand() - turb2);
        turb3 += aTurb3 * (rand() - turb3);
        const modLow = 0.58 + 0.95 * Math.min(1.2, Math.max(-0.48, turb1 * 4.8 + turb2 * 2.4));
        const modMid = 0.42 + 1.15 * Math.min(1.3, Math.max(-0.40, turb2 * 5.2 + turb3 * 3.1));

        // Swept flame-body low-mid filter: starts bright & explosive on ignition, cools downward as flames roll out
        const fRoarHi = Math.max(240, 720 * Math.pow(0.42, u) * (0.82 + 0.36 * modLow));
        const fRoarLo = 58;
        const aRoarHi = 1 - Math.exp(-tau * fRoarHi / sr);
        const aRoarLo = 1 - Math.exp(-tau * fRoarLo / sr);
        const w1 = rand();
        r1 += aRoarHi * (w1 - r1);
        r2 += aRoarHi * (r1 - r2); // 2-pole steep rolloff kills hairdryer hiss!
        rHp += aRoarLo * (r2 - rHp);
        const roar = (r2 - rHp) * 3.8 * modLow;

        // Searing flame-tongue layer (700-2300Hz, heavily choppy & flickering)
        const fMidHi = Math.max(620, 2350 * Math.pow(0.36, u));
        const fMidLo = Math.max(260, 680 * Math.pow(0.58, u));
        const aMidHi = 1 - Math.exp(-tau * fMidHi / sr);
        const aMidLo = 1 - Math.exp(-tau * fMidLo / sr);
        const w2 = rand();
        m1 += aMidHi * (w2 - m1);
        m2 += aMidHi * (m1 - m2);
        mHp += aMidLo * (m2 - mHp);
        const lick = (m2 - mHp) * 2.4 * modMid;

        // Combustion pressure blast ("WHOOMP!") during first ~140ms
        let boom = 0;
        if (boomAmp > 0 && t < 0.28) {
          const fb = 34 + 98 * Math.exp(-t / 0.038);
          phBoom += tau * fb / sr;
          const bEnv = (t < 0.003 ? t / 0.003 : 1) * Math.exp(-t / 0.072);
          // Warm saturated pressure wave + sub-crackle push
          boom = Math.tanh((Math.sin(phBoom) * 1.1 + r2 * 2.6) * blastDrive) * bEnv * boomAmp;
        }

        // Sharp explosive onset + billowing sustain + warm rolling tail
        const atk = t < attackSec ? Math.pow(t / attackSec, 0.55) : 1;
        const bodyEnv = atk * Math.exp(-Math.pow(u, 1.35) * 2.55);
        const raw = (roar * whooshAmp + lick * lickAmp) * bodyEnv + boom;
        buf[i0 + k] += Math.tanh(raw * 1.18) * amp;
      }

      // Authentic crisp fire crackles & popping embers (instantaneous micro-transients!)
      for (let c = 0; c < crackleCount; c++) {
        const uPos = Math.pow(u01(), 1.25); // More dense near ignition, trailing sparks at the end
        const ct = startSec + 0.008 + uPos * Math.max(0.05, durSec - 0.045);
        const ci0 = Math.max(0, Math.floor(ct * sr));
        const cLen = Math.min(buf.length - ci0, Math.floor((0.0022 + u01() * 0.0055) * sr));
        const cGain = crackleAmp * amp * (0.28 + 0.72 * Math.pow(u01(), 1.8)) * (1.0 - 0.45 * uPos);
        const cf = 2400 + u01() * 5200;
        const aC = 1 - Math.exp(-tau * cf / sr);
        let hpC = 0;
        for (let j = 0; j < cLen; j++) {
          const x = rand();
          hpC += aC * (x - hpC);
          const snap = (x - hpC) * Math.exp(-j / (cLen * 0.28));
          buf[ci0 + j] += snap * cGain * 1.65;
        }
      }
    }

    function addBellClapper(buf, brightness) {
      addMode(buf, 0, 1860 * brightness, 1440 * brightness, 0.67, 0.044, 0.0008, 11);
      addMode(buf, 0.001, 3100 * brightness, 2180 * brightness, 0.32, 0.027, 0.0007, 17);
    }

    function addBellBody(buf, pitch, sustain, brightness = 1) {
      const partials = [
        [0.500, 0.31, 0.72, 0.7], [1.000, 0.85, 0.62, 1.2], [1.188, 0.58, 0.48, 1.9],
        [1.500, 0.40, 0.38, 1.5], [2.000, 0.94, 0.42, 2.4], [2.514, 0.43, 0.25, 3.1],
        [2.996, 0.39, 0.24, 3.8], [3.990, 0.32, 0.16, 4.6], [5.410, 0.24, 0.085, 0],
      ];
      const tailStart = Math.floor(buf.length * 0.83);
      for (const [ratio, amp, decay, beat] of partials) {
        const weight = ratio >= 2 ? brightness : 1;
        addMode(buf, 0, pitch * ratio, pitch * ratio * 0.998, amp * weight, decay * sustain, 0.002, beat, u01() * tau);
      }
      for (let i = tailStart; i < buf.length; i++) buf[i] *= (buf.length - i - 1) / (buf.length - tailStart);
    }

    // A sharp iron clapper opens into the steady bronze modes of a player strike.
    const bell = bake(1.42, buf => {
      addNoise(buf, 0, 0.026, 0.66, 4200, 1800, 2.2, 0.0004, 0.30);
      addBellClapper(buf, 1.08);
      addBellBody(buf, 329.63, 0.90);
    }, 0.44);

    // The bell rings on contact, then its pitch falls as the cracked metal scatters.
    const bellBreak = bake(1.45, buf => {
      addBellClapper(buf, 0.90);
      addMode(buf, 0.008, 138, 65, 0.66, 0.105, 0.002);
      addNoise(buf, 0.039, 0.09, 0.92, 3900, 1120, 1.1, 0.0006, 0.35);
      for (const [r, a, d] of [[0.5, 0.35, 0.21], [1.0, 0.90, 0.22], [1.188, 0.60, 0.18], [2.0, 0.95, 0.22], [2.514, 0.43, 0.13]]) {
        addMode(buf, 0, 293.66 * r, 285.50 * r, a, d, 0.002, 4.8, u01() * tau);
      }
      for (let s = 0; s < 18; s++) {
        const t0 = 0.058 + Math.pow(s / 18, 1.35) * 0.36 + u01() * 0.025;
        const baseF = 1150 + u01() * 3400;
        const amp = (0.30 - s * 0.009) * (0.65 + u01() * 0.5);
        addMode(buf, t0, baseF, baseF * 0.995, amp, 0.045 + u01() * 0.055, 0.0005, 0, u01() * tau);
        addMode(buf, t0, baseF * 1.63, baseF * 1.62, amp * 0.55, 0.032, 0.0005, 0, u01() * tau);
        if (s < 11) {
          const tb = t0 + 0.09 + u01() * 0.14;
          addMode(buf, tb, baseF * 1.03, baseF * 1.02, amp * 0.42, 0.035, 0.0005, 0, u01() * tau);
        }
      }
      addNoise(buf, 0.055, 0.38, 0.48, 2400, 740, 0.9, 0.01, 0.48);
    }, 0.48);

    // A flat gong has a low impact and an inharmonic wash, with no stable bell pitch.
    const gong = bake(1.96, buf => {
      addMode(buf, 0, 88, 52, 0.83, 0.24, 0.002);
      addMode(buf, 0, 114, 108, 0.74, 0.75, 0.004, 1.2);
      addMode(buf, 0, 171, 166, 0.60, 0.68, 0.008, 1.9);
      addMode(buf, 0.003, 1160, 770, 0.60, 0.095, 0.004, 15);
      addMode(buf, 0.012, 2470, 1690, 0.32, 0.13, 0.018, 23);
      addNoise(buf, 0, 0.11, 0.85, 950, 260, 0.9, 0.002, 0.42);
      const gongModes = [
        [218, 0.55, 0.95, 0.04], [279, 0.50, 0.90, 0.06], [341, 0.52, 0.88, 0.08],
        [419, 0.48, 0.82, 0.11], [496, 0.46, 0.78, 0.13], [587, 0.44, 0.74, 0.15],
        [683, 0.42, 0.70, 0.17], [791, 0.40, 0.66, 0.18], [924, 0.38, 0.62, 0.19],
        [1087, 0.36, 0.56, 0.21], [1263, 0.34, 0.52, 0.22], [1495, 0.31, 0.48, 0.23],
        [1762, 0.28, 0.44, 0.24], [2088, 0.25, 0.38, 0.25], [2470, 0.21, 0.34, 0.25],
        [2960, 0.18, 0.29, 0.26], [3540, 0.14, 0.24, 0.26], [4280, 0.11, 0.19, 0.25],
      ];
      for (const [freq, amp, dec, atk] of gongModes) {
        addMode(buf, 0.012, freq, freq * (0.992 + u01() * 0.012), amp, dec * 0.82, atk, 2.2 + u01() * 4.5, u01() * tau);
      }
      addNoise(buf, 0.015, 1.45, 0.72, 1650, 3200, 0.75, 0.22, 0.52);
      addNoise(buf, 0.08, 1.35, 0.45, 4400, 1800, 1.1, 0.26, 0.48);
    }, 0.60);

    // 4) GONG REVEALED (dramatic rising bronze shimmer + low resonant hum)
    const gongReveal = bake(1.35, buf => {
      addMode(buf, 0, 110, 114, 0.62, 0.65, 0.18, 1.6);
      addMode(buf, 0.04, 220, 223, 0.48, 0.58, 0.20, 2.4);
      addMode(buf, 0.08, 330, 332, 0.42, 0.50, 0.18, 3.1);
      addMode(buf, 0.14, 524, 522, 0.36, 0.44, 0.14, 3.8);
      addNoise(buf, 0, 0.95, 0.42, 700, 3600, 1.2, 0.26, 0.45);
    }, 0.65);

    // Leather acceleration, tip snap, then the lower contact.
    const whipCrack = bake(0.22, buf => {
      addNoise(buf, 0, 0.045, 0.52, 460, 3400, 1.7, 0.013, 0.38);
      addNoise(buf, 0.032, 0.023, 1.42, 6500, 2600, 0.9, 0.0004, 0.25);
      addNoise(buf, 0.038, 0.047, 0.62, 2100, 520, 1.12, 0.001, 0.38);
      addMode(buf, 0.033, 2850, 960, 0.34, 0.010, 0.0006);
      addMode(buf, 0.039, 238, 105, 0.43, 0.034, 0.001);
    }, 0.24);

    const flailHit = bake(0.29, buf => {
      for (let i = 0; i < 4; i++) {
        const t0 = i * 0.014 + u01() * 0.005;
        const f = 1650 + u01() * 2850;
        addMode(buf, t0, f, f * 0.985, 0.19 - i * 0.018, 0.018, 0.0005, 0, u01() * tau);
      }
      addNoise(buf, 0, 0.058, 0.48, 440, 1550, 1.55, 0.012, 0.38);
      addMode(buf, 0.034, 170, 73, 0.78, 0.05, 0.002);
      addMode(buf, 0.035, 812, 736, 0.30, 0.031, 0.001);
      addNoise(buf, 0.034, 0.071, 1.05, 3100, 520, 0.9, 0.0006, 0.34);
    }, 0.24);

    const spearHit = bake(0.23, buf => {
      addNoise(buf, 0, 0.059, 0.66, 920, 4800, 2.2, 0.006, 0.35);
      addMode(buf, 0.017, 1800, 1340, 0.30, 0.032, 0.0007, 8);
      addMode(buf, 0.017, 305, 143, 0.46, 0.04, 0.001);
      addNoise(buf, 0.017, 0.042, 0.79, 5900, 970, 1.3, 0.0006, 0.32);
      addMode(buf, 0.022, 586, 490, 0.28, 0.021, 0.001);
    }, 0.22);

    const bladeHit = bake(0.23, buf => {
      addNoise(buf, 0, 0.052, 0.66, 2300, 6800, 1.7, 0.003, 0.34);
      addMode(buf, 0.008, 3210, 2760, 0.31, 0.026, 0.0006, 12);
      addMode(buf, 0.012, 250, 111, 0.59, 0.039, 0.001);
      addMode(buf, 0.013, 740, 540, 0.24, 0.022, 0.001);
      addNoise(buf, 0.010, 0.064, 0.84, 3900, 610, 1.1, 0.0007, 0.31);
    }, 0.22);

    // Spinning dagger or spear in flight.
    const weaponThrow = bake(0.24, buf => {
      addNoise(buf, 0.000, 0.075, 0.72, 650, 2850, 2.4, 0.006, 0.42);
      addNoise(buf, 0.058, 0.072, 0.78, 920, 3400, 2.6, 0.005, 0.40);
      addNoise(buf, 0.116, 0.068, 0.64, 1150, 3800, 2.5, 0.005, 0.38);
      addMode(buf, 0.012, 2120, 1410, 0.40, 0.038, 0.009, 14);
      addMode(buf, 0.065, 2720, 1820, 0.48, 0.035, 0.009, 18);
      addMode(buf, 0.121, 3160, 2010, 0.32, 0.032, 0.009, 20);
    }, 0.20);

    const weaponThrowImpact = bake(0.25, buf => {
      addMode(buf, 0, 215, 78, 0.82, 0.055, 0.001);
      addMode(buf, 0, 2580, 2440, 0.28, 0.060, 0.0006, 9);
      addNoise(buf, 0, 0.045, 0.78, 3100, 720, 1.5, 0.0006, 0.35);
    }, 0.24);

    const weaponClink = bake(0.32, buf => {
      for (const [t0, f, a] of [[0, 2420, 0.48], [0.055, 2790, 0.34], [0.11, 2610, 0.20]]) {
        addMode(buf, t0, f, f * 0.99, a, 0.045, 0.0005, 6);
        addMode(buf, t0, f * 1.58, f * 1.57, a * 0.5, 0.03, 0.0005);
      }
      addNoise(buf, 0, 0.025, 0.35, 3800, 1500, 2.0, 0.0005, 0.3);
    }, 0.35);

    const sixteenth = 60 / BPM / 4;
    const thirtySecond = sixteenth / 2;
    const orchestra = {
      violin:  { harmonics: [1, 0.62, 0.56, 0.34, 0.27, 0.14, 0.11, 0.06], attack: 0.025, release: 0.071, vibrato: 12, pressure: 0.32, color: 2180, breath: 0.22 },
      cello:   { harmonics: [0.68, 1, 0.67, 0.54, 0.27, 0.15, 0.10, 0.07], attack: 0.029, release: 0.082, vibrato: 8, pressure: 0.36, color: 1020, breath: 0.24 },
      brass:   { harmonics: [0.65, 1, 0.79, 0.66, 0.45, 0.31, 0.18, 0.11, 0.08], attack: 0.018, release: 0.072, vibrato: 4, pressure: 0.73, color: 1510, breath: 0.20 },
      horn:    { harmonics: [0.85, 1, 0.70, 0.50, 0.29, 0.18, 0.12, 0.10, 0.06], attack: 0.027, release: 0.092, vibrato: 4, pressure: 0.77, color: 640, breath: 0.22 },
      oboe:    { harmonics: [0.75, 0.23, 1, 0.45, 0.49, 0.18, 0.11, 0.07], attack: 0.023, release: 0.055, vibrato: 9, pressure: 0.42, color: 1840, breath: 0.25 },
      bassoon: { harmonics: [0.72, 0.85, 0.79, 0.54, 0.24, 0.16, 0.12], attack: 0.031, release: 0.073, vibrato: 5, pressure: 0.45, color: 580, breath: 0.27 },
    };

    // Articulated partials and a separate bow/reed/breath layer.
    function orchestraNote(buf, voice, start, note, hold, amp, rise = 1, cents = 0) {
      const { harmonics, attack, release, vibrato, pressure, color, breath } = orchestra[voice];
      const onset = attack * rise;
      const duration = hold + release;
      const f = midiHz(note + cents / 100);
      const first = Math.round(start * sr);
      const length = Math.min(buf.length - first, Math.ceil(duration * sr));
      const partials = harmonics.slice(0, Math.floor(sr * 0.43 / f)).map((strength, i) => {
        const distance = (f * (i + 1) - color) / (color * 0.62);
        return strength * (0.77 + 0.23 / (1 + distance * distance));
      });
      const phaseBias = cents * 0.24;
      const vibratoAmount = vibrato * 0.0005776;
      let phase = phaseBias;
      for (let i = 0; i < length; i++) {
        const t = i / sr;
        const open = Math.min(1, t / onset);
        const close = Math.min(1, (duration - t) / release);
        const envelope = open * open * close * close;
        const motion = Math.sin(tau * (4.9 + cents * 0.03) * t + phaseBias) * Math.min(1, t * 13);
        const fullness = 1 - pressure + pressure * open * close;
        phase += tau * f / sr * (1 + motion * vibratoAmount);
        let tone = 0, brightness = 1;
        for (let h = 0; h < partials.length; h++) {
          tone += partials[h] * brightness * Math.sin((h + 1) * phase + h * h * 0.38);
          brightness *= fullness;
        }
        buf[first + i] += tone * envelope * amp * (0.94 + 0.06 * motion);
      }
      addNoise(buf, start, Math.min(hold + 0.015, 0.18), amp * breath, color * 1.3, color * 0.72,
        1.45, Math.min(onset * 0.38, 0.05), 0.42);
    }

    function bowedPair(buf, voice, start, note, hold, amp, rise = 1) {
      orchestraNote(buf, voice, start, note, hold, amp * 0.57, rise, -4);
      orchestraNote(buf, voice, start + 0.009, note, hold, amp * 0.43, rise * 1.12, 5);
    }

    function stringFigure(buf, notes, start = 0.009, amp = 0.37) {
      notes.forEach((note, i) =>
        bowedPair(buf, "violin", start + i * thirtySecond, note, thirtySecond * (i === notes.length - 1 ? 1.8 : 0.94),
          amp * (0.66 + i * 0.17), 0.65));
    }

    function timpani(buf, start, note, strength) {
      const f = midiHz(note);
      for (const [ratio, volume, decay] of [[1, 0.82, 0.098], [1.50, 0.39, 0.074], [1.98, 0.26, 0.058], [2.44, 0.12, 0.039]]) {
        addMode(buf, start, f * ratio * 1.024, f * ratio, strength * volume, decay, 0.0025, 0, 0.42 * ratio);
      }
      addNoise(buf, start, 0.026, strength * 0.48, 1370, 450, 1.35, 0.0006, 0.28);
    }

    // A plectrum and wooden body lead the short bowed answer.
    const luteHit = bake(0.43, buf => {
      addNoise(buf, 0.001, 0.021, 0.94, 3700, 920, 1.6, 0.0005, 0.28);
      addMode(buf, 0.004, 192, 184, 0.36, 0.039, 0.001, 3);
      [54, 61, 66].forEach((note, i) => addPluck(buf, i * 0.012, midiHz(note), 0.89 - i * 0.19, 0.34, 0.496));
      bowedPair(buf, "cello", thirtySecond, 54, 0.095, 0.24, 0.63);
      bowedPair(buf, "violin", sixteenth, 69, 0.10, 0.30, 0.72);
    }, 0.32);

    const lutePickup = bake(0.80, buf => {
      addNoise(buf, 0.002, 0.026, 0.62, 3500, 1080, 1.7, 0.0005, 0.28);
      [54, 61, 69, 73, 78].forEach((note, i) =>
        addPluck(buf, i * thirtySecond, midiHz(note), 0.66 - i * 0.06, 0.53, 0.497));
      orchestraNote(buf, "oboe", sixteenth * 2, 73, 0.12, 0.24, 1.15);
      bowedPair(buf, "violin", sixteenth * 3, 78, 0.24, 0.32, 1.55);
    }, 0.40);

    // 9) SKELETON BONES SHATTERING / BEHEADED (clattering dry bones on stone floor!)
    const boneShatter = bake(0.29, buf => {
      addMode(buf, 0, 208, 208, 0.54, 0.021, 0.001);
      addMode(buf, 0.001, 342, 342, 0.47, 0.014, 0.001);
      for (let i = 0; i < 9; i++) {
        const crack = i < 5;
        const t0 = (crack ? i * 0.0028 : 0.035 + (i - 5) * 0.023) + u01() * 0.006;
        const f = 550 + u01() * 410;
        const contact = (crack ? 0.89 : 0.55 - (i - 5) * 0.09) * (0.76 + u01() * 0.36);
        const decay = 0.004 + u01() * 0.007;
        addMode(buf, t0, f, f, contact * 0.23, decay, 0.0006);
        addNoise(buf, t0, 0.016, contact, crack ? 2840 : 1820, 930, 0.80, 0.0004, 0.27);
      }
    }, 0.17);

    // 10) SHIELD CLANG, SHIELD SHATTER, ARMOR CHARGE & WALL SLAM
    const shieldClang = bake(0.42, buf => {
      addNoise(buf, 0, 0.018, 0.85, 4800, 1800, 1.6, 0.0003, 0.30);
      for (const [f, a, d] of [[780, 0.52, 0.14], [1420, 0.64, 0.12], [2310, 0.48, 0.09], [3640, 0.32, 0.055]]) {
        addMode(buf, 0, f, f * 0.996, a, d, 0.0005, 4.5, u01() * tau);
      }
    }, 0.4);

    const shieldBreak = bake(0.34, buf => {
      addNoise(buf, 0, 0.075, 1.12, 2350, 710, 0.86, 0.0006, 0.31);
      addMode(buf, 0, 247, 247, 0.62, 0.037, 0.001);
      addMode(buf, 0.003, 1180, 1180, 0.35, 0.023, 0.001);
      for (let i = 0; i < 8; i++) {
        const t0 = 0.025 + (i % 4) * 0.023 + u01() * 0.009;
        const f = 590 + u01() * 1040;
        addMode(buf, t0, f, f, i < 4 ? 0.23 : 0.11, 0.011, 0.0006, 0, u01() * tau);
      }
    }, 0.26);

    const armorWallSlam = bake(0.52, buf => {
      addMode(buf, 0, 118, 42, 1.05, 0.16, 0.001);
      addNoise(buf, 0, 0.14, 0.95, 1600, 260, 0.9, 0.001, 0.42);
      for (const [f, a, d] of [[310, 0.46, 0.16], [645, 0.38, 0.12], [1180, 0.28, 0.08]]) {
        addMode(buf, 0.004, f, f * 0.97, a, d, 0.001, 5.2);
      }
      addNoise(buf, 0.07, 0.22, 0.44, 2100, 480, 1.0, 0.008, 0.45);
    }, 0.45);

    const wardenRush = bake(0.42, buf => {
      // Heavy steel plate rattle + roaring air surge + thundering armored boots!
      for (let i = 0; i < 5; i++) {
        const t0 = i * 0.048;
        addMode(buf, t0, 140 - i * 8, 52, 0.65, 0.065, 0.002);
        addMode(buf, t0 + 0.01, 950 + u01() * 1400, 880 + u01() * 1100, 0.26, 0.04, 0.001, 7);
      }
      addNoise(buf, 0, 0.32, 0.86, 480, 2350, 1.1, 0.015, 0.55);
      addNoise(buf, 0.08, 0.24, 0.62, 2600, 540, 1.2, 0.01, 0.48);
    }, 0.42);

    const wardenBrace = bake(0.36, buf => {
      // Clanking armor lock-in + deep inhale surge
      for (const [t0, f] of [[0, 620], [0.032, 1180], [0.068, 860]]) {
        addMode(buf, t0, f, f * 0.98, 0.38, 0.065, 0.0008, 5);
      }
      addNoise(buf, 0.04, 0.26, 0.65, 420, 1950, 1.4, 0.03, 0.52);
    }, 0.38);

    const armorStride = bake(0.24, buf => {
      addMode(buf, 0, 128, 54, 0.72, 0.055, 0.001);
      addNoise(buf, 0, 0.075, 0.52, 1450, 380, 1.3, 0.001, 0.38);
      addMode(buf, 0.012, 1320, 1260, 0.26, 0.045, 0.001, 8);
    }, 0.28);

    // 11) MINOTAUR BULL CHARGE & HARD HOOVES ON STONE!
    const bullCharge = bake(0.46, buf => {
      // Snorting bull exhale + throaty low snarl + 3 pounding stone hoofbeats!
      addNoise(buf, 0, 0.22, 0.85, 920, 340, 1.6, 0.015, 0.52);
      addMode(buf, 0, 118, 68, 0.75, 0.18, 0.018, 14);
      addMode(buf, 0, 178, 102, 0.48, 0.16, 0.022, 19);
      for (const t0 of [0.04, 0.145, 0.255]) {
        addMode(buf, t0, 165, 58, 0.78, 0.055, 0.001);
        addNoise(buf, t0, 0.045, 0.68, 1800, 480, 1.8, 0.0008, 0.32);
      }
    }, 0.38);

    const hoofStep = bake(0.26, buf => {
      for (const [t0, f] of [[0, 170], [0.10, 152]]) {
        addMode(buf, t0, f, 58, 0.72, 0.045, 0.001);
        addNoise(buf, t0, 0.038, 0.64, 1750, 520, 2.0, 0.0006, 0.30);
      }
    }, 0.28);

    // 12) STAGE BOMB EXPLOSION & SPARKLING FUSE
    const bombExplode = bake(1.15, buf => {
      addNoise(buf, 0, 0.045, 1.35, 4800, 900, 0.8, 0.0004, 0.30);
      addMode(buf, 0, 128, 34, 1.25, 0.34, 0.002);
      addMode(buf, 0, 74, 28, 0.95, 0.46, 0.004);
      addNoise(buf, 0.01, 0.72, 1.08, 920, 110, 0.75, 0.008, 0.52);
      for (let i = 0; i < 10; i++) {
        const t0 = 0.08 + i * 0.042 + u01() * 0.03;
        addNoise(buf, t0, 0.055, 0.42, 1600 + u01() * 1400, 420, 1.8, 0.002, 0.38);
      }
    }, 0.6);

    const bombFuse = bake(0.36, buf => {
      addNoise(buf, 0, 0.30, 0.42, 5200, 3400, 1.4, 0.008, 0.65);
      for (let i = 0; i < 7; i++) {
        addNoise(buf, i * 0.042 + u01() * 0.018, 0.018, 0.52, 6800, 2600, 2.2, 0.0005, 0.30);
      }
    }, 0.15);

    // 13) CRISP FOOD CRUNCH (real biting & chewing apple/drumstick) & PLAYER HURT
    const foodCrunch = bake(0.56, buf => {
      // Two distinct, juicy crisp bites ("CRUNCH! ... CRUNCH!") with fibrous micro-snaps + subtle hollow jaw thud
      const bites = [
        { t: 0.00, scale: 1.0, freqBias: 1.0 },
        { t: 0.175, scale: 0.92, freqBias: 1.12 },
      ];
      for (const b of bites) {
        // Initial crisp skin/crust snap
        addNoise(buf, b.t, 0.036, 1.35 * b.scale, 3600 * b.freqBias, 1500, 1.4, 0.001, 0.28);
        // Cluster of 7 organic fibrous crunch micro-crackles per bite
        for (let k = 0; k < 7; k++) {
          const dt = 0.008 + k * 0.014 + u01() * 0.006;
          const amp = (0.95 - k * 0.09) * b.scale;
          const fc = (1900 + u01() * 2700) * b.freqBias;
          addNoise(buf, b.t + dt, 0.018 + u01() * 0.012, amp, fc, fc * 0.45, 1.5, 0.001, 0.25);
        }
        // Warm hollow mouth/jaw bite body
        addMode(buf, b.t + 0.003, 270, 125, 0.42 * b.scale, 0.032, 0.001);
        addMode(buf, b.t + 0.032, 420, 210, 0.24 * b.scale, 0.028, 0.001);
      }
      // Very gentle warm wooden harp bloom at the tail (just a hint of HP heal, never electronic!)
      addPluck(buf, 0.31, 392.00, 0.18, 0.22, 0.494);
      addPluck(buf, 0.35, 587.33, 0.16, 0.20, 0.494);
    }, 0.22);

    const playerHurt = bake(0.34, buf => {
      addMode(buf, 0, 152, 54, 1.05, 0.11, 0.001);
      addNoise(buf, 0, 0.08, 0.85, 1450, 320, 0.95, 0.001, 0.36);
      addMode(buf, 0.006, 480, 310, 0.32, 0.055, 0.001, 9);
    }, 0.25);

    // 14) HEAVY IRON GRATE / STONE DOOR & PRESSURE PLATES
    const doorHeavy = bake(0.55, buf => {
      addNoise(buf, 0, 0.34, 0.62, 680, 170, 1.1, 0.015, 0.58);
      addMode(buf, 0.02, 92, 64, 0.65, 0.18, 0.01);
      addMode(buf, 0.22, 210, 82, 0.72, 0.09, 0.001);
      addMode(buf, 0.22, 620, 590, 0.35, 0.075, 0.001, 6);
    }, 0.45);

    const buttonPair = bake(0.68, buf => {
      addNoise(buf, 0, 0.032, 0.58, 1800, 460, 1.4, 0.001, 0.35);
      addPluck(buf, 0.02, 440, 0.55, 0.52);
      addPluck(buf, 0.085, 659.25, 0.58, 0.58);
    }, 0.45);

    // Conductor figures in F-sharp minor. Each release echoes the pitches or contour of its windup.
    const reverseWarn = bake(0.36, buf => {
      const stroke = new Float32Array(Math.ceil(sr * 0.245));
      stringFigure(stroke, [73, 69, 66], 0.003, 0.36);
      for (let i = 0; i < stroke.length; i++) {
        buf[i] += stroke[stroke.length - 1 - i] * Math.min(1, i / (sr * 0.012), (stroke.length - i) / (sr * 0.019));
      }
    }, 0.24);

    const reverseCast = bake(0.42, buf => {
      [73, 69, 66].forEach((note, i) => {
        orchestraNote(buf, "oboe", i * thirtySecond, note, 0.056 + i * 0.019, 0.29 + i * 0.037, 0.62);
      });
      addPluck(buf, sixteenth, midiHz(54), 0.69, 0.24, 0.49);
      addNoise(buf, 0.022, 0.126, 0.25, 1040, 360, 1.65, 0.026, 0.42);
    }, 0.24);

    const cloakWarp = bake(0.37, buf => {
      bowedPair(buf, "violin", 0.002, 73, 0.080, 0.53, 2.1);
      addNoise(buf, 0.008, 0.101, 0.59, 390, 2480, 1.5, 0.022, 0.40);
      addNoise(buf, thirtySecond * 2, 0.074, 0.45, 2100, 380, 1.8, 0.004, 0.39);
      orchestraNote(buf, "bassoon", sixteenth, 54, 0.078, 0.40, 0.75);
      addPluck(buf, sixteenth, midiHz(61), 0.53, 0.25, 0.49);
    }, 0.27);

    const conductorMelee = bake(0.39, buf => {
      bowedPair(buf, "cello", 0.005, 54, 0.098, 0.56, 0.50);
      bowedPair(buf, "violin", 0.007, 66, 0.064, 0.32, 0.49);
      addNoise(buf, 0, 0.063, 0.57, 2850, 740, 1.4, 0.002, 0.36);
      addMode(buf, 0.015, 216, 122, 0.40, 0.053, 0.001);
      timpani(buf, 0.016, 42, 0.46);
    }, 0.39);

    const mageWind = bake(0.56, buf => {
      addNoise(buf, 0.00, 0.50, 0.85, 320, 1950, 2.2, 0.06, 0.55);
      addNoise(buf, 0.08, 0.44, 0.55, 1650, 460, 2.6, 0.08, 0.52);
    }, 0.52);

    const windBlocked = bake(0.24, buf => {
      addNoise(buf, 0, 0.18, 0.65, 1250, 320, 1.5, 0.008, 0.42);
      addMode(buf, 0.02, 115, 62, 0.52, 0.07, 0.004);
    }, 0.35);

    const dissonanceWarn = bake(0.39, buf => {
      bowedPair(buf, "cello", 0.004, 62, 0.14, 0.46, 3.1);
      bowedPair(buf, "violin", thirtySecond, 68, 0.17, 0.44, 2.6);
    }, 0.33);

    const dissonanceWind = bake(0.40, buf => {
      [68, 62, 61].forEach((note, i) => orchestraNote(buf, "bassoon", i * thirtySecond, note, 0.081, 0.49 - i * 0.065, 0.72));
      bowedPair(buf, "cello", 0.015, 50, 0.148, 0.41, 0.80);
      addNoise(buf, 0.014, 0.23, 0.62, 1900, 350, 1.65, 0.015, 0.53);
    }, 0.29);

    const dissonanceCast = bake(0.38, buf => {
      orchestraNote(buf, "horn", 0.007, 50, 0.072, 0.54, 0.66);
      bowedPair(buf, "cello", 0.004, 56, 0.089, 0.55, 0.47);
      orchestraNote(buf, "bassoon", sixteenth, 54, 0.12, 0.38, 0.88);
      timpani(buf, 0.002, 42, 0.42);
    }, 0.29);

    const purpleCharge = bake(0.42, buf => {
      bowedPair(buf, "cello", 0.009, 42, 0.18, 0.57, 4.1);
      bowedPair(buf, "cello", thirtySecond, 54, 0.16, 0.42, 3.6);
      stringFigure(buf, [61, 64, 66], thirtySecond, 0.30);
      addNoise(buf, 0.055, 0.24, 0.37, 240, 1100, 1.8, 0.091, 0.58);
    }, 0.35);

    const purpleBlast = bake(0.77, buf => {
      timpani(buf, 0.002, 42, 1.32);
      orchestraNote(buf, "horn", 0.008, 42, 0.24, 0.73, 0.63);
      orchestraNote(buf, "brass", 0.018, 54, 0.169, 0.56, 0.58);
      orchestraNote(buf, "brass", 0.023, 61, 0.143, 0.34, 0.63);
      bowedPair(buf, "cello", 0.009, 54, 0.226, 0.48, 0.53);
      addMode(buf, 0.003, 110, 54, 0.58, 0.16, 0.002);
      addMode(buf, 0.044, 94, 92.5, 0.29, 0.122, 0.023, 1.8);
      addNoise(buf, 0.008, 0.32, 0.64, 2650, 320, 1.2, 0.009, 0.48);
    }, 0.52);

    const conductorSummonWarn = bake(0.42, buf => {
      stringFigure(buf, [61, 66, 69], 0.009, 0.46);
      orchestraNote(buf, "bassoon", thirtySecond, 49, 0.16, 0.32, 1.8);
    }, 0.35);

    const conductorSummonCast = bake(0.65, buf => {
      timpani(buf, 0.002, 42, 0.92);
      timpani(buf, sixteenth * 1.5, 49, 0.47);
      orchestraNote(buf, "horn", 0.012, 49, 0.161, 0.52, 0.76);
      orchestraNote(buf, "brass", 0.015, 54, 0.174, 0.51, 0.70);
      orchestraNote(buf, "brass", 0.024, 57, 0.143, 0.40, 0.91);
      bowedPair(buf, "violin", sixteenth, 69, 0.151, 0.34, 0.64);
      addNoise(buf, 0.115, 0.20, 0.43, 760, 225, 1.5, 0.034, 0.47);
    }, 0.41);

    const summonWarn = bake(0.55, buf => {
      addMode(buf, 0, 146, 144, 0.55, 0.36, 0.04, 2.5);
      addMode(buf, 0.02, 219, 216, 0.38, 0.32, 0.05, 4.1);
      addNoise(buf, 0.02, 0.44, 0.44, 340, 780, 2.5, 0.08, 0.52);
    }, 0.62);

    const summonCast = bake(0.82, buf => {
      // Heavy stone coffin lid grinding open + rattling rising bones + dark low toll!
      addNoise(buf, 0, 0.42, 0.72, 520, 180, 1.2, 0.015, 0.58);
      addMode(buf, 0, 165, 162, 0.62, 0.52, 0.008, 2.4);
      addMode(buf, 0, 196, 193, 0.46, 0.44, 0.010, 3.2);
      for (let i = 0; i < 6; i++) {
        const t0 = 0.08 + i * 0.042 + u01() * 0.02;
        const f = 1050 + u01() * 1450;
        addMode(buf, t0, f, f * 0.95, 0.34, 0.02, 0.0005);
      }
    }, 0.62);

    const iceWarn = bake(0.40, buf => {
      stringFigure(buf, [73, 76, 81], 0.010, 0.41);
      orchestraNote(buf, "oboe", sixteenth, 85, 0.118, 0.25, 1.03);
      addMode(buf, 0.12, 4390, 4380, 0.22, 0.036, 0.008, 4);
      addNoise(buf, 0.091, 0.178, 0.31, 2190, 5100, 1.65, 0.044, 0.54);
    }, 0.27);

    const iceShatter = bake(0.57, buf => {
      bowedPair(buf, "violin", 0.005, 81, 0.12, 0.45, 0.58);
      orchestraNote(buf, "oboe", 0.021, 85, 0.104, 0.38, 0.78);
      bowedPair(buf, "violin", sixteenth, 78, 0.13, 0.31, 0.72);
      addNoise(buf, 0, 0.175, 0.69, 6500, 1650, 1.25, 0.001, 0.39);
      for (let i = 0; i < 10; i++) {
        const t0 = i * 0.014 + u01() * 0.013;
        const f = 2600 + u01() * 4400;
        addMode(buf, t0, f, f * 0.994, 0.32 - i * 0.018, 0.042 + u01() * 0.029, 0.0006, 0, u01() * tau);
      }
    }, 0.36);

    const iceThaw = bake(0.46, buf => {
      for (let i = 0; i < 8; i++) {
        const t0 = i * 0.024 + u01() * 0.018;
        const f = 2200 + u01() * 3800;
        addMode(buf, t0, f, f * 0.98, 0.32, 0.045, 0.0005, 0, u01() * tau);
      }
      addNoise(buf, 0.02, 0.24, 0.42, 4200, 1400, 1.8, 0.005, 0.42);
    }, 0.42);

    const fireWarn = bake(0.36, buf => {
      // Crisp flint spark ignition + rising lick of hot flame + crackling embers (unmistakably fire!)
      addFlame(buf, 0.01, 0.31, {
        amp: 0.85, whooshAmp: 0.78, lickAmp: 0.65, boomAmp: 0.22,
        crackleCount: 14, crackleAmp: 0.92, flickerRate: 18, attackSec: 0.035, blastDrive: 1.2,
      });
      // Sharp initial flint strike spark
      addNoise(buf, 0.00, 0.018, 0.72, 5400, 2400, 1.8, 0.0005, 0.28);
    }, 0.22);

    const crossFireWarn = bake(0.44, buf => {
      stringFigure(buf, [66, 69, 73], 0.011, 0.34);
      orchestraNote(buf, "horn", thirtySecond, 42, 0.163, 0.43, 3.4);
      addNoise(buf, 0.002, 0.023, 0.57, 5600, 2500, 1.5, 0.0005, 0.30);
      addFlame(buf, 0.02, 0.235, {
        amp: 0.57, whooshAmp: 0.48, lickAmp: 0.58, boomAmp: 0,
        crackleCount: 9, crackleAmp: 0.78, flickerRate: 19, attackSec: 0.036, blastDrive: 1.2,
      });
    }, 0.26);

    const fireRoar = bake(0.68, buf => {
      orchestraNote(buf, "horn", 0.008, 42, 0.24, 0.61, 0.66);
      orchestraNote(buf, "brass", 0.016, 54, 0.171, 0.48, 0.68);
      orchestraNote(buf, "brass", sixteenth, 61, 0.105, 0.36, 0.82);
      addMode(buf, 0.006, 126, 70, 0.33, 0.112, 0.004);
      addFlame(buf, 0.003, 0.51, {
        amp: 0.92, whooshAmp: 0.77, lickAmp: 0.95, boomAmp: 0.62,
        crackleCount: 18, crackleAmp: 0.92, flickerRate: 17, attackSec: 0.008, blastDrive: 1.72,
      });
      addNoise(buf, sixteenth, 0.065, 0.50, 3800, 1250, 1.25, 0.004, 0.32);
    }, 0.39);

    const dragonInhale = bake(0.46, buf => {
      // Menacing deep dragon breath draw + molten throat rumble + pre-ignition sparks!
      addNoise(buf, 0.00, 0.40, 0.78, 220, 1380, 1.7, 0.08, 0.56);
      // Rough raspy chest growl
      addMode(buf, 0.04, 78, 118, 0.62, 0.30, 0.07, 19);
      addMode(buf, 0.06, 132, 185, 0.36, 0.24, 0.08, 27);
      // Pre-ignition ember crackles bubbling in the jaws
      addFlame(buf, 0.14, 0.28, {
        amp: 0.46, whooshAmp: 0.35, lickAmp: 0.42, boomAmp: 0.0,
        crackleCount: 12, crackleAmp: 0.95, flickerRate: 22, attackSec: 0.05,
      });
    }, 0.42);

    const dragonFire = bake(0.98, buf => {
      // EXPLOSIVE NECRODANCER-STYLE RED DRAGON FLAME BLAST!!
      // 1) Massive instant flash-over detonation ("BOOM-FWOOSH!!") at 0ms — sub-bass pressure wave + ripped air shock!
      addMode(buf, 0.00, 148, 34, 1.45, 0.18, 0.0015);
      addMode(buf, 0.00, 76, 26, 1.25, 0.26, 0.002);
      // Overdriven explosive air-rupture transient (first 95ms blast punch!)
      const bLen = Math.min(buf.length, Math.floor(0.14 * sr));
      let bLp = 0, bHp = 0;
      const aBLp = 1 - Math.exp(-tau * 1450 / sr);
      const aBHp = 1 - Math.exp(-tau * 75 / sr);
      for (let k = 0; k < bLen; k++) {
        const t = k / sr;
        const x = rand();
        bLp += aBLp * (x - bLp);
        bHp += aBHp * (bLp - bHp);
        const env = (t < 0.002 ? t / 0.002 : 1) * Math.exp(-t / 0.042);
        buf[k] += Math.tanh((bLp - bHp) * 5.2) * 1.15 * env;
      }
      // 2) Ferocious gravelly dragon roar surging directly inside the blast
      addMode(buf, 0.008, 168, 72, 0.72, 0.34, 0.006, 26);
      addMode(buf, 0.012, 248, 108, 0.48, 0.28, 0.008, 34);
      // 3) Roaring flamethrower jet of turbulent rolling flames + furious shower of crackling sparks!
      addFlame(buf, 0.004, 0.94, {
        amp: 1.18, whooshAmp: 1.32, lickAmp: 0.86, boomAmp: 1.25,
        crackleCount: 40, crackleAmp: 0.88, flickerRate: 13, attackSec: 0.004, blastDrive: 3.1,
      });
    }, 0.44);

    const dragonIce = bake(0.86, buf => {
      addNoise(buf, 0, 0.64, 0.92, 1200, 4400, 1.4, 0.02, 0.56);
      for (let i = 0; i < 16; i++) {
        const t0 = 0.04 + i * 0.022 + u01() * 0.02;
        const f = 2800 + u01() * 4400;
        addMode(buf, t0, f, f * 0.99, 0.26, 0.055, 0.0005, 0, u01() * tau);
      }
    }, 0.55);

    const ogreRaise = bake(0.38, buf => {
      addNoise(buf, 0, 0.30, 0.72, 240, 1050, 1.4, 0.04, 0.52);
      addMode(buf, 0.02, 96, 134, 0.48, 0.20, 0.03, 9);
    }, 0.38);

    const ogreSmash = bake(0.68, buf => {
      // Heavy club wind-whoosh -> earth-shaking stone floor smash + flying pebbles!
      addNoise(buf, 0, 0.10, 0.78, 520, 2400, 1.3, 0.01, 0.45);
      addMode(buf, 0.075, 132, 36, 1.25, 0.24, 0.001);
      addNoise(buf, 0.075, 0.22, 1.05, 1650, 220, 0.85, 0.001, 0.42);
      for (let i = 0; i < 8; i++) {
        addNoise(buf, 0.11 + i * 0.032 + u01() * 0.02, 0.04, 0.38, 1900 + u01() * 1400, 520, 2.0, 0.001, 0.32);
      }
    }, 0.52);

    const monkeyGrab = bake(0.42, buf => {
      // Leaping cloth/fur grab thump + playful two-syllable monkey chitter ("eek-eek!") with organic vocal trill
      addNoise(buf, 0.00, 0.11, 0.68, 1750, 520, 1.4, 0.004, 0.38);
      addMode(buf, 0.005, 195, 88, 0.46, 0.055, 0.002);
      const addChirp = (t0, dur, fStart, fPeak, fEnd, gain) => {
        const i0 = Math.max(0, Math.floor(t0 * sr));
        const n = Math.min(buf.length - i0, Math.floor(dur * sr));
        let ph1 = 0, ph2 = 0, ph3 = 0;
        for (let i = 0; i < n; i++) {
          const u = i / Math.max(1, n);
          const t = i / sr;
          // Arch pitch contour + rapid organic laryngeal flutter (26Hz)
          const base = u < 0.45 ? fStart + (fPeak - fStart) * (u / 0.45) : fPeak + (fEnd - fPeak) * ((u - 0.45) / 0.55);
          const f = base * (1 + 0.055 * Math.sin(2 * Math.PI * 26 * t));
          ph1 += 2 * Math.PI * f / sr;
          ph2 += 2 * Math.PI * (f * 2.02) / sr;
          ph3 += 2 * Math.PI * (f * 3.05) / sr;
          const env = Math.sin(Math.PI * Math.pow(u, 0.72));
          const breath = (u01() * 2 - 1) * 0.14;
          const voice = Math.sin(ph1) * 0.58 + Math.sin(ph2) * 0.34 + Math.sin(ph3) * 0.16 + breath;
          buf[i0 + i] += voice * env * gain;
        }
      };
      addChirp(0.035, 0.088, 760, 1380, 980, 0.62);
      addChirp(0.148, 0.115, 920, 1560, 880, 0.66);
      addNoise(buf, 0.035, 0.085, 0.24, 2400, 1500, 2.0, 0.006, 0.35);
      addNoise(buf, 0.148, 0.11, 0.24, 2700, 1400, 2.0, 0.006, 0.35);
    }, 0.28);

    const monkeyStruggle = bake(0.26, buf => {
      addNoise(buf, 0.00, 0.09, 0.62, 950, 2100, 1.8, 0.008, 0.45);
      addNoise(buf, 0.09, 0.10, 0.58, 1750, 620, 1.8, 0.008, 0.45);
    }, 0.25);

    const monkeyRelease = bake(0.32, buf => {
      addNoise(buf, 0, 0.12, 0.78, 2400, 520, 1.4, 0.003, 0.42);
      addMode(buf, 0.02, 190, 72, 0.65, 0.075, 0.002);
      addNoise(buf, 0.04, 0.11, 0.52, 1650, 820, 4.2, 0.006, 0.42);
    }, 0.32);

    const specterWail = bake(0.75, buf => {
      addNoise(buf, 0, 0.64, 0.62, 680, 1420, 4.5, 0.08, 0.52);
      addMode(buf, 0.02, 540, 390, 0.36, 0.36, 0.09, 6.2);
      addMode(buf, 0.04, 810, 610, 0.24, 0.30, 0.11, 8.4);
    }, 0.72);

    const fearScroll = bake(0.85, buf => {
      addNoise(buf, 0, 0.12, 0.55, 2200, 900, 1.5, 0.005, 0.4);
      addMode(buf, 0.03, 196, 138, 0.58, 0.45, 0.04, 5.4);
      addMode(buf, 0.05, 277, 196, 0.45, 0.42, 0.05, 7.2);
      addNoise(buf, 0.04, 0.68, 0.65, 900, 320, 2.2, 0.06, 0.5);
    }, 0.68);

    const duetFinale = bake(0.99, buf => {
      stringFigure(buf, [61, 66, 69], 0.006, 0.44);
      bowedPair(buf, "cello", sixteenth, 49, 0.155, 0.43, 1.25);
      const downbeat = sixteenth * 3;
      timpani(buf, downbeat, 42, 1.12);
      orchestraNote(buf, "horn", downbeat + 0.006, 42, 0.32, 0.64, 0.65);
      orchestraNote(buf, "brass", downbeat + 0.012, 54, 0.29, 0.52, 0.68);
      orchestraNote(buf, "brass", downbeat + 0.020, 61, 0.26, 0.39, 1.1);
      bowedPair(buf, "violin", downbeat + 0.043, 69, 0.26, 0.50, 0.79);
      orchestraNote(buf, "oboe", downbeat + sixteenth, 78, 0.213, 0.25, 1.33);
      addPluck(buf, downbeat + sixteenth, midiHz(66), 0.48, 0.44, 0.496);
    }, 0.47);

    const victory = bake(1.5, buf => {
      [293.66, 369.99, 440, 587.33, 739.99, 880].forEach((f, i) => addPluck(buf, i * 0.062, f, 0.62, 0.95));
      addMode(buf, 0.32, 587.33, 587.33, 0.35, 0.75, 0.005, 1.8);
    }, 0.62);

    const defeat = bake(1.65, buf => {
      for (const [r, a, d] of [[0.5, 0.55, 0.95], [1.0, 0.82, 0.85], [1.188, 0.64, 0.72], [1.5, 0.36, 0.55]]) {
        addMode(buf, 0, 220 * r, 218 * r, a, d, 0.004, 1.4);
      }
      addPluck(buf, 0.08, 293.66, 0.46, 0.65);
      addPluck(buf, 0.28, 261.63, 0.44, 0.65);
      addPluck(buf, 0.48, 220.00, 0.52, 0.95);
    }, 0.68);

    const malletSwing = bake(0.36, buf => {
      // Heavy iron war-mallet swung overhead + faint bronze resonance
      addNoise(buf, 0, 0.26, 0.74, 280, 1380, 1.4, 0.032, 0.48);
      addMode(buf, 0.03, 385, 415, 0.28, 0.16, 0.02, 3.2);
      addMode(buf, 0.05, 760, 780, 0.16, 0.11, 0.015, 5.0);
    }, 0.36);

    const weaponPickup = bake(0.55, buf => {
      addNoise(buf, 0, 0.08, 0.46, 2200, 5800, 2.4, 0.004, 0.4);
      addMode(buf, 0.01, 1480, 1520, 0.42, 0.22, 0.002, 5);
      addMode(buf, 0.02, 2960, 2940, 0.28, 0.16, 0.002, 8);
    }, 0.38);

    const dragonIceInhale = bake(0.37, buf => {
      addNoise(buf, 0.005, 0.29, 0.64, 570, 3200, 1.8, 0.09, 0.62);
      addMode(buf, 0.03, 124, 176, 0.34, 0.15, 0.062, 14);
      addMode(buf, 0.15, 1560, 1870, 0.35, 0.12, 0.075, 8);
      addMode(buf, 0.20, 2400, 2720, 0.21, 0.11, 0.056, 11);
    }, 0.26);

    const iceLock = bake(0.30, buf => {
      addNoise(buf, 0.00, 0.038, 0.54, 5200, 2300, 1.9, 0.001, 0.32);
      addMode(buf, 0, 512, 382, 0.70, 0.037, 0.001, 4);
      addMode(buf, 0.012, 1580, 1550, 0.45, 0.066, 0.001, 7);
      addMode(buf, 0.027, 2470, 2460, 0.40, 0.077, 0.002, 5);
    }, 0.20);

    const stageChange = bake(0.85, buf => {
      addMode(buf, 0.010, 184, 177, 0.62, 0.25, 0.008, 3);
      addMode(buf, 0.014, 272, 268, 0.23, 0.22, 0.008, 4);
      [196, 293.66, 392].forEach((f, i) => addPluck(buf, 0.12 + i * 0.09, f, 0.45, 0.54));
    }, 0.46);

    const bellWarden = bake(1.74, buf => {
      addNoise(buf, 0, 0.037, 0.79, 3750, 1360, 1.6, 0.0006, 0.36);
      addBellClapper(buf, 1.01);
      addMode(buf, 0.006, 151, 103, 0.28, 0.061, 0.002);
      addBellBody(buf, 246.94, 1.18, 1.58);
      addMode(buf, 0.004, 1491, 1485, 0.22, 0.18, 0.002, 4.2);
    }, 0.58);

    return {
      bell, bellWarden, bellBreak, gong, gongReveal, whipCrack, flailHit, spearHit, bladeHit,
      weaponThrow, weaponThrowImpact, weaponClink, luteHit, lutePickup, boneShatter, shieldClang, shieldBreak,
      armorWallSlam, wardenRush, wardenBrace, armorStride, bullCharge, hoofStep,
      bombExplode, bombFuse, foodCrunch, playerHurt, doorHeavy, buttonPair,
      reverseWarn, reverseCast, cloakWarp, conductorMelee, mageWind, windBlocked,
      dissonanceWarn, dissonanceWind, dissonanceCast, purpleCharge, purpleBlast, summonWarn, summonCast,
      conductorSummonWarn, conductorSummonCast, iceWarn, iceShatter, iceLock, iceThaw,
      fireWarn, crossFireWarn, fireRoar, dragonInhale, dragonIceInhale, dragonFire, dragonIce, ogreRaise, ogreSmash,
      monkeyGrab, monkeyStruggle, monkeyRelease, specterWail, fearScroll,
      duetFinale, stageChange, victory, defeat, malletSwing, weaponPickup,
    };
  }

  const bellTailSeconds = { bell: 0.94, bellWarden: 1.12, bellBreak: 0.95, gong: 1.25 };
  const liveBellVoices = new Set();

  function playFoleyBuffer(key, delaySec = 0, gain = 0.85, rateJitter = 0.03, pitchScale = 1, speed = 1) {
    const ac = audio.ctx;
    if (!ac || ac.state !== "running") return false;
    audio.foley ??= makeFoleyKit(ac);
    const buf = audio.foley[key];
    if (!buf) return false;
    const src = ac.createBufferSource();
    src.buffer = buf;
    const jitter = rateJitter ? (1 + (Math.random() * 2 - 1) * rateJitter) : 1;
    const bellTail = bellTailSeconds[key];
    const pitch = bellTail ? pitchScale / (1 + 0.15 * (speed - 1)) : pitchScale;
    src.playbackRate.value = Math.max(0.5, Math.min(2.0, pitch * jitter));
    const g = ac.createGain();
    g.gain.value = Math.min(1.6, gain);
    src.connect(g);
    g.connect(audio.sfxGain);
    const now = ac.currentTime;
    const start = now + Math.max(0, delaySec);
    src.start(start);
    if (bellTail) {
      const naturalTail = buf.duration / src.playbackRate.value;
      const tail = speed > 1 ? Math.min(naturalTail, bellTail / Math.min(speed, 3)) : naturalTail;
      if (tail < naturalTail) {
        g.gain.setValueAtTime(g.gain.value, start + tail * 0.63);
        g.gain.linearRampToValueAtTime(0, start + tail);
        src.stop(start + tail);
      }
      if (liveBellVoices.size >= 3) {
        const oldest = liveBellVoices.values().next().value;
        liveBellVoices.delete(oldest);
        oldest.gain.cancelScheduledValues(now);
        oldest.gain.setTargetAtTime(0, now, 0.007);
        oldest.src.stop(Math.min(oldest.end, now + 0.035));
      }
      const voice = { src, gain: g.gain, end: start + tail };
      liveBellVoices.add(voice);
      src.onended = () => liveBellVoices.delete(voice);
    }
    return true;
  }

  function soundInstrument(ac, start, level, speed) {
    const stretch = 1 / Math.min(2.5, Math.max(1, speed));
    const pitchScale = 1 + 0.15 * (speed - 1);
    const foley = (key, gain = 1, delay = 0, jitter = 0.03, pitch = 1) => {
      playFoleyBuffer(key, Math.max(0, (start - ac.currentTime) + delay * stretch), gain * level,
        jitter, pitch * pitchScale, speed);
    };
    const tuned = (key, gain = 1) => foley(key, gain, 0, 0, 1 / pitchScale);
    return { foley, tuned };
  }

  function throwSound(foley, contact, gain, pitch = 1) {
    foley("weaponThrow", 1.12, 0, 0.03);
    foley(contact, gain, 0.20, 0.03, pitch);
  }

  const sceneSounds = {
    bell: ({foley}) => foley("bell", 1.15, 0, 0.008),
    bellWardenRing: ({foley}) => foley("bellWarden", 1.18, 0, 0.008),
    bellBreak: ({foley}) => foley("bellBreak", 1.11, 0, 0.01),
    gong: ({foley}) => foley("gong", 1.13, 0, 0.008),
    gongReveal: ({foley}) => foley("gongReveal", 0.98, 0, 0.015),
    mallet: ({foley}) => foley("malletSwing", 0.95, 0, 0.03),
    wardenBrace: ({foley}) => foley("wardenBrace", 0.92, 0, 0.04),
    wardenRush: ({foley}) => foley("wardenRush", 0.98, 0, 0.04),
    armorWallSlam: ({foley}) => foley("armorWallSlam", 0.95, 0, 0.04),
    armorStride: ({foley}) => foley("armorStride", 0.62, 0, 0.06),
    bullCharge: ({foley}) => foley("bullCharge", 0.96, 0, 0.04),
    hoof: ({foley}) => foley("hoofStep", 0.68, 0, 0.06),
    skid: ({foley}) => foley("armorWallSlam", 0.86, 0, 0.04, 0.88),
    fracture: ({foley}) => foley("shieldBreak", 0.77, 0, 0.035),
    boneShatter: ({foley}) => foley("boneShatter", 0.66, 0, 0.04),
    block: ({foley}) => foley("shieldClang", 0.86, 0, 0.05),
    whipHit: ({foley}) => foley("whipCrack", 1.02, 0, 0.04),
    flailHit: ({foley}) => foley("flailHit", 0.98, 0, 0.04),
    spearHit: ({foley}) => foley("spearHit", 0.94, 0, 0.04),
    luteHit: ({tuned}) => tuned("luteHit", 0.95),
    impact: ({foley}) => foley("bladeHit", 0.86, 0, 0.05),
    enemyDown: ({foley}) => foley("bladeHit", 0.96, 0, 0.04, 0.86),
    hurt: ({foley}) => foley("playerHurt", 1.02, 0, 0.04),
    throwHit: ({foley}) => throwSound(foley, "weaponThrowImpact", 0.93),
    throwBlocked: ({foley}) => throwSound(foley, "shieldClang", 0.76, 1.13),
    throwLand: ({foley}) => throwSound(foley, "weaponClink", 0.77),
    weaponClink: ({foley}) => foley("weaponClink", 0.78, 0, 0.04),
    weaponPickup: ({foley}) => foley("weaponPickup", 0.88, 0, 0.03),
    pair: ({foley}) => foley("buttonPair", 0.94, 0, 0.02),
    door: ({foley}) => foley("doorHeavy", 0.94, 0, 0.03),
    fuse: ({foley}) => foley("bombFuse", 0.90, 0, 0.04),
    blast: ({foley}) => foley("bombExplode", 1.14, 0, 0.03),
    lute: ({tuned}) => tuned("lutePickup", 0.98),
    food: ({foley}) => foley("foodCrunch", 0.98, 0, 0.03),
    fearScroll: ({foley}) => foley("fearScroll", 1.00, 0, 0.02),
    stars: ({foley}) => foley("weaponThrow", 0.82, 0, 0.03, 1.52),
    fireball: ({foley}) => foley("fireWarn", 1.10, 0, 0.04, 1.07),
    specterWail: ({foley}) => foley("specterWail", 0.82, 0, 0.04),
    duetFinale: ({tuned}) => tuned("duetFinale", 0.90),
    reverseWarn: ({tuned}) => tuned("reverseWarn", 0.42),
    reverse: ({tuned}) => tuned("reverseCast", 0.62),
    fireWarn: ({tuned}) => tuned("crossFireWarn", 0.57),
    fire: ({tuned}) => tuned("fireRoar", 0.89),
    iceWarn: ({tuned}) => tuned("iceWarn", 0.55),
    iceLock: ({foley}) => foley("iceLock", 1.08, 0, 0.03),
    iceLockEnemy: ({foley}) => foley("iceLock", 0.75, 0, 0.035, 0.85),
    iceThaw: ({foley}) => foley("iceThaw", 0.84, 0, 0.04),
    summon: ({foley}) => foley("summonWarn", 0.76, 0, 0.04),
    summonCast: ({foley}) => foley("summonCast", 0.96, 0, 0.03),
    conductorSummon: ({tuned}) => tuned("conductorSummonWarn", 0.59),
    conductorSummonCast: ({tuned}) => tuned("conductorSummonCast", 0.88),
    iceCast: ({tuned}) => tuned("iceShatter", 0.87),
    purpleBlast: ({tuned}) => tuned("purpleBlast", 0.94),
    windWarn: ({tuned}) => tuned("dissonanceWarn", 0.54),
    windEnd: ({tuned}) => tuned("dissonanceCast", 0.78),
    windBlocked: ({foley}) => foley("windBlocked", 0.72, 0, 0.05),
    blastWarn: ({tuned}) => tuned("purpleCharge", 0.63),
    wind: ({tuned}) => tuned("dissonanceWind", 0.77),
    mageWind: ({foley}) => foley("mageWind", 0.86, 0, 0.04),
    warp: ({tuned}) => tuned("cloakWarp", 0.61),
    conductorMelee: ({tuned}) => tuned("conductorMelee", 0.71),
    ogreRaise: ({foley}) => foley("ogreRaise", 0.86, 0, 0.04),
    hammer: ({foley}) => foley("ogreSmash", 1.08, 0, 0.03),
    dragonInhale: ({foley}) => foley("dragonInhale", 0.88, 0, 0.04),
    dragonIceInhale: ({foley}) => foley("dragonIceInhale", 0.94, 0, 0.035),
    dragonFire: ({foley}) => foley("dragonFire", 1.28, 0, 0.025),
    dragonIce: ({foley}) => foley("dragonIce", 1.06, 0, 0.03),
    grab: ({foley}) => foley("monkeyGrab", 0.96, 0, 0.04),
    struggle: ({foley}) => foley("monkeyStruggle", 0.80, 0, 0.05),
    release: ({foley}) => foley("monkeyRelease", 0.92, 0, 0.04),
    stage: ({foley}) => foley("stageChange", 1.02, 0, 0.01),
    win: ({foley}) => foley("victory", 1.06, 0, 0.01),
    loss: ({foley}) => foley("defeat", 1.02, 0, 0.01),
    fatal: ({foley}) => {
      foley("playerHurt", 1.08, 0, 0.02);
      foley("defeat", 1.06, 0.15, 0.01);
    },
  };

  const isRinger = e => e.kind === "BELL_WARDEN" || e.kind === "DEAD_RINGER";
  const isConductor = e => e.kind === "CONDUCTOR" || e.kind === "NECRODANCER";

  const bellAccentSounds = new Set(["gong", "bellBreak", "bell", "bellWardenRing"]);

  function bellCues(events) {
    const cues = new Set();
    if (events.some(e => e.type === "GONG_STRUCK")) cues.add("gong");
    const broken = events.filter(e => e.type === "BELL_BROKEN");
    if (broken.length) cues.add("bellBreak");
    for (const e of events) {
      if (e.type !== "BELL_RUNG" || (e.bell != null && broken.some(b => b.bell === e.bell))) continue;
      const byWarden = ["dead_ringer", "bell_warden"].includes(String(e.by).toLowerCase());
      cues.add(byWarden ? "bellWardenRing" : "bell");
    }
    return [...cues];
  }

  function throwOutcome(events, throwIndex) {
    const contacts = events.slice(0, throwIndex);
    if (contacts.some(e => e.type === "ENEMY_DAMAGED" && e.source === "WEAPON_THROW")) return "throwHit";
    const shieldEvents = ["ENEMY_SHIELD_BLOCKED", "ENEMY_SHIELD_BROKEN", "ENEMY_DISMOUNTED"];
    if (contacts.some(e => (e.type === "BLOCKED_HIT" && e.source === "WEAPON_THROW") || shieldEvents.includes(e.type))) return "throwBlocked";
    return "throwLand";
  }

  function naturalThaws(prev, frame) {
    if (!prev || prev.stage !== frame.stage) return [];
    const thawed = frame.events?.filter(e => e.type === "THAWED") || [];
    const expired = (previous, latest, field) => (latest || [])
      .filter(a => !a.frozen && a.hp !== 0 && previous?.some(b => b.id === a.id && b.frozen) &&
        !thawed.some(ev => ev[field] === a.id))
      .map(a => ({ type: "THAWED", [field]: a.id }));
    return [...expired(prev.players, frame.players, "player"), ...expired(prev.enemies, frame.enemies, "enemy")];
  }

  // Ordered by what a spectator needs to hear when several things happen on the same beat.
  function sceneCues(prev, frame, rate) {
    if (!frame || rate > 4) return [];
    const leads = new Set();
    const cues = new Set();
    const events = frame.events || [];
    const has = type => events.some(e => e.type === type);
    const skill = name => events.some(e => e.type === "SKILL" && e.skill === name);
    const resolved = name => events.some(e => e.type === "FIELD_RESOLVED" && e.kind === name);
    const sameStage = prev && prev.stage === frame.stage;
    const oldEnemies = sameStage ? prev.enemies || [] : [];
    const enemies = frame.enemies || [];
    const boss = enemies.find(isConductor);
    const oldBoss = oldEnemies.find(isConductor);
    const warning = frame.encounter?.field_warning;
    const newWarning = warning && (warning.kind !== prev?.encounter?.field_warning?.kind ||
      warning.resolves_on !== prev?.encounter?.field_warning?.resolves_on);
    const newTell = name => enemies.some(e => e.telegraph === name &&
      !oldEnemies.some(old => old.id === e.id && old.telegraph === name));
    const completed = name => oldBoss?.telegraph === name && boss?.id === oldBoss.id &&
      boss.hp === oldBoss.hp && boss.telegraph !== name && oldBoss.telegraph_data?.resolves_on === prev.turn_id;

    // Throw contacts are emitted before the THROW summary and before enemies take their turns.
    const throwIndex = events.findIndex(e => e.type === "THROW");
    const throwCue = throwIndex >= 0 ? throwOutcome(events, throwIndex) : null;
    if (prev?.stage === "ringer" && frame.stage === "duet") return throwCue ? [throwCue, "stage"] : ["stage"];

    // A refreshed timer does not make an already frozen actor freeze again.
    const oldPlayers = sameStage ? prev.players || [] : [];
    const players = frame.players || [];
    const gainedIce = (latest, previous) => latest.some(a => a.frozen && !previous.find(b => b.id === a.id)?.frozen);
    const frozenEvents = events.filter(e => e.type === "FROZEN");
    const untrackedFreeze = frozenEvents.some(e => e.player == null && e.enemy == null);
    const playerFrozen = (sameStage && gainedIce(players, oldPlayers)) ||
      untrackedFreeze || (!prev && frozenEvents.some(e => e.player != null)) ||
      (has("ICE_HIT") && frozenEvents.length === 0);
    const enemyFrozen = (sameStage && gainedIce(enemies, oldEnemies)) || (!prev && frozenEvents.some(e => e.enemy != null));
    const thawed = has("THAWED") || naturalThaws(prev, frame).length > 0;

    for (const key of bellCues(events)) leads.add(key);
    if (has("GONG_REVEALED") && !has("BELL_BROKEN") && !has("BELL_RUNG")) leads.add("gongReveal");
    if (has("DUET_FINALE")) leads.add("duetFinale");
    if (has("LUTE_PICKED_UP")) leads.add("lute");
    if (has("STAGE_SECTION_COLLAPSED") || has("BOMB_EXPLODED")) leads.add("blast");
    if (skill("DRAGON_BREATH")) leads.add("dragonFire");
    if (skill("ICE_BREATH")) leads.add("dragonIce");
    if (completed("ICE")) leads.add("iceCast");
    if (playerFrozen) leads.add("iceLock");
    else if (enemyFrozen) leads.add("iceLockEnemy");
    if (throwCue) leads.add(throwCue);
    if (skill("OGRE_SMASH")) leads.add("hammer");
    if (completed("SUMMON")) leads.add("conductorSummonCast");
    if (completed("PURPLE_BLAST")) leads.add("purpleBlast");
    if (resolved("CROSS_FIRE") || completed("CROSS_FIRE_LOCKED")) leads.add("fire");
    if (has("REVERSE") || has("INVERTED") || resolved("REVERSE")) leads.add("reverse");
    if (has("DISSONANCE_WIND")) leads.add("wind");
    if (completed("DISSONANCE")) leads.add("windEnd");
    if (has("GRAB")) leads.add("grab");
    if (has("GRAB_RELEASE")) leads.add("release");
    if (newTell("DRAGON_BREATH")) leads.add("dragonInhale");
    if (newTell("ICE_BREATH")) leads.add("dragonIceInhale");
    if (has("ENEMY_CHARGE")) leads.add("bullCharge");
    if (has("RINGER_CHARGE") && !has("GONG_STRUCK") && !has("BELL_BROKEN")) {
      const charge = events.find(e => e.type === "RINGER_CHARGE");
      const running = oldEnemies.some(e => isRinger(e) && e.telegraph === "RINGER_CHARGING");
      const stopped = charge.from && charge.to && charge.from.x === charge.to.x && charge.from.y === charge.to.y;
      if (has("CHARGE_BLOCKED") || (running && stopped)) leads.add("armorWallSlam");
      else if (!running) leads.add("wardenRush");
      else cues.add("armorStride");
    }
    if (has("GRAB_STRUGGLE") && !has("GRAB_RELEASE")) cues.add("struggle");

    if (thawed) leads.add("iceThaw");
    const item = events.find(e => e.type === "ITEM_USED")?.item;
    if (item === "scroll_fear") cues.add("fearScroll");
    if (item === "scroll_fireball") cues.add("fireball");
    if (item === "throwing_stars") cues.add("stars");
    const wake = events.slice(throwIndex + 1).find(e => e.type === "RINGER_WOKE");
    if (wake) cues.add(wake.reason === "hit" ? "fracture" : "armorWallSlam");
    if ((boss?.telegraph === "REVERSE" && oldBoss?.telegraph !== "REVERSE") || (newWarning && warning.kind === "REVERSE")) cues.add("reverseWarn");
    if (newTell("CROSS_FIRE_LOCKED") || (newWarning && warning.kind === "CROSS_FIRE")) cues.add("fireWarn");
    if (newTell("ICE")) cues.add("iceWarn");
    if (newTell("SUMMON")) cues.add("conductorSummon");
    if (has("BELL_RESUMMON_WARNING")) cues.add("summon");
    if (has("BELL_RESUMMONED") || has("RINGER_REINFORCEMENT")) cues.add("summonCast");
    if (newTell("PURPLE_BLAST")) cues.add("blastWarn");
    if (newTell("DISSONANCE")) cues.add("windWarn");
    if (has("MAGE_WIND") && !leads.has("wind")) cues.add("mageWind");
    else if (has("MAGE_WIND_BLOCKED") && !leads.has("wind")) cues.add("windBlocked");
    if ((has("CONDUCTOR_TELEPORT") || has("NECRODANCER_TELEPORT")) && !leads.has("purpleBlast") && !leads.has("duetFinale")) cues.add("warp");
    if (events.some(e => e.type === "PLAYER_DAMAGED" &&
      ["CONDUCTOR_MELEE", "NECRODANCER_MELEE"].includes(e.source))) cues.add("conductorMelee");
    if (has("PLAYER_DAMAGED")) cues.add("hurt");
    if (has("FOOD_USED")) cues.add("food");
    if (has("WEAPON_PICKED_UP")) cues.add("weaponPickup");
    else if (has("WEAPON_RELOCATED") && !throwCue) cues.add("weaponClink");
    if (has("BUTTON_PAIR_ACTIVATED")) cues.add("pair");
    if (has("ENTRY_ACTIVATED") || has("ENTRY_SEALED")) cues.add("door");
    if (newTell("RINGER_CHARGE")) cues.add("wardenBrace");
    if (newTell("OGRE_SMASH")) cues.add("ogreRaise");
    if (newTell("MALLET_RAISED")) cues.add("mallet");
    if (sameStage && enemies.some(e => e.kind === "RIFT_SPECTER" && !oldEnemies.some(o => o.id === e.id) &&
      !events.some(spawn => spawn.enemy === e.id && ["BELL_RESUMMONED", "RINGER_REINFORCEMENT"].includes(spawn.type)))) {
      cues.add("specterWail");
    }
    if (rate <= 2) {
      if (has("ENEMY_STUNNED")) cues.add("skid");
      else if (!leads.has("bullCharge") && enemies.some(e => e.kind?.endsWith("MINOTAUR") && e.charge_dir &&
        oldEnemies.some(old => e.id === old.id && old.charge_dir && (e.x !== old.x || e.y !== old.y)))) cues.add("hoof");
      if (has("STAGE_BOMB_ARMED") || has("BOMB_PLACED")) cues.add("fuse");
      const meleeEvents = events.slice(throwIndex + 1);
      const dmgEv = meleeEvents.find(e => e.type === "ENEMY_DAMAGED" &&
        ["lead", "partner", "cadence", "dorian", "golden_lute"].includes(e.source) &&
        !events.some(g => g.type === "GRAB_STRUGGLE" && g.enemy === e.enemy && g.player === e.source));
      const luteBossHit = (boss || oldBoss) && meleeEvents.some(e => e.type === "ENEMY_DAMAGED" &&
        e.source === "golden_lute" && e.enemy === (boss || oldBoss).id);
      if (luteBossHit) leads.add("luteHit");
      if (meleeEvents.some(e => ["ENEMY_SHIELD_BROKEN", "ENEMY_DISMOUNTED"].includes(e.type))) cues.add("fracture");
      else if (meleeEvents.some(e => e.type === "ENEMY_BEHEADED" ||
        (e.type === "ENEMY_DEFEATED" && String(e.kind || "").includes("SKELETON")))) cues.add("boneShatter");
      else if (meleeEvents.some(e => e.type === "ENEMY_DEFEATED" && e.kind === "RIFT_SPECTER")) cues.add("specterWail");
      else if (meleeEvents.some(e => ["ENEMY_SHIELD_BLOCKED", "BLOCKED_HIT", "DAMAGE_BLOCKED", "BOSS_SHIELDED", "LUTE_REPELLED"].includes(e.type))) cues.add("block");
      else if (dmgEv) {
        let wepCue = meleeEvents.some(e => e.type === "ENEMY_DEFEATED" && e.enemy === dmgEv.enemy) ? "enemyDown" : "impact";
        if (dmgEv.source === "golden_lute") wepCue = "luteHit";
        else {
          const striker = (sameStage ? prev.players || players : players).find(p => p.id === dmgEv.source);
          const weapon = String(striker?.weapon || "").replace(/^titanium_/, "");
          if (weapon === "whip") wepCue = "whipHit";
          else if (weapon === "flail") wepCue = "flailHit";
          else if (weapon === "spear") wepCue = "spearHit";
          else if (weapon === "golden_lute") wepCue = "luteHit";
        }
        cues.add(wepCue);
      } else if (has("BELL_WAVE_SPAWNED") && !has("BELL_RUNG")) {
        cues.add("summon");
      }
    }
    const maxCues = rate > 2 ? 2 : 3;
    const combined = [...new Set([...leads, ...cues])];
    if (frame.type === "result" && (frame.outcome === "WIN" || frame.outcome === "DEATH")) {
      const endCue = frame.outcome === "WIN" ? "win" : has("PLAYER_DAMAGED") ? "fatal" : "loss";
      const actions = combined.filter(key => !["hurt", "iceLockEnemy", "iceThaw", "dragonInhale", "dragonIceInhale"].includes(key));
      return [...actions.slice(0, maxCues - 1), endCue];
    }
    if (rate > 2) return leads.size ? [...leads].slice(0, maxCues) : [...cues].slice(0, 1);
    const selected = combined.slice(0, maxCues);
    if (selected.includes("luteHit") && cues.has("hurt") && !selected.includes("hurt")) {
      const secondary = selected.findIndex(key => key === "windBlocked" || key === "warp");
      if (secondary >= 0) selected[secondary] = "hurt";
    }
    return selected;
  }

  function planSceneMix(cues, rate) {
    const stretch = 1 / Math.min(rate, 2.5);
    const iceRelease = cues.findIndex(key => key === "dragonIce" || key === "iceCast");
    const iceLocked = cues.some(key => key.startsWith("iceLock"));
    const bellCount = cues.filter(key => bellAccentSounds.has(key)).length;
    return cues.map((key, i) => {
      let delay = i * 0.041;
      const bellAccent = bellAccentSounds.has(key);
      if (bellAccent) delay = 0.012 + i * 0.083;
      else if (bellCount) delay = Math.max(delay, bellCount * 0.096 + (i - bellCount) * 0.033);
      if (key.startsWith("iceLock") && iceRelease >= 0) delay = Math.max(delay, iceRelease * 0.041 + 0.14);
      if (key === "iceThaw" && iceRelease >= 0 && iceLocked) delay = Math.max(delay, iceRelease * 0.041 + 0.23);
      if (["win", "loss", "fatal"].includes(key) && i > 0) delay = Math.max(delay, 0.19);
      if (["stage", "win", "summonCast", "conductorSummonCast"].includes(key) && cues[0]?.startsWith("throw")) delay = 0.29;
      const level = accentSounds.has(key) ? 1.22 / Math.sqrt(1 + i * 0.40) : i === 0 ? 1 : 0.68;
      return { key, offset: delay * stretch, level };
    });
  }

  function playSceneSounds(cues, rate) {
    const ac = audio.ctx;
    if (!cues.length || rate > 4 || !audio.sfxEnabled || !ac || ac.state !== "running") return;
    audio.foley ??= makeFoleyKit(ac);
    const now = ac.currentTime;
    const plan = planSceneMix(cues, rate);
    const lastBell = plan.findLast(entry => bellAccentSounds.has(entry.key));
    const accented = cues.some(key => accentSounds.has(key));
    const dragonTell = cues.some(key => key === "dragonInhale" || key === "dragonIceInhale");
    if (accented || dragonTell) {
      const gain = audio.musicDuck.gain;
      if (typeof gain.cancelAndHoldAtTime === "function") gain.cancelAndHoldAtTime(now);
      else {
        const current = gain.value;
        gain.cancelScheduledValues(now);
        gain.setValueAtTime(current, now);
      }
      const stretch = 1 / Math.min(rate, 2.5);
      const duck = lastBell ? 0.38 : accented ? 0.48 : 0.69;
      const hold = lastBell ? now + lastBell.offset + 0.19 * stretch : now + 0.24 * stretch;
      gain.linearRampToValueAtTime(duck, now + (lastBell ? 0.006 : 0.012));
      gain.setValueAtTime(duck, hold);
      gain.linearRampToValueAtTime(1, hold + (lastBell ? 0.18 : 0.12) * stretch);
    }
    for (const { key, offset, level } of plan) {
      sceneSounds[key](soundInstrument(ac, now + offset, level, rate));
    }
  }
  const accentSounds = new Set([
    "gong", "bellBreak", "bell", "bellWardenRing", "gongReveal", "duetFinale", "lute", "blast",
    "throwHit", "throwBlocked", "throwLand", "iceLock", "stage", "win", "loss", "fatal",
    "hammer", "dragonFire", "dragonIce", "bullCharge", "wardenRush", "armorWallSlam",
    "grab", "release", "summonCast", "conductorSummonCast", "iceCast", "purpleBlast", "wind", "mageWind", "windEnd", "fire"
  ]);

  let speechByFrame = new Map();

  function buildBossSpeechTimeline(frames) {
    const map = new Map();
    if (!Array.isArray(frames) || !frames.length) return map;

    let lastAnyStep = -999;
    const lastByKey = new Map();
    const countByKey = new Map();
    const countByVoice = new Map();
    let bossDamagedOnce = false;
    let stageCurseDone = false;
    let lowHpCurseDone = false;

    const canEmit = (idx, key, minGlobalGap, minKeyGap, maxPerMatch = 99, priority = 5) => {
      if ((countByKey.get(key) || 0) >= maxPerMatch) return false;
      if (priority < 9 && idx - lastAnyStep < minGlobalGap) return false;
      if (idx - (lastByKey.get(key) ?? -999) < minKeyGap) return false;
      return true;
    };

    const emit = (idx, key, payload) => {
      map.set(idx, { key, ...payload });
      lastAnyStep = idx;
      lastByKey.set(key, idx);
      countByKey.set(key, (countByKey.get(key) || 0) + 1);
      if (payload.voice) countByVoice.set(payload.voice, (countByVoice.get(payload.voice) || 0) + 1);
    };

    for (let i = 0; i < frames.length; i++) {
      const f = frames[i];
      const prev = i > 0 ? frames[i - 1] : null;
      const boss = (f.enemies || []).find(e => e.kind === "CONDUCTOR" || e.kind === "BELL_WARDEN");
      const evs = f.events || [];
      const hasEv = t => evs.some(ev => ev.type === t);

      if (f.stage === "duet") {
        // P10: Match finale outcome lines (always allowed)
        if (f.type === "result") {
          if (f.outcome === "WIN") {
            emit(i, "death", { kind:"CONDUCTOR", en:"NOOO...!", cn:"不可能……！", voice:"vo_nec_death", gain:0.46, priority:10 });
          } else if (f.outcome === "DEATH") {
            emit(i, "tryagain_end", { kind:"CONDUCTOR", en:"TRY AGAIN!", cn:"再来吧，这可太有趣了……", voice:"vo_tryagain_2", gain:0.46, priority:10 });
          }
          continue;
        }
        // P9: Iconic signature story moments (1x each)
        if (hasEv("LUTE_PICKED_UP")) {
          emit(i, "givelute", { kind:"CONDUCTOR", en:"GIVE ME THAT LUTE!", cn:"把金琴还给我！", voice:"vo_givelute", gain:0.50, priority:9 });
          continue;
        }
        if (hasEv("DUET_FINALE")) {
          emit(i, "luteismine", { kind:"CONDUCTOR", en:"THE LUTE IS MINE!", cn:"黄金鲁特琴是我的！", voice:"vo_luteismine", gain:0.50, priority:9 });
          continue;
        }

        if (!boss || boss.kind !== "CONDUCTOR") continue;
        const prevBoss = prev?.stage === "duet" ? (prev.enemies || []).find(e => e.id === boss.id) : null;
        const t = boss.telegraph || "";
        const isNewTel = Boolean(t) && (!prevBoss || prevBoss.telegraph !== t);

        // Rare "CURSE YOU!" strictly reserved for true rage moments (max 2x per match, >=28 beats apart!)
        const collapseEv = evs.find(ev => ev.type === "STAGE_SECTION_COLLAPSED");
        if (collapseEv && (collapseEv.section >= 3) && !stageCurseDone && canEmit(i, "curse", 5, 28, 2, 8)) {
          stageCurseDone = true;
          emit(i, "curse", { kind:"CONDUCTOR", en:"CURSE YOU!", cn:"竟敢炸毁我的舞台！", voice:"vo_curseyou", gain:0.46, priority:8 });
          continue;
        }

        const bossHit = evs.some(ev => ev.type === "ENEMY_DAMAGED" && ev.enemy === boss.id);
        if (bossHit) {
          const isFirstHit = !bossDamagedOnce;
          bossDamagedOnce = true;
          if (!lowHpCurseDone && (boss.hp <= 2 || isFirstHit) && canEmit(i, "curse", 6, 28, 2, 8)) {
            if (boss.hp <= 2) lowHpCurseDone = true;
            emit(i, "curse", { kind:"CONDUCTOR", en:"CURSE YOU!", cn:"可恶的凡人！", voice:"vo_curseyou", gain:0.46, priority:8 });
            continue;
          }
        }

        // Taunting "TRY AGAIN!" lines when blocking hits without Lute, hurting a player, or teleporting away (max 2x per fight!)
        const blockedBoss = evs.some(ev => ev.type === "BLOCKED_HIT");
        if (blockedBoss && canEmit(i, "tryagain", 8, 28, 2, 7)) {
          const n = countByKey.get("tryagain") || 0;
          emit(i, "tryagain", n === 0
            ? { kind:"CONDUCTOR", en:"TRY AGAIN!", cn:"再来啊！这可太有趣了。", voice:"vo_tryagain_2", gain:0.45, priority:7 }
            : { kind:"CONDUCTOR", en:"TRY AGAIN, MY PETS...", cn:"再来吧，我的小宠物们……", voice:"vo_tryagain_1", gain:0.44, priority:7 });
          continue;
        }
        if ((hasEv("PLAYER_DAMAGED") || hasEv("CONDUCTOR_TELEPORT")) && canEmit(i, "tryagain", 12, 34, 2, 6)) {
          const n = countByKey.get("tryagain") || 0;
          emit(i, "tryagain", n === 0
            ? { kind:"CONDUCTOR", en:"TRY AGAIN, MY PETS...", cn:"再来吧，我的小宠物们……", voice:"vo_tryagain_1", gain:0.44, priority:6 }
            : { kind:"CONDUCTOR", en:"TRY AGAIN!", cn:"再来啊！这可太有趣了。", voice:"vo_tryagain_2", gain:0.45, priority:6 });
          continue;
        }

        // Spell & Summon telegraphs (paced cleanly so every line lands with breathing room!)
        if (isNewTel) {
          if (t === "SUMMON" && canEmit(i, "summon", 7, 10, 6, 7)) {
            const n = countByKey.get("summon") || 0;
            const variants = [
              { en:"REANIMATE!", cn:"复生吧！", voice:"vo_reanimate_1" },
              { en:"RISE!", cn:"起来吧，亡灵！", voice:"vo_rise" },
              { en:"REANIMATE!", cn:"起舞吧，骸骨！", voice:"vo_reanimate_2" },
              { en:"RISE!", cn:"听我号令！", voice:"vo_rise_2" },
              { en:"REANIMATE!", cn:"复生吧！", voice:"vo_reanimate_3" },
            ];
            const pick = variants[n % variants.length];
            emit(i, "summon", { kind:"CONDUCTOR", ...pick, gain:0.46, priority:7 });
            continue;
          }
          if (t === "PURPLE_BLAST" && canEmit(i, "laugh", 8, 18, 4, 7)) {
            const n = countByKey.get("laugh") || 0;
            emit(i, "laugh", n % 2 === 0
              ? { kind:"CONDUCTOR", en:"HA HA HA!", cn:"哈哈哈！", voice:"vo_laugh", gain:0.44, priority:7 }
              : { kind:"CONDUCTOR", en:"HEH HEH HEH...", cn:"哼哼哈哈哈……", voice:"vo_laugh_1", gain:0.44, priority:7 });
            continue;
          }
          if (t === "REVERSE" && canEmit(i, "laugh", 12, 24, 3, 6)) {
            const n = countByKey.get("laugh") || 0;
            emit(i, "laugh", { kind:"CONDUCTOR", en:"HEH HA HA!", cn:"乱了节拍吧！", voice: n % 2 ? "vo_laugh" : "vo_laugh_1", gain:0.42, priority:6 });
            continue;
          }
          if (t === "DISSONANCE" && canEmit(i, "dissonance", 10, 22, 3, 6)) {
            const n = countByKey.get("dissonance") || 0;
            emit(i, "dissonance", { kind:"CONDUCTOR", en:"OUT OF TUNE!", cn:"休想合拍！", voice: n % 2 ? "vo_cast_2b" : "vo_cast_2", gain:0.42, priority:6 });
            continue;
          }
          if (t === "ICE" && canEmit(i, "ice", 10, 22, 3, 6)) {
            const n = countByKey.get("ice") || 0;
            emit(i, "ice", { kind:"CONDUCTOR", en:"FREEZE!", cn:"冻结吧！", voice: n % 2 ? "vo_cast_1b" : "vo_cast_1", gain:0.42, priority:6 });
            continue;
          }
          if (t === "CROSS_FIRE" && canEmit(i, "fire", 10, 24, 3, 6)) {
            const n = countByKey.get("fire") || 0;
            emit(i, "fire", { kind:"CONDUCTOR", en:"BURN!", cn:"化为灰烬！", voice: n % 2 ? "vo_cast_2b" : "vo_cast_2", gain:0.42, priority:6 });
            continue;
          }
        }
      } else if (f.stage === "ringer" && boss && boss.kind === "BELL_WARDEN") {
        const prevBoss = prev?.stage === "ringer" ? (prev.enemies || []).find(e => e.id === boss.id) : null;
        if (hasEv("GONG_STRUCK")) {
          emit(i, "gong", { kind:"BELL_WARDEN", en:"NGH...!", cn:"唔……！", voice:null, gain:0, priority:8 });
        } else if (boss.telegraph === "MALLET_RAISED" && (!prevBoss || prevBoss.telegraph !== "MALLET_RAISED") && canEmit(i, "mallet", 12, 18, 4, 5)) {
          emit(i, "mallet", { kind:"BELL_WARDEN", en:"TOLL THE BELL...", cn:"钟声将响……", voice:null, gain:0, priority:5 });
        } else if (boss.telegraph === "RINGER_CHARGE" && (!prevBoss || prevBoss.telegraph !== "RINGER_CHARGE") && canEmit(i, "charge", 14, 22, 3, 4)) {
          emit(i, "charge", { kind:"BELL_WARDEN", en:"CHARGE!", cn:"冲锋！", voice:null, gain:0, priority:4 });
        }
      }
    }
    return map;
  }

  function getBossSpeechAt(frameIdx) {
    return speechByFrame.get(frameIdx) || null;
  }

  function activeBossBubble(curStep) {
    if (!data) return null;
    const curStage = data.frames[curStep]?.stage;
    for (let age = 0; age <= 3; age++) {
      const idx = curStep - age;
      if (idx < 0 || data.frames[idx]?.stage !== curStage) break;
      const sp = getBossSpeechAt(idx);
      if (sp) return { ...sp, age };
    }
    return null;
  }

  function playEventSfx(prevF, nextF, rate, curStep = step) {
    if (!audio.sfxEnabled || !nextF) return;
    const ac = ensureAudio();
    if (!ac || ac.state !== "running") return;
    const events = nextF.events || [];
    if (rate > 4) return;

    const cues = sceneCues(prevF, nextF, rate);
    // Public upload build (no embedded copyrighted samples): use full acoustic foley kit!
    if (audio.sfxBuffers.size === 0) {
      playSceneSounds(cues, rate);
      return;
    }

    // Priority-ordered deduplicated cue queue (max 3 distinct gentle sounds per beat so it never gets loud or muddy!)
    const queue = [];
    const seen = new Set();
    const pushCue = (key, gain, jitter = 0.03) => {
      if (seen.has(key) || queue.length >= 3) return;
      if (!audio.sfxBuffers.has(key)) return;
      seen.add(key);
      queue.push([key, gain, jitter]);
    };

    const byType = new Map();
    for (const ev of events) {
      if (!byType.has(ev.type)) byType.set(ev.type, []);
      byType.get(ev.type).push(ev);
    }

    // Boss iconic voice lines (paced by buildBossSpeechTimeline + 3-beat playback safety cooldown)
    if (rate <= 2.5) {
      if (curStep === 1 && nextF.stage === "ringer" && audio.sfxBuffers.has("vo_announcer_ringer")) {
        pushCue("vo_announcer_ringer", 0.38, 0);
        audio.lastVoiceStep = curStep;
      }
      const speech = getBossSpeechAt(curStep);
      if (speech?.voice && (speech.priority >= 9 || Math.abs(curStep - audio.lastVoiceStep) >= 3)) {
        if (audio.sfxBuffers.has(speech.voice)) {
          pushCue(speech.voice, speech.gain ?? 0.48, 0);
          audio.lastVoiceStep = curStep;
        }
      }
    }

    // P0: High-impact signature dungeon cues (bombs, explosions, player hit, gong, bells, loot, food, finish)
    if (nextF.type === "result") {
      if (nextF.outcome === "DEATH") pushCue("player_death", 0.48, 0);
      else if (nextF.outcome === "WIN") pushCue("vo_nec_death", 0.44, 0);
    }
    if (byType.has("STAGE_SECTION_COLLAPSED")) pushCue("bomb_explode", 0.50, 0.02);
    if (byType.has("GONG_STRUCK")) pushCue("gong_strike", 0.48, 0);
    if (byType.has("BELL_BROKEN")) pushCue("bell_break", 0.46, 0.02);
    if (byType.has("PLAYER_DAMAGED")) pushCue("player_hit", 0.52, 0.04);
    if (byType.has("LUTE_PICKED_UP")) pushCue("pickup_lute", 0.48, 0);
    if (byType.has("FOOD_USED")) pushCue("food", 0.46, 0.02);
    if (byType.has("BELL_RUNG")) pushCue("bell_ring", 0.44, 0.02);
    if (byType.has("STAGE_BOMB_ARMED")) pushCue("bomb_lit", 0.42, 0.02);

    // P1: Skills, teleports, throws, doors, ice, newly started Boss/Elite windups
    if (byType.has("SKILL")) {
      for (const ev of byType.get("SKILL")) {
        if (ev.skill === "DRAGON_BREATH") pushCue("dragon_fire", 0.46, 0.03);
        else if (ev.skill === "ICE_BREATH") pushCue("ice_hit", 0.42, 0.03);
        else if (ev.skill === "OGRE_SMASH") pushCue("ogre_down", 0.48, 0.03);
        else pushCue("bomb_explode", 0.40, 0.03);
      }
    }
    if (byType.has("ICE_HIT") || byType.has("FROZEN")) pushCue("ice_hit", 0.40, 0.03);
    if (byType.has("CONDUCTOR_TELEPORT")) pushCue("teleport", 0.42, 0.03);
    if (byType.has("THROW")) pushCue("throw", 0.44, 0.04);
    if (byType.has("WEAPON_PICKED_UP")) pushCue("pickup_lute", 0.40, 0.03);
    if (byType.has("ENTRY_ACTIVATED") || byType.has("BUTTON_PAIR_ACTIVATED")) pushCue("door_open", 0.42, 0.02);
    if (byType.has("ENTRY_SEALED")) pushCue("door_close", 0.42, 0.02);
    if (byType.has("ITEM_USED")) pushCue("fear", 0.42, 0);
    if (byType.has("MAGE_WIND") || byType.has("DISSONANCE_WIND")) pushCue("wind", 0.36, 0.03);
    if (byType.has("GRAB")) pushCue("grab", 0.42, 0.03);
    if (byType.has("ENEMY_CHARGE")) pushCue("mino_charge", 0.40, 0.03);
    if (byType.has("ENEMY_STUNNED")) pushCue("mino_stun", 0.44, 0.02);

    // Newly entered Boss / Dragon / Ogre windup tells & Ghoul appearance
    if (prevF && prevF.stage === nextF.stage && rate <= 2) {
      const prevTel = new Map((prevF.enemies || []).map(e => [e.id, e.telegraph || ""]));
      const prevIds = new Set((prevF.enemies || []).map(e => e.id));
      for (const e of nextF.enemies || []) {
        if (e.kind === "RIFT_SPECTER" && !prevIds.has(e.id)) pushCue("ghoul_cry", 0.42, 0.03);
        const t = e.telegraph || "";
        if (!t || prevTel.get(e.id) === t) continue;
        if (t === "MALLET_RAISED") pushCue("bell_prep", 0.46, 0.02);
        else if (t === "RINGER_CHARGE") pushCue("ringer_charge", 0.40, 0.02);
        else if (t === "DRAGON_BREATH" || t === "ICE_BREATH") pushCue("dragon_prefire", 0.42, 0.03);
        else if (t === "OGRE_SMASH") pushCue("ogre_up", 0.40, 0.03);
      }
    }

    // P2: Regular melee hits, shield clangs, deaths (skip noisy spam at >2.5x fast-forward)
    if (rate <= 2.5) {
      if (byType.has("ENEMY_SHIELD_BROKEN") || byType.has("ENEMY_DISMOUNTED")) pushCue("shield_break", 0.42, 0.03);
      else if (byType.has("ENEMY_SHIELD_BLOCKED")) pushCue("shield_hit", 0.36, 0.04);
      else if (byType.has("BLOCKED_HIT")) pushCue("ringer_armor", 0.34, 0.04);

      if (byType.has("ENEMY_DEFEATED")) {
        const ev = byType.get("ENEMY_DEFEATED")[0];
        if (ev.kind === "RIFT_SPECTER") pushCue("ghoul_death", 0.42, 0.02);
        else if (String(ev.kind || "").includes("SKELETON")) pushCue("skel_death", 0.34, 0.05);
        else pushCue("enemy_hit", 0.36, 0.05);
      } else if (byType.has("ENEMY_BEHEADED")) {
        pushCue("skel_death", 0.32, 0.05);
      } else if (byType.has("ENEMY_DAMAGED")) {
        const ev = byType.get("ENEMY_DAMAGED")[0];
        const hitBoss = (nextF.enemies || []).find(e => e.id === ev.enemy && e.kind === "CONDUCTOR");
        if (hitBoss) {
          pushCue("conductor_hit", 0.42, 0.03);
          const speechNow = getBossSpeechAt(curStep);
          if (!speechNow?.voice && Math.abs(curStep - audio.lastVoiceStep) >= 2) {
            const hurts = ["vo_nec_hurt", "vo_nec_hurt_2", "vo_nec_hurt_3"];
            pushCue(hurts[curStep % hurts.length], 0.42, 0.02);
            audio.lastVoiceStep = curStep;
          }
        }
        else pushCue("enemy_hit", 0.32, 0.05);
      }
    }

    for (const [key, gain, jitter] of queue) playSfxSample(key, gain, jitter);
  }

  function updateAudioBadge() {
    const f = data?.frames[step];
    const st = f?.stage === "duet" ? "duet" : "ringer";
    const rate = Number($("rate").value) || 1;
    const eff = Math.round(BPM * rate);
    const has = Boolean(audio.buffers[st]);
    const musicLabel = !audio.enabled ? "音乐关" : has ? "本地配乐" : "合成配乐";
    const hasSfx = audio.sfxBuffers.size > 0 || (audio.sfxRaw && Object.keys(audio.sfxRaw).length > 0);
    const sfxLabel = !audio.sfxEnabled ? "音效关" : hasSfx ? "原版音效" : "物理拟音";
    $("audio-badge").textContent = `${musicLabel} · ${sfxLabel} · ${eff} BPM`;
  }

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

  // --- Ground telegraphs ---
  function canEnterTile(tile) {
    return tile != null && !"#DSOBC".includes(tile);
  }

  function canOgreStrikeThroughTile(tile) {
    return tile != null && !"#DO".includes(tile);
  }

  function canRedBreathPassTile(tile) {
    return tile != null && !"#DSO".includes(tile);
  }

  function traceTelegraphRay(map, from, dx, dy, range, { canEnter = canEnterTile, hitBell = false, stopAfter } = {}) {
    const cells = [];
    if (!dx && !dy) return cells;
    for (let step = 1; step <= range; step++) {
      const x = from.x + dx * step, y = from.y + dy * step;
      const tile = map[y]?.[x];
      if (!canEnter(tile)) {
        if (hitBell && tile === "B") cells.push({ x, y });
        break;
      }
      cells.push({ x, y });
      if (stopAfter?.(x, y, tile)) break;
    }
    return cells;
  }

  function legacyIceFanCells(map, from, dx, dy, halfWidths) {
    const cells = [];
    if (!dx && !dy) return cells;
    let open = new Set([0]);
    for (let depth = 1; depth <= halfWidths.length; depth++) {
      const next = new Set();
      const previousHalfWidth = halfWidths[depth - 2] ?? 0;
      for (let off = -halfWidths[depth - 1]; off <= halfWidths[depth - 1]; off++) {
        const predecessor = Math.max(-previousHalfWidth, Math.min(previousHalfWidth, off));
        const x = from.x + dx * depth - dy * off, y = from.y + dy * depth + dx * off;
        if (!open.has(predecessor) || !canEnterTile(map[y]?.[x])) continue;
        next.add(off);
        cells.push({ x, y });
      }
      open = next;
    }
    return cells;
  }

  function computeTelegraphZones(f, turnNow) {
    const map = f.map;
    const zones = [];
    const inB = (x, y) => map[y]?.[x] != null;
    const players = (f.players || []).filter(p => p.hp == null || p.hp > 0);
    const enemies = (f.enemies || []).filter(e => e.hp == null || e.hp > 0);
    const partner = players.find(p => p.id === "partner" || p.id === "dorian");
    const actorTiles = new Set([...players, ...enemies].map(p => `${p.x},${p.y}`));

    for (const e of enemies) {
      const t = e.telegraph;
      const td = e.telegraph_data || {};
      if (!t) {
        // A minotaur attempts a single step each active beat.
        if (e.charge_dir) {
          const [dx, dy] = dirXY(e.charge_dir);
          const cells = traceTelegraphRay(map, e, dx, dy, 1, { hitBell: true });
          if (cells.length) zones.push({ cells, border:"#ffae42", style:"chargePath", dx, dy });
        }
        continue;
      }

      const rem = td.resolves_on != null ? Math.max(0, td.resolves_on - turnNow)
        : (td.through_turn != null ? Math.max(0, td.through_turn - turnNow) : null);

      if (t === "MALLET_RAISED" && td.target) {
        zones.push({
          cells:[td.target], border:"#ffe16b", style:"target",
          lineFrom:e, lineTo:td.target
        });
      } else if (t === "RINGER_CHARGE" || t === "RINGER_CHARGING") {
        const [dx, dy] = dirXY(td.direction);
        const finale = f.phase === 2 || (f.phase == null && t === "RINGER_CHARGE");
        const range = finale ? Infinity : 1;
        const cells = traceTelegraphRay(map, e, dx, dy, range, {
          hitBell: true,
          stopAfter: (_x, _y, tile) => finale && tile === "G"
        });
        const currentStop = cells.findIndex(p => actorTiles.has(`${p.x},${p.y}`));
        zones.push({
          cells, border:"#ffbe55", style:"chargePath", dx, dy, currentStop
        });
      } else if (t === "DRAGON_BREATH") {
        const [dx, dy] = dirXY(td.direction);
        const range = td.range ?? 9;
        const cells = Array.isArray(td.cells) ? td.cells : traceTelegraphRay(map, e, dx, dy, range, {
          canEnter: range > 9 ? canRedBreathPassTile : canEnterTile
        });
        zones.push({ cells, fill:"rgba(255,66,24,0.36)", border:"#ffcf5c", style:"fireLane", dx, dy, label:"喷火" });
      } else if (t === "ICE_BREATH") {
        const [dx, dy] = dirXY(td.direction);
        const cells = Array.isArray(td.cells) ? td.cells
          : legacyIceFanCells(map, td.from || e, dx, dy, td.half_widths || [0, 1, 2]);
        zones.push({ cells, fill:"rgba(74,205,255,0.34)", border:"#b5f4ff", style:"ice", label:"冰息" });
      } else if (t === "OGRE_SMASH") {
        const [dx, dy] = dirXY(td.direction);
        let cells = td.cells;
        if (!Array.isArray(cells)) {
          const halfWidth = Math.floor((td.width ?? 1) / 2);
          if (!halfWidth) {
            cells = traceTelegraphRay(map, e, dx, dy, td.range ?? 3, { canEnter: canOgreStrikeThroughTile });
          } else {
            cells = [];
            for (let lane = -halfWidth; lane <= halfWidth; lane++) {
              const from = { x: e.x - dy * lane, y: e.y + dx * lane };
              cells.push(...traceTelegraphRay(map, from, dx, dy, td.range ?? 3, { hitBell: true }));
            }
          }
        }
        zones.push({ cells, fill:"rgba(255,112,48,0.34)", border:"#ffc15c", style:"smash", label:"重砸" });
      } else if (t === "MAGE_WIND" && td.target) {
        const [dx, dy] = dirXY(td.direction);
        const target = dx || dy ? { x: e.x + dx * 2, y: e.y + dy * 2 } : td.target;
        if (Array.isArray(td.cells) ? td.cells.length > 0 : inB(target.x, target.y)) {
          const marked = td.cells?.[0] || target;
          zones.push({ cells:[marked], border:"#8df6ff", style:"target", lineFrom:marked, lineTo:e });
        }
      } else if (t === "PURPLE_BLAST") {
        const from = td.from || e;
        const rad = td.radius ?? 2;
        const cells = [];
        for (let dy = -rad; dy <= rad; dy++) for (let dx = -rad; dx <= rad; dx++) {
          const cx = from.x + dx, cy = from.y + dy;
          if (inB(cx, cy) && map[cy][cx] !== "#") cells.push({ x: cx, y: cy });
        }
        zones.push({ cells, fill:"rgba(196,68,255,0.34)", border:"#f09eff", style:"blast", label:"紫爆 " + (rem ?? "") });
      } else if (t === "ICE") {
        const from = td.from || e;
        const rng = td.range ?? 5;
        const cells = [];
        for (let dy = -rng; dy <= rng; dy++) for (let dx = -rng; dx <= rng; dx++) {
          const ax = Math.abs(dx), ay = Math.abs(dy);
          const depth = Math.max(ax, ay), width = Math.min(ax, ay);
          if (depth > 0 && depth <= rng && width <= Math.floor(depth / 2)) {
            const cx = from.x + dx, cy = from.y + dy;
            if (inB(cx, cy) && map[cy][cx] !== "#") cells.push({ x: cx, y: cy });
          }
        }
        zones.push({ cells, fill:"rgba(74,205,255,0.30)", border:"#a8f2ff", style:"ice", label:"冰扇 " + (rem ?? "") });
      } else if (t === "CROSS_FIRE") {
        const targetP = players.find(p => p.id === td.player || (td.player === "cadence" && p.id === "lead") || (td.player === "dorian" && p.id === "partner"));
        if (targetP) {
          zones.push({
            cells:[targetP], border:"#ffcf5e", style:"target", lineFrom:e, lineTo:targetP
          });
        }
      } else if (t === "CROSS_FIRE_LOCKED" && td.target) {
        const cells = [];
        for (const [dx, dy] of [[0,0],[1,0],[-1,0],[0,1],[0,-1]]) {
          const cx = td.target.x + dx, cy = td.target.y + dy;
          if (canEnterTile(map[cy]?.[cx])) cells.push({ x: cx, y: cy });
        }
        zones.push({ cells, fill:"rgba(255,74,28,0.38)", border:"#ffe06b", style:"fireCross", targetPos:td.target, label:"十字火 " + (rem ?? "") });
      } else if (t === "DISSONANCE") {
        const isPartnerStage = td.stage === "PARTNER" || td.stage === "DORIAN";
        const lc = td.lead_center || td.cadence_center;
        const pc = td.partner_center || td.dorian_center;
        if (!isPartnerStage && lc) {
          const cells = [];
          for (let dy = -1; dy <= 1; dy++) for (let dx = -1; dx <= 1; dx++) {
            const cx = lc.x + dx, cy = lc.y + dy;
            if (inB(cx, cy) && map[cy][cx] !== "#") cells.push({ x: cx, y: cy });
          }
          zones.push({ cells, fill:"rgba(235,62,155,0.34)", border:"#ff9ed8", style:"blast", targetPos:lc, label:"离开禁区 " + (rem ?? "") });
          if (partner && td.wind_dir) {
            const [wdx, wdy] = dirXY(td.wind_dir);
            zones.push({ cells:[partner], border:"#7ef0ff", style:"target", dx:wdx, dy:wdy });
          }
        } else if (isPartnerStage && pc) {
          const cells = [];
          for (let dy = -1; dy <= 1; dy++) for (let dx = -1; dx <= 1; dx++) {
            const cx = pc.x + dx, cy = pc.y + dy;
            if (inB(cx, cy) && map[cy][cx] !== "#") cells.push({ x: cx, y: cy });
          }
          zones.push({ cells, fill:"rgba(64,224,152,0.24)", border:"#78ffbe", style:"safe", targetPos:pc, label:"搭档留圈内 " + (rem ?? "") });
        }
      } else if (t === "REVERSE") {
        if (partner) {
          zones.push({ cells:[partner], border:"#f09eff", style:"target", lineFrom:e, lineTo:partner });
        }
      }
    }

    // Encounter-level stage bomb 3x3 blast zone & field_warning
    const en = f.encounter || {};
    if (en.stage_bomb?.pos) {
      const bp = en.stage_bomb.pos;
      const cells = [];
      for (let dy = -1; dy <= 1; dy++) for (let dx = -1; dx <= 1; dx++) {
        const cx = bp.x + dx, cy = bp.y + dy;
        if (inB(cx, cy) && map[cy][cx] !== "#") cells.push({ x: cx, y: cy });
      }
      zones.push({ cells, fill:"rgba(255,86,48,0.24)", border:"#ff9966", style:"blast" });
    }
    if (en.field_warning) {
      const fw = en.field_warning;
      const rem = fw.resolves_on != null ? Math.max(0, fw.resolves_on - turnNow) : "";
      if (fw.kind === "CROSS_FIRE" && Array.isArray(fw.cells)) {
        zones.push({ cells: fw.cells, fill:"rgba(255,88,30,0.34)", border:"#ffe070", style:"fireCross", label:"场域火 " + rem });
      } else if (fw.kind === "REVERSE") {
        if (partner) zones.push({ cells:[partner], border:"#e89cff", style:"target" });
      }
    }
    return zones;
  }

  function drawTelegraphTile(g, z, pulse) {
    g.save();
    g.globalAlpha = pulse;
    g.strokeStyle = z.border; g.lineWidth = 2.6;
    if (z.style === "target") {
      g.setLineDash([4, 4]);
      g.beginPath(); g.arc(32, 32, 24, 0, Math.PI * 2); g.stroke();
      dirArrow(g, z.dx, z.dy, z.border, 32, 32, 0.65);
    } else if (z.style === "chargePath") {
      g.setLineDash([5, 4]);
      g.strokeRect(5, 5, 54, 54);
      dirArrow(g, z.dx, z.dy, z.border, 32, 32, 0.72);
    } else {
      rect(g, 2, 2, 60, 60, z.fill);
      g.strokeRect(3, 3, 58, 58);
      if (z.style === "fireLane") {
        dirArrow(g, z.dx, z.dy, z.border, 32, 32, 0.72);
      } else if (z.style === "ice") {
        star4(g, 32, 32, 11, "#d9fbff");
      } else if (z.style === "fireCross") {
        star4(g, 32, 32, 10, "#ffe875");
      } else if (z.style === "smash") {
        g.strokeStyle = "#ffe082"; g.lineWidth = 2;
        g.beginPath(); g.moveTo(16, 16); g.lineTo(48, 48); g.moveTo(48, 16); g.lineTo(16, 48); g.stroke();
      } else if (z.style === "safe") {
        g.strokeStyle = "#a8ffd8"; g.lineWidth = 2.5;
        g.strokeRect(9, 9, 46, 46);
      }
    }
    g.restore();
  }

  function mageWindPath(event, frame, previous) {
    if (event.type !== "MAGE_WIND" || !event.target) return null;
    const to = event.target;
    if (event.from) return { from:event.from, to };

    // Old release events provide only the landing tile, one step away from the caster.
    for (const snapshot of [frame, previous]) {
      const caster = snapshot?.enemies?.find(e => e.id === event.enemy);
      if (!caster) continue;
      const dx = to.x - caster.x, dy = to.y - caster.y;
      if (Math.abs(dx) + Math.abs(dy) === 1) return { from:{ x:to.x + dx, y:to.y + dy }, to };
    }
    return null;
  }

  // --- Floating Telegraph Pill Badge Above Bosses & Elites (never overlaps faces!) ---
  function formatCountdown(rem, isStun = false) {
    if (rem == null) return "";
    if (isStun) return rem > 0 ? ` 剩${rem}拍` : "";
    return rem <= 0 ? "!" : ` ${rem}拍`;
  }

  function drawEnemyBadge(g, e, turnNow) {
    const isBoss = e.kind === "BELL_WARDEN" || e.kind === "CONDUCTOR";
    const isLarge = e.kind.includes("DRAGON") || e.kind === "OGRE" || e.kind.includes("MINOTAUR") || e.kind === "GIANT_BAT";
    // Crisp HP bar beneath monster
    if (e.max_hp > 1 && e.kind !== "BELL" && e.kind !== "COFFIN") {
      const bw = isBoss ? 58 : 44;
      const bx = (64 - bw) / 2;
      rect(g, bx, 56, bw, 9, "#110a16");
      rect(g, bx + 1.5, 57.5, bw - 3, 6, "#472434");
      const ratio = Math.max(0, Math.min(1, e.hp / e.max_hp));
      rect(g, bx + 1.5, 57.5, (bw - 3) * ratio, 6, e.invulnerable ? "#7994b8" : (isBoss ? "#ff5c68" : "#ff8559"));
    }
    // High-clarity Telegraph Pill Overhead (positioned cleanly clear of Boss crown/raised weapon, or beneath HP bar if near top wall!)
    if (e.telegraph) {
      const td = e.telegraph_data || {};
      const isStun = e.telegraph === "RINGER_STUNNED";
      const rem = td.resolves_on != null ? Math.max(0, td.resolves_on - turnNow)
        : (td.through_turn != null ? Math.max(0, td.through_turn - turnNow) : null);
      const shortName = {
        MALLET_RAISED:"举锤敲钟", RINGER_CHARGE:"冲锋蓄力", RINGER_CHARGING:"高速冲锋", RINGER_STUNNED:"眩晕破防",
        SUMMON:"召唤亡灵", PURPLE_BLAST:"暗紫爆震", ICE:"寒冰扇息", REVERSE:"方向反转",
        CROSS_FIRE:"十字火瞄准", CROSS_FIRE_LOCKED:"十字烈焰", DISSONANCE:"不协和音",
        DRAGON_BREATH:"红龙喷火", ICE_BREATH:"蓝龙冰息", OGRE_SMASH:"食人魔重砸", MAGE_WIND:"法师引风",
      }[e.telegraph] || e.telegraph;
      const txt = shortName + formatCountdown(rem, isStun);
      const bg = isStun ? "#154f37"
        : (e.telegraph === "ICE" || e.telegraph === "ICE_BREATH" || e.telegraph === "MAGE_WIND") ? "#103f5e"
        : (e.telegraph === "PURPLE_BLAST" || e.telegraph === "REVERSE" || e.telegraph === "SUMMON") ? "#4a1969"
        : "#731b13";
      const bd = isStun ? "#6effb8"
        : (e.telegraph === "ICE" || e.telegraph === "ICE_BREATH" || e.telegraph === "MAGE_WIND") ? "#82f0ff"
        : (e.telegraph === "PURPLE_BLAST" || e.telegraph === "REVERSE" || e.telegraph === "SUMMON") ? "#eb99ff"
        : "#ffe275";
      // Place cleanly beneath feet when near top border (y <= 2), otherwise well above the sprite's raised weapon/crown!
      const nearTop = e.y <= 2;
      const raisedExtra = (e.telegraph === "MALLET_RAISED" || (e.kind === "CONDUCTOR" && e.telegraph)) ? 14 : 0;
      const py = nearTop ? 67 : (isBoss ? (-64 - raisedExtra) : isLarge ? -50 : -24);
      g.save();
      g.font = "900 13px 'Microsoft YaHei',sans-serif";
      const tw = Math.max(54, g.measureText(txt).width + 16);
      const tx = 32 - tw / 2;
      g.fillStyle = bg; g.strokeStyle = bd; g.lineWidth = 2.4;
      g.beginPath();
      g.roundRect ? g.roundRect(tx, py, tw, 21, 6) : g.rect(tx, py, tw, 21);
      g.fill(); g.stroke();
      g.fillStyle = "#fffaf0"; g.textAlign = "center"; g.textBaseline = "middle";
      g.fillText(txt, 32, py + 11);
      g.restore();
    }
  }

  // --- 60fps Motion & Combat Particle Engine ---
  function nextRand() {
    playback.rng = (Math.imul(playback.rng, 1664525) + 1013904223) >>> 0;
    return playback.rng / 4294967296;
  }

  function spawnParticles(x, y, count, colors, spd = 55, grav = 90, life = 0.36, size = 5) {
    for (let i = 0; i < count; i++) {
      const a = (Math.PI * 2 * i) / count + (nextRand() - 0.5) * 0.7;
      const v = spd * (0.45 + nextRand() * 0.8);
      playback.particles.push({
        x, y, ox: 32 + (nextRand() - 0.5) * 16, oy: 32 + (nextRand() - 0.5) * 16,
        vx: Math.cos(a) * v, vy: Math.sin(a) * v - 22, g: grav,
        age: 0, life: life * (0.75 + nextRand() * 0.5),
        size: size * (0.7 + nextRand() * 0.6), color: colors[i % colors.length],
      });
    }
    if (playback.particles.length > 220) playback.particles.splice(0, playback.particles.length - 220);
  }

  function resetMotion() {
    playback.hopT = 1;
    playback.prevPlayers.clear();
    playback.prevEnemies.clear();
    playback.lunges.clear();
    playback.particles.length = 0;
    playback.slashes.length = 0;
    playback.swings.length = 0;
    playback.teleports.length = 0;
    playback.throws.length = 0;
    playback.rings.length = 0;
    playback.shake = 0;
    clearIntermission();
  }

  function clearIntermission() {
    playback.intermission = null;
    const ov = $("intermission");
    if (ov) ov.hidden = true;
  }

  function beginIntermission(prevF, nextF, targetStep) {
    const rate = playback.speed || 1;
    const beatsTotal = 6; // 2 beats to savor Bell Warden's final blow + 4 beats intermission card
    const effectiveBeatSec = Math.max(0.16, Math.min(0.48, BEAT_SEC / Math.min(rate, 2.2)));
    const durationSec = beatsTotal * effectiveBeatSec;
    const bannerAfterSec = 2 * effectiveBeatSec;

    // Trigger Bell Warden defeat flourish right on the Ringer board!
    const boss = (prevF.enemies || []).find(e => e.kind === "BELL_WARDEN");
    const throwEv = (nextF.events || []).find(e => e.type === "THROW" && e.from && e.pos);
    if (boss) {
      playback.rings.push({ x: boss.x, y: boss.y, age: 0, life: 0.72, color: "#ffe066" });
      spawnParticles(boss.x, boss.y, 26, ["#ffe066", "#fff8c4", "#ff9642", "#c985ff"], 110, 60, 0.75, 6.5);
      playback.shake = 0.24;
    }
    if (audio.sfxBuffers.size === 0) {
      playSceneSounds(sceneCues(prevF, nextF, rate), rate);
    } else if (audio.sfxEnabled) {
      if (throwEv) playSfxSample("throw", 0.42, 0.02);
      playSfxSample("gong_strike", 0.42, 0);
      playSfxSample("bell_break", 0.38, 0);
      setTimeout(() => {
        if (playback.intermission && audio.sfxEnabled) playSfxSample("vo_announcer_necro", 0.44, 0);
      }, Math.round(bannerAfterSec * 1000));
    }
    // Smoothly pause stage 1 music during the intermission breathing room
    stopOst();

    const lead = (nextF.players || [])[0];
    const leadHpText = lead ? `${data.name} 以 ${lead.hp}/${lead.max_hp} HP 晋级 · 搭档 Dorian 加入协同作战` : "搭档 Dorian 加入协同作战";
    playback.intermission = {
      targetStep,
      startPerf: performance.now() / 1000,
      durationSec,
      bannerAfterSec,
      beatsTotal,
      effectiveBeatSec,
      leadHpText,
      defeatedBossId: boss?.id ?? null,
      throwEv: throwEv || null,
    };
  }

  function finishIntermission() {
    const inter = playback.intermission;
    if (!inter) return;
    const targetStep = inter.targetStep;
    clearIntermission();
    const prevF = data.frames[step];
    step = targetStep;
    const nextF = data.frames[step];
    resetMotion();
    playback.heartPulse = 1.0;
    syncClock(true);
    updateHud();
    drawBoard();
    drawBeatBar();
    if (step === data.frames.length - 1) stop();
  }

  function updateIntermissionUI(now) {
    const inter = playback.intermission;
    if (!inter) return false;
    const elapsed = now - inter.startPerf;
    if (elapsed >= inter.durationSec) {
      finishIntermission();
      return false;
    }
    const ov = $("intermission");
    if (elapsed >= inter.bannerAfterSec) {
      if (ov.hidden) {
        ov.hidden = false;
        $("inter-sub").textContent = inter.leadHpText;
        const dots = $("inter-dots");
        dots.innerHTML = "";
        for (let i = 0; i < 4; i++) {
          const sp = document.createElement("span");
          sp.className = "inter-dot";
          dots.append(sp);
        }
      }
      const bannerElapsed = elapsed - inter.bannerAfterSec;
      const bannerDur = Math.max(0.1, inter.durationSec - inter.bannerAfterSec);
      const litCount = Math.min(4, Math.floor((bannerElapsed / bannerDur) * 4) + 1);
      const dotEls = $("inter-dots").children;
      for (let i = 0; i < dotEls.length; i++) {
        dotEls[i].classList.toggle("lit", i < litCount);
      }
    }
    return true;
  }

  function weaponReachCells(weapon, pos, dx, dy) {
    if (!dx && !dy) return [];
    const lx = dy, ly = -dx;
    const off = (fwd, side) => ({ x: pos.x + fwd * dx + side * lx, y: pos.y + fwd * dy + side * ly });
    const w = String(weapon || "basic").replace(/^titanium_/, "");
    if (w === "whip") return [0, 1, -1, 2, -2].map(s => off(1, s));
    if (w === "flail") return [[1, 0], [1, 1], [0, 1], [1, -1], [0, -1]].map(([f, s]) => off(f, s));
    if (w === "spear" || w === "longsword" || w === "rapier") return [off(1, 0), off(2, 0)];
    if (w === "broadsword") return [off(1, 0), off(1, 1), off(1, -1)];
    if (w === "cat") return [[1, 0], [1, 1], [1, -1], [0, 1], [0, -1]].map(([f, s]) => off(f, s));
    return [off(1, 0)];
  }

  function computeWeaponSwings(prevF, curF, actKey) {
    if (!prevF || !curF || prevF.stage !== curF.stage) return [];
    const [adx, ady] = dirXY(actKey);
    const prevPlayers = prevF.players || [];
    const curPlayers = curF.players || [];
    const infos = prevPlayers.map(pp => {
      const cp = curPlayers.find(u => u.id === pp.id) || pp;
      const isPartner = pp.id === "partner" || pp.id === "dorian";
      const inv = isPartner && Boolean(pp.inverted);
      const dx = inv ? -adx : adx;
      const dy = inv ? -ady : ady;
      const weapon = pp.weapon || cp.weapon || "basic";
      const reach = weapon === "golden_lute" ? [] : weaponReachCells(weapon, pp, dx, dy);
      return { id: pp.id, weapon, from: { x: pp.x, y: pp.y }, to: { x: cp.x, y: cp.y }, dx, dy, reach, targets: [] };
    });

    const addTarget = (info, x, y, blocked = false, dmg = null) => {
      if (!info || x == null || y == null) return;
      const exist = info.targets.find(t => t.x === x && t.y === y);
      if (exist) {
        if (dmg != null) exist.dmg = (exist.dmg || 0) + dmg;
        return;
      }
      info.targets.push({ x, y, blocked, dmg });
    };

    const byId = new Map(infos.map(info => [info.id, info]));
    const luteHolder = infos.find(info => info.weapon === "golden_lute");
    const claimed = new Set();

    // 1) Explicit melee hit events (ENEMY_DAMAGED from lead/partner/golden_lute, BLOCKED_HIT, BELL_RUNG)
    for (const ev of curF.events || []) {
      if (ev.type === "ENEMY_DAMAGED" && ev.x != null) {
        if (ev.source === "lead" || ev.source === "partner") {
          addTarget(byId.get(ev.source), ev.x, ev.y, false, ev.amount);
          claimed.add(`${ev.x},${ev.y}`);
        } else if (ev.source === "golden_lute" && luteHolder) {
          addTarget(luteHolder, ev.x, ev.y, false, ev.amount);
          claimed.add(`${ev.x},${ev.y}`);
        }
      } else if (ev.type === "BLOCKED_HIT" && (ev.source === "lead" || ev.source === "partner")) {
        const info = byId.get(ev.source);
        if (info && (info.dx || info.dy)) {
          // Find which invulnerable enemy inside weapon reach blocked the swing
          const hitInv = info.reach.find(c =>
            (prevF.enemies || []).some(e => e.x === c.x && e.y === c.y && e.invulnerable) ||
            (curF.enemies || []).some(e => e.x === c.x && e.y === c.y && e.invulnerable)
          );
          const tgt = hitInv || { x: info.from.x + info.dx, y: info.from.y + info.dy };
          addTarget(info, tgt.x, tgt.y, true, null);
          claimed.add(`${tgt.x},${tgt.y}`);
        }
      } else if (ev.type === "BELL_RUNG" && ev.by === "lead" && ev.pos) {
        addTarget(byId.get("lead"), ev.pos.x, ev.pos.y, false, null);
        claimed.add(`${ev.pos.x},${ev.pos.y}`);
      }
    }

    // 2) Unattributed melee side-effect events (shield block/break, knight dismount, skeleton behead)
    for (const ev of curF.events || []) {
      if (!["ENEMY_SHIELD_BLOCKED","ENEMY_SHIELD_BROKEN","ENEMY_DISMOUNTED","ENEMY_BEHEADED"].includes(ev.type)) continue;
      if (ev.x == null || ev.y == null || claimed.has(`${ev.x},${ev.y}`)) continue;
      const blocked = ev.type === "ENEMY_SHIELD_BLOCKED";
      let matched = null;
      for (const info of infos) {
        if (info.weapon === "golden_lute") {
          const dFrom = Math.abs(ev.x - info.from.x) + Math.abs(ev.y - info.from.y);
          const dTo = Math.abs(ev.x - info.to.x) + Math.abs(ev.y - info.to.y);
          if ((info.from.x !== info.to.x || info.from.y !== info.to.y) && Math.min(dFrom, dTo) <= 1) {
            matched = info; break;
          }
        } else if (info.reach.some(c => c.x === ev.x && c.y === ev.y)) {
          matched = info; break;
        }
      }
      if (matched) {
        addTarget(matched, ev.x, ev.y, blocked, null);
        claimed.add(`${ev.x},${ev.y}`);
      }
    }

    return infos.filter(info => info.targets.length > 0);
  }

  function triggerBeatFx(prevF, nextF) {
    playback.prevPlayers.clear();
    playback.prevEnemies.clear();
    playback.lunges.clear();
    if (!prevF || !nextF || prevF.stage !== nextF.stage) {
      resetMotion();
      return;
    }
    const rate = playback.speed || 1;
    playback.hopDur = Math.max(0.04, 0.17 / rate);
    playback.hopT = 0;
    playback.rng = hash2(step, nextF.enemies?.length || 1);
    for (const p of prevF.players || []) playback.prevPlayers.set(p.id, { x: p.x, y: p.y });
    for (const e of prevF.enemies || []) playback.prevEnemies.set(e.id, { x: e.x, y: e.y });
    if (rate > 4) return;

    // Dedicated weapon attack animations (whip lash, flail arc, spear thrust, blade crescent, golden lute waves!)
    const actKey = step > 0 ? data.actions[step - 1] : null;
    const swings = computeWeaponSwings(prevF, nextF, actKey);
    const swingLife = Math.max(0.14, 0.28 / Math.min(rate, 2.5));
    const swingHitSet = new Set();
    for (const sw of swings) {
      playback.swings.push({ ...sw, age: 0, life: swingLife });
      // Add crisp forward-and-back attack lunge for stationary strikers
      if (sw.from.x === sw.to.x && sw.from.y === sw.to.y && (sw.dx || sw.dy)) {
        playback.lunges.set(sw.id, { dx: sw.dx, dy: sw.dy, weapon: sw.weapon });
      }
      for (const t of sw.targets) swingHitSet.add(`${t.x},${t.y}`);
    }

    for (const ev of nextF.events || []) {
      if (ev.type === "ENEMY_DAMAGED" && ev.x != null) {
        const coveredBySwing = swingHitSet.has(`${ev.x},${ev.y}`);
        playback.slashes.push({ x: ev.x, y: ev.y, age: 0, life: 0.24, color: ACCENT, amt: ev.amount, numberOnly: coveredBySwing });
        spawnParticles(ev.x, ev.y, 7, [ACCENT, "#fff5bf", "#ffffff"], 60, 75, 0.30, 4.5);
      } else if (ev.type === "PLAYER_DAMAGED" && ev.x != null) {
        playback.shake = 0.18;
        playback.slashes.push({ x: ev.x, y: ev.y, age: 0, life: 0.28, color: "#ff4757", amt: ev.amount, hurt: true });
        spawnParticles(ev.x, ev.y, 10, ["#ff4757", "#ff9e8a", "#fff0c4"], 70, 85, 0.35, 5);
      } else if (ev.type === "FOOD_USED") {
        const p = (nextF.players || []).find(u => u.id === ev.player) || nextF.players?.[0];
        if (p) {
          playback.rings.push({ x: p.x, y: p.y, age: 0, life: 0.42, color: "#5ef2a8" });
          spawnParticles(p.x, p.y, 12, ["#5ef2a8", "#b8ffd9", "#ffe87a"], 48, -32, 0.45, 5);
        }
      } else if (ev.type === "GONG_STRUCK" && ev.pos) {
        playback.shake = 0.25;
        playback.rings.push({ x: ev.pos.x, y: ev.pos.y, age: 0, life: 0.50, color: "#ffe066" });
        spawnParticles(ev.pos.x, ev.pos.y, 16, ["#ffe066", "#fff8c4", "#ff9f43"], 90, 50, 0.45, 6);
      } else if (ev.type === "STAGE_SECTION_COLLAPSED" && ev.pos) {
        playback.shake = 0.28;
        playback.rings.push({ x: ev.pos.x, y: ev.pos.y, age: 0, life: 0.52, color: "#ff6b3d" });
        spawnParticles(ev.pos.x, ev.pos.y, 18, ["#ff6b3d", "#ffd859", "#a37b63", "#ffffff"], 100, 120, 0.48, 6.5);
      } else if (ev.type === "BELL_BROKEN" && ev.pos) {
        playback.shake = 0.16;
        spawnParticles(ev.pos.x, ev.pos.y, 14, ["#f0b43c", "#ffe382", "#8c5718"], 80, 110, 0.42, 5.5);
      } else if (ev.type === "CONDUCTOR_TELEPORT" && ev.from && ev.to) {
        playback.teleports.push({ from: ev.from, to: ev.to, age: 0, life: 0.36 });
        spawnParticles(ev.to.x, ev.to.y, 10, ["#d06eff", "#78f0ff", "#ffffff"], 62, 10, 0.36, 4.5);
      } else if (ev.type === "THROW" && ev.from && ev.pos) {
        playback.throws.push({ from: ev.from, to: ev.pos, weapon: ev.weapon, age: 0, life: 0.30 });
      } else if (ev.type === "SKILL" && Array.isArray(ev.cells)) {
        const col = ev.skill === "ICE_BREATH" ? ["#7ef0ff", "#ffffff", "#38a8ff"] : ["#ff6426", "#ffe066", "#ffffff"];
        for (const c of ev.cells.slice(0, 8)) spawnParticles(c.x, c.y, 3, col, 55, 30, 0.32, 4.5);
      }
    }
  }

  function stepMotion(dt) {
    playback.hopT = Math.min(1, playback.hopT + dt / playback.hopDur);
    playback.shake = Math.max(0, playback.shake - dt);
    for (const arr of [playback.particles, playback.slashes, playback.swings, playback.teleports, playback.throws, playback.rings]) {
      for (let i = arr.length - 1; i >= 0; i--) {
        arr[i].age += dt;
        if (arr[i].age >= arr[i].life) arr.splice(i, 1);
      }
    }
  }

  function applyEntityMotion(g, cur, prevMap, key, heavy = false) {
    if (!playing || playback.hopT >= 1) return;
    const t = playback.hopT;
    const ease = 1 - Math.pow(1 - t, 3);
    const rem = 1 - ease;
    let moved = false;
    const prev = prevMap.get(key);
    if (prev) {
      const dx = prev.x - cur.x, dy = prev.y - cur.y;
      const dist = Math.abs(dx) + Math.abs(dy);
      if (dist >= 1 && dist <= 3) {
        g.translate(dx * UNIT * rem, dy * UNIT * rem);
        moved = true;
      }
    }
    const arc = Math.sin(t * Math.PI);
    if (!moved && prevMap === playback.prevPlayers && playback.lunges.has(key)) {
      const l = playback.lunges.get(key);
      g.translate(l.dx * 12 * arc, l.dy * 12 * arc - arc * 4);
      return;
    }
    g.translate(0, -arc * (moved ? (heavy ? 8 : 13) : (heavy ? 2 : 3.5)));
  }

  // --- Torch Auto-Placement on Boss Arena Perimeter Walls ---
  function torchPositions(map) {
    const h = map.length, w = map[0].length;
    const set = new Set();
    const cols = [2, 6, w - 7, w - 3].filter(c => c > 0 && c < w - 1);
    for (const c of cols) if (map[0]?.[c] === "#") set.add(`${c},0`);
    const rows = [4, Math.floor(h / 2), h - 5].filter(r => r > 1 && r < h - 2);
    for (const r of rows) {
      if (map[r]?.[0] === "#") set.add(`0,${r}`);
      if (map[r]?.[w - 1] === "#") set.add(`${w - 1},${r}`);
    }
    return set;
  }

  // --- Main Board Render ---
  function drawBoard() {
    if (!data) return;
    const f = data.frames[step];
    const map = f.map;
    const rows = map.length, cols = map[0].length;
    const wrap = $("board-wrap").getBoundingClientRect();
    const dpr = window.devicePixelRatio || 1;
    const bw = Math.max(320, Math.round(wrap.width));
    const bh = Math.max(320, Math.round(wrap.height));
    if (board.width !== Math.round(bw * dpr) || board.height !== Math.round(bh * dpr)) {
      board.width = Math.round(bw * dpr);
      board.height = Math.round(bh * dpr);
    }

    ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
    ctx.imageSmoothingEnabled = false;
    ctx.clearRect(0, 0, bw, bh);

    // Reserve clean bottom margin for beat bar overlay
    const usableH = bh - 46;
    const cell = Math.floor(Math.min((bw - 24) / cols, (usableH - 18) / rows) * dpr) / dpr;
    if (cell <= 4) return;
    const left = Math.round((bw - cell * cols) / 2);
    const top = Math.round((usableH - cell * rows) / 2);

    // Subtle impact screen shake when hit / gong / collapse
    let sx = 0, sy = 0;
    if (playback.shake > 0 && playing) {
      const mag = playback.shake * 22;
      sx = Math.sin(playback.shake * 90) * mag;
      sy = Math.cos(playback.shake * 72) * mag * 0.7;
    }

    ctx.save();
    ctx.translate(sx, sy);

    const beat = step;
    const torches = torchPositions(map);
    const mapSig = f.stage + ":" + map.join("|");
    const tKey = [mapSig, bw, bh, dpr, cell, left, top, beat & 1].join(";");
    if (cachedTerrainKey !== tKey) {
      cachedTerrainKey = tKey;
      terrainCanvas.width = board.width;
      terrainCanvas.height = board.height;
      terrainCtx.setTransform(dpr, 0, 0, dpr, 0, 0);
      terrainCtx.imageSmoothingEnabled = false;
      terrainCtx.clearRect(0, 0, bw, bh);

      // Ornate boss arena outer frame
      const fw = cols * cell, fh = rows * cell;
      terrainCtx.fillStyle = f.stage === "duet" ? "#1d2c4f" : "#302342";
      terrainCtx.fillRect(left - 6, top - 6, fw + 12, fh + 12);
      terrainCtx.fillStyle = f.stage === "duet" ? "#5f85c4" : "#9c7446";
      terrainCtx.fillRect(left - 3, top - 3, fw + 6, fh + 6);
      terrainCtx.fillStyle = "#080910";
      terrainCtx.fillRect(left - 1, top - 1, fw + 2, fh + 2);

      const tAt = (x, y, fn) => {
        terrainCtx.save();
        terrainCtx.translate(left + x * cell, top + y * cell);
        terrainCtx.scale(cell / UNIT, cell / UNIT);
        fn(terrainCtx);
        terrainCtx.restore();
      };

      for (let y = 0; y < rows; y++) {
        for (let x = 0; x < cols; x++) {
          const ch = map[y][x];
          tAt(x, y, g => {
            if (ch === "#") {
              drawWallTile(g, x, y, f.stage, torches.has(`${x},${y}`), beat);
            } else if (ch === "S") {
              drawStageTile(g, x, y);
            } else if (ch === "D") {
              drawFloorTile(g, x, y, f.stage, beat);
              drawDoorTile(g);
            } else {
              drawFloorTile(g, x, y, f.stage, beat);
              if (ch === "O") drawPillar(g, f.stage);
            }
          });
        }
      }

      // Soft 2.5D drop shadows cast south & east from walls/doors/stage
      const isSolid = ch => ch === "#" || ch === "D" || ch === "S";
      for (let y = 0; y < rows; y++) {
        for (let x = 0; x < cols; x++) {
          if (isSolid(map[y][x])) continue;
          const north = y > 0 && isSolid(map[y - 1][x]);
          const west = x > 0 && isSolid(map[y][x - 1]);
          if (!north && !west) continue;
          tAt(x, y, g => {
            if (north) {
              const gr = g.createLinearGradient(0, 0, 0, 20);
              gr.addColorStop(0, "rgba(4,3,12,0.52)"); gr.addColorStop(1, "rgba(4,3,12,0)");
              g.fillStyle = gr; g.fillRect(0, 0, 64, 20);
            }
            if (west) {
              const gr = g.createLinearGradient(0, 0, 10, 0);
              gr.addColorStop(0, "rgba(4,3,12,0.30)"); gr.addColorStop(1, "rgba(4,3,12,0)");
              g.fillStyle = gr; g.fillRect(0, 0, 10, 64);
            }
          });
        }
      }
    }
    ctx.drawImage(terrainCanvas, 0, 0, bw, bh);

    const at = (x, y, fn) => {
      if (x < 0 || y < 0 || x >= cols || y >= rows) return;
      ctx.save();
      ctx.translate(left + x * cell, top + y * cell);
      ctx.scale(cell / UNIT, cell / UNIT);
      fn(ctx);
      ctx.restore();
    };

    const en = f.encounter || {};
    const turnNow = f.turn_id ?? f.beats ?? step;

    // 1) Floor Plates: Entrance & Sync Buttons
    if (en.entrance && !en.entrance.done) {
      for (const p of en.entrance.tiles || []) at(p.x, p.y, g => drawButtonPlate(g, false, true, beat));
    }
    for (const b of en.buttons || []) {
      for (const p of b.tiles || []) at(p.x, p.y, g => drawButtonPlate(g, Boolean(b.done), false, beat));
    }

    // 2) Broken Bells (drawn flat on floor under entities)
    for (const b of en.bells || []) {
      if (b.broken) at(b.x, b.y, g => drawBell(g, b, beat));
    }

    // 3) Attack areas, charge paths and target markers
    const zones = computeTelegraphZones(f, turnNow);
    const pulse = (beat & 1) ? 1 : 0.78;
    for (const z of zones) {
      for (const [index, p] of z.cells.entries()) {
        // The lane continues if the visible actor steps aside before the charge.
        const opacity = z.currentStop >= 0 && index > z.currentStop ? pulse * 0.42 : pulse;
        at(p.x, p.y, g => drawTelegraphTile(g, z, opacity));
      }
      // Dashed link rays (Mallet->Bell, Conductor->Target, Mage Wind)
      if (z.lineFrom && z.lineTo) {
        ctx.save();
        ctx.strokeStyle = z.border; ctx.lineWidth = 3;
        ctx.setLineDash([7, 5]);
        ctx.beginPath();
        ctx.moveTo(left + (z.lineFrom.x + 0.5) * cell, top + (z.lineFrom.y + 0.5) * cell);
        ctx.lineTo(left + (z.lineTo.x + 0.5) * cell, top + (z.lineTo.y + 0.5) * cell);
        ctx.stroke();
        ctx.setLineDash([]);
        ctx.restore();
      }
    }

    // 4) Floor Mechanisms & Drops: Gong, Lute, Stage Bomb, Fire Effects, Ground Weapons
    if (en.gong) at(en.gong.x, en.gong.y, g => drawGong(g, beat));
    if (en.lute && !en.lute.held_by) at(en.lute.x, en.lute.y, g => drawGoldenLute(g, beat, true));
    if (en.stage_bomb?.pos) at(en.stage_bomb.pos.x, en.stage_bomb.pos.y, g => drawStageBomb(g, en.stage_bomb, turnNow, beat));
    for (const ef of f.effects || []) at(ef.x, ef.y, g => drawFireEffect(g, Boolean(ef.players_only), beat));
    for (const it of f.ground_items || []) {
      const gx = it.pos?.x ?? it.x, gy = it.pos?.y ?? it.y;
      at(gx, gy, g => {
        ellipse(g, 32, 52, 18, 6, "rgba(130,230,255,0.28)", "#8cf0ff", 1.8);
        g.save(); g.translate(6, 4); g.scale(0.82, 0.82);
        drawWeapon(g, it.weapon || "basic");
        g.restore();
      });
    }

    // 5) Y-Sorted Actors (Enemies + Players for crisp 2.5D towering Boss & Dragon overlap!)
    const prevF = step > 0 ? data.frames[step - 1] : null;
    const prevById = new Map((prevF?.enemies || []).map(pe => [pe.id, pe]));
    const actors = [];
    const leadPlayer = f.players?.[0];
    const skin = String(data.skin || "sol").toLowerCase();

    for (const e of f.enemies || []) {
      if (e.grabbing) continue;
      let faceLeft;
      if (prevById.has(e.id)) {
        const pe = prevById.get(e.id);
        if (e.x < pe.x) faceLeft = true;
        else if (e.x > pe.x) faceLeft = false;
      }
      const nearestP = (f.players || []).reduce((best, p) => {
        if (!best) return p;
        const d1 = Math.abs(p.x - e.x) + Math.abs(p.y - e.y);
        const d0 = Math.abs(best.x - e.x) + Math.abs(best.y - e.y);
        return d1 < d0 ? p : best;
      }, null);
      const isBoss = e.kind === "BELL_WARDEN" || e.kind === "CONDUCTOR";
      const isLarge = isBoss || e.kind.includes("DRAGON") || e.kind.includes("MINOTAUR") || e.kind === "OGRE" || e.kind === "GIANT_BAT" || e.kind === "RIFT_SPECTER";
      const spr = faceLeft !== undefined ? { ...e, _faceLeft: faceLeft } : e;
      const isDefeatedInterBoss = playback.intermission && playback.intermission.defeatedBossId === e.id;
      actors.push({
        y: e.y, x: e.x, order: e.kind === "BELL" || e.kind === "COFFIN" ? 0 : (isBoss ? 3 : isLarge ? 2 : 1),
        draw: () => at(e.x, e.y, g => {
          applyEntityMotion(g, e, playback.prevEnemies, e.id, isLarge);
          if (isDefeatedInterBoss) {
            const age = (performance.now() / 1000) - playback.intermission.startPerf;
            const fade = Math.max(0, 1 - age / 0.55);
            if (fade <= 0.01) return;
            g.globalAlpha *= fade;
            g.translate(32, 58); g.scale(1 + (1 - fade) * 0.25, 1 - (1 - fade) * 0.25); g.translate(-32, -58);
          }
          drawEnemyEntity(g, spr, beat, f.phase || 1, en, nearestP);
        }),
      });
    }
    const activeStepSwings = (!playing && !playback.intermission && prevF && prevF.stage === f.stage)
      ? computeWeaponSwings(prevF, f, step > 0 ? data.actions[step - 1] : null)
      : [];
    const swingingLongWeapon = new Set();
    const swingSrcList = playing ? playback.swings : activeStepSwings;
    for (const sw of swingSrcList) {
      const pr = playing ? (sw.age / sw.life) : 0.45;
      if (pr < 0.72 && (sw.weapon === "whip" || sw.weapon === "flail" || sw.weapon === "spear")) {
        swingingLongWeapon.add(sw.id);
      }
    }

    (f.players || []).forEach((p, idx) => {
      actors.push({
        y: p.y, x: p.x, order: 2.5,
        draw: () => at(p.x, p.y, g => {
          applyEntityMotion(g, p, playback.prevPlayers, p.id, false);
          drawPlayer(g, p, idx, beat, skin, swingingLongWeapon.has(p.id));
        }),
      });
    });
    actors.sort((a, b) => a.y - b.y || a.order - b.order || a.x - b.x);
    for (const a of actors) a.draw();

    // Grabbing monkeys clinging to players
    for (const e of f.enemies || []) {
      if (!e.grabbing) continue;
      at(e.x, e.y, g => {
        g.translate(16, -8); g.scale(0.76, 0.76);
        drawMonkey(g, e, beat, false);
      });
    }

    // 6) Active Skill Burst Highlights & Weapon Throw Trajectory (visible both paused & playing!)
    const drawEvents = playback.intermission?.throwEv
      ? [...(f.events || []), playback.intermission.throwEv]
      : (f.events || []);
    for (const ev of drawEvents) {
      if (ev.type === "THROW" && ev.from && ev.pos) {
        ctx.save();
        ctx.strokeStyle = "#ffe280"; ctx.lineWidth = 3.5; ctx.setLineDash([7, 5]);
        ctx.beginPath();
        ctx.moveTo(left + (ev.from.x + 0.5) * cell, top + (ev.from.y + 0.5) * cell);
        ctx.lineTo(left + (ev.pos.x + 0.5) * cell, top + (ev.pos.y + 0.5) * cell);
        ctx.stroke(); ctx.setLineDash([]);
        ctx.restore();
      } else if (ev.type === "SKILL" && Array.isArray(ev.cells)) {
        const isIce = ev.skill === "ICE_BREATH";
        for (const c of ev.cells) {
          at(c.x, c.y, g => {
            rect(g, 2, 2, 60, 60, isIce ? "rgba(110,235,255,0.48)" : "rgba(255,105,36,0.52)");
            star4(g, 32, 32, 16, isIce ? "#ffffff" : "#fff5a8");
          });
        }
      } else if (ev.type === "MAGE_WIND") {
        const path = mageWindPath(ev, f, prevF);
        if (!path) continue;
        const { from, to } = path;
        const color = "#9ff5ff";
        ctx.save();
        ctx.strokeStyle = color; ctx.lineWidth = 3.5;
        ctx.beginPath();
        ctx.moveTo(left + (from.x + 0.5) * cell, top + (from.y + 0.5) * cell);
        ctx.lineTo(left + (to.x + 0.5) * cell, top + (to.y + 0.5) * cell);
        ctx.stroke();
        ctx.restore();
        at(from.x, from.y, g => ellipse(g, 32, 32, 7, 7, null, color, 2));
        at(to.x, to.y, g => dirArrow(g, to.x - from.x, to.y - from.y, color, 32, 32, 0.8));
      } else if (ev.type === "CONDUCTOR_TELEPORT" && ev.from && ev.to) {
        ctx.save();
        ctx.strokeStyle = "#d982ff"; ctx.lineWidth = 3; ctx.setLineDash([5, 5]);
        ctx.beginPath();
        ctx.moveTo(left + (ev.from.x + 0.5) * cell, top + (ev.from.y + 0.5) * cell);
        ctx.lineTo(left + (ev.to.x + 0.5) * cell, top + (ev.to.y + 0.5) * cell);
        ctx.stroke(); ctx.setLineDash([]);
        ctx.restore();
      }
    }

    // 7) Weapon Attack Swings (Live 60fps when playing + Crisp Freeze-Frame when paused/stepping!) & Combat FX
    if (playing) {
      for (const sw of playback.swings) {
        drawWeaponSwing(ctx, sw, left, top, cell, sw.age / sw.life, false);
      }
    } else {
      for (const sw of activeStepSwings) {
        drawWeaponSwing(ctx, sw, left, top, cell, 0.46, true);
      }
    }
    for (const r of playback.rings) {
      const t = r.age / r.life;
      at(r.x, r.y, g => {
        g.save(); g.globalAlpha = Math.max(0, 1 - t);
        g.strokeStyle = r.color; g.lineWidth = 5 * (1 - t * 0.6);
        g.beginPath(); g.arc(32, 32, 14 + t * 44, 0, Math.PI * 2); g.stroke();
        g.restore();
      });
    }
    for (const s of playback.slashes) {
      const t = s.age / s.life;
      at(s.x, s.y, g => {
        g.save(); g.globalAlpha = Math.max(0, 1 - t);
        if (!s.numberOnly) {
          g.strokeStyle = s.color; g.lineWidth = 7 * (1 - t * 0.5); g.lineCap = "round";
          g.beginPath(); g.arc(32, 32, 20 + t * 12, -Math.PI * 0.85, Math.PI * 0.25); g.stroke();
          g.strokeStyle = "#ffffff"; g.lineWidth = 2.8;
          g.beginPath(); g.arc(32, 32, 20 + t * 12, -Math.PI * 0.7, Math.PI * 0.12); g.stroke();
        }
        if (s.amt != null) {
          g.font = "900 18px monospace"; g.textAlign = "center"; g.textBaseline = "middle";
          g.lineWidth = 4; g.strokeStyle = "#16070c";
          g.strokeText("-" + s.amt, 32, 14 - t * 20);
          g.fillStyle = s.hurt ? "#ff8b94" : "#fff5b8";
          g.fillText("-" + s.amt, 32, 14 - t * 20);
        }
        g.restore();
      });
    }
    for (const p of playback.particles) {
      const a = Math.max(0, 1 - p.age / p.life);
      const px = p.ox + p.vx * p.age;
      const py = p.oy + p.vy * p.age + 0.5 * p.g * p.age * p.age;
      at(p.x, p.y, g => {
        g.save(); g.globalAlpha = a; g.fillStyle = p.color;
        g.fillRect(px - p.size / 2, py - p.size / 2, p.size, p.size);
        g.restore();
      });
    }

    // 8) Atmospheric Dungeon Torch Lighting & Subtle Vignette
    ctx.save();
    ctx.globalCompositeOperation = "screen";
    const glowPulse = 0.94 + (beat & 1) * 0.04 + (playing ? (1 - playback.beatPhase) ** 2 * 0.08 : 0);
    for (const key of torches) {
      const [tx, ty] = key.split(",").map(Number);
      const cx = left + (tx + 0.5) * cell, cy = top + (ty + 0.4) * cell;
      const rad = cell * 2.8 * glowPulse;
      const gr = ctx.createRadialGradient(cx, cy, cell * 0.2, cx, cy, rad);
      gr.addColorStop(0, "rgba(255,186,86,0.22)");
      gr.addColorStop(0.55, "rgba(255,112,42,0.08)");
      gr.addColorStop(1, "rgba(255,90,20,0)");
      ctx.fillStyle = gr; ctx.fillRect(cx - rad, cy - rad, rad * 2, rad * 2);
    }
    if (leadPlayer) {
      const cx = left + (leadPlayer.x + 0.5) * cell, cy = top + (leadPlayer.y + 0.5) * cell;
      const rad = cell * 3.4 * glowPulse;
      const gr = ctx.createRadialGradient(cx, cy, cell * 0.2, cx, cy, rad);
      gr.addColorStop(0, "rgba(255,216,142,0.14)");
      gr.addColorStop(1, "rgba(240,140,60,0)");
      ctx.fillStyle = gr; ctx.fillRect(cx - rad, cy - rad, rad * 2, rad * 2);
    }
    ctx.restore();

    // 9) Topmost Crisp HP Bars, Boss Telegraph Badges & Classic Boss Speech Bubbles!
    for (const e of f.enemies || []) {
      if (e.grabbing) continue;
      at(e.x, e.y, g => {
        const isLarge = e.kind === "BELL_WARDEN" || e.kind === "CONDUCTOR" || e.kind.includes("DRAGON") || e.kind.includes("MINOTAUR") || e.kind === "OGRE" || e.kind === "RIFT_SPECTER";
        applyEntityMotion(g, e, playback.prevEnemies, e.id, isLarge);
        drawEnemyBadge(g, e, turnNow);
      });
    }

    // Classic Retro Boss Speech Bubble ("REANIMATE!", "CURSE YOU!", "THE LUTE IS MINE!", etc.)
    const bubble = !playback.intermission ? activeBossBubble(step) : null;
    if (bubble) {
      const boss = (f.enemies || []).find(e => e.kind === bubble.kind);
      const bx = boss ? left + (boss.x + 0.5) * cell : left + (cols * 0.5) * cell;
      const by = boss ? top + (boss.y + 0.5) * cell : top + cell * 2.2;
      ctx.save();
      ctx.font = "900 13px 'Microsoft YaHei',monospace,sans-serif";
      const enW = ctx.measureText(bubble.en).width;
      ctx.font = "700 10.5px 'Microsoft YaHei',sans-serif";
      const cnW = bubble.cn ? ctx.measureText(bubble.cn).width : 0;
      const padX = 12, bwBox = Math.max(92, Math.max(enW, cnW) + padX * 2);
      const bhBox = bubble.cn ? 38 : 25;
      // Place cleanly beside the Boss's crown (right side unless close to right edge), never covering Boss face or telegraph badge!
      const placeLeft = (bx + cell * 1.1 + bwBox) > (left + cols * cell - 6);
      const px = placeLeft ? Math.max(left + 6, bx - cell * 0.95 - bwBox) : Math.min(left + cols * cell - bwBox - 6, bx + cell * 0.95);
      const py = Math.max(top + 8, Math.min(top + rows * cell - bhBox - 8, by - cell * 1.15));
      const isCond = bubble.kind === "CONDUCTOR";
      ctx.globalAlpha = bubble.age >= 3 ? 0.80 : 0.96;
      ctx.fillStyle = isCond ? "rgba(32,14,54,0.94)" : "rgba(22,26,44,0.94)";
      ctx.strokeStyle = isCond ? "#e08cff" : "#ffd866";
      ctx.lineWidth = 2.2;
      ctx.beginPath();
      ctx.roundRect ? ctx.roundRect(px, py, bwBox, bhBox, 8) : ctx.rect(px, py, bwBox, bhBox);
      ctx.fill(); ctx.stroke();
      // Speech tail pointing neatly toward Boss
      ctx.beginPath();
      if (placeLeft) {
        ctx.moveTo(px + bwBox, py + bhBox * 0.55);
        ctx.lineTo(px + bwBox + 9, py + bhBox * 0.72);
        ctx.lineTo(px + bwBox, py + bhBox * 0.80);
      } else {
        ctx.moveTo(px, py + bhBox * 0.55);
        ctx.lineTo(px - 9, py + bhBox * 0.72);
        ctx.lineTo(px, py + bhBox * 0.80);
      }
      ctx.closePath(); ctx.fill(); ctx.stroke();
      ctx.textAlign = "center"; ctx.textBaseline = "middle";
      ctx.font = "900 13px 'Microsoft YaHei',monospace,sans-serif";
      ctx.fillStyle = isCond ? "#ffe680" : "#fff5cc";
      ctx.fillText(bubble.en, px + bwBox / 2, py + (bubble.cn ? 13 : bhBox / 2));
      if (bubble.cn) {
        ctx.font = "700 10.5px 'Microsoft YaHei',sans-serif";
        ctx.fillStyle = "#d9e4f5";
        ctx.fillText(bubble.cn, px + bwBox / 2, py + 28);
      }
      ctx.restore();
    }

    ctx.restore();
  }

  // --- 140 BPM Live Converging Beat Bar ---
  function drawBeatBar() {
    if (!data) return;
    const f = data.frames[step];
    const rate = Number($("rate").value) || 1;
    $("beat-left").textContent = `${Math.round(BPM * rate)} BPM · ${f.stage === "ringer" ? "守钟人" : "指挥家"}`;
    $("beat-right").textContent = `第 ${step} / ${data.frames.length - 1} 拍`;

    const box = beatCanvas.getBoundingClientRect();
    if (box.width < 40) return;
    const dpr = window.devicePixelRatio || 1;
    const pw = Math.round(box.width * dpr), ph = Math.round(box.height * dpr);
    if (beatCanvas.width !== pw || beatCanvas.height !== ph) { beatCanvas.width = pw; beatCanvas.height = ph; }
    beatCtx.setTransform(dpr, 0, 0, dpr, 0, 0);
    beatCtx.clearRect(0, 0, box.width, box.height);

    const cx = box.width / 2, cy = box.height * 0.56;
    const span = Math.min(box.width * 0.44, 340);
    const phase = playing ? playback.beatPhase : 0;
    const pulse = playing ? playback.heartPulse : 0;

    beatCtx.fillStyle = "rgba(255,212,140,0.12)";
    beatCtx.fillRect(cx - span, cy - 1, span * 2, 2);

    for (let i = 0; i < 4; i++) {
      const dist = (i + 1) - phase;
      const t = dist / 4;
      if (t <= 0.02 || t > 1.02) continue;
      const off = t * span;
      const alpha = Math.min(1, (1.06 - t) * 1.4);
      const near = dist < 0.35;
      const bh = near ? 24 : 18, bw = near ? 5 : 3.5;
      const glow = near ? `rgba(255,220,105,${alpha})` : `rgba(104,242,218,${alpha * 0.9})`;
      const core = near ? "#fff8cc" : "#dcfff7";
      for (const side of [-1, 1]) {
        const bx = Math.round(cx + side * off - bw / 2);
        const by = Math.round(cy - bh / 2);
        beatCtx.fillStyle = glow; beatCtx.fillRect(bx - 1, by - 1, bw + 2, bh + 2);
        beatCtx.fillStyle = core; beatCtx.fillRect(bx + 0.5, by + 1, Math.max(1.5, bw - 1), bh - 2);
      }
    }

    const hs = 1 + pulse * 0.25;
    beatCtx.save();
    beatCtx.translate(cx, cy); beatCtx.scale(hs, hs);
    outPoly(beatCtx, pulse > 0.35 ? "#ff6859" : "#e32c3b", "#1a070b", [
      [-10,-5],[-7,-9],[-3,-9],[0,-5],[3,-9],[7,-9],[10,-5],[10,0],[0,10],[-10,0]
    ], 1.8);
    rect(beatCtx, -6, -6, 3.5, 2.5, "#ffb4a8");
    beatCtx.restore();
  }

  // --- HUD & Legend Updates ---
  function paintCanvasIcon(cv, fn) {
    const g = cv.getContext("2d");
    g.imageSmoothingEnabled = false;
    g.setTransform(cv.width / UNIT, 0, 0, cv.height / UNIT, 0, 0);
    g.clearRect(0, 0, UNIT, UNIT);
    legendMode = true;
    try { fn(g); } finally { legendMode = false; }
  }

  function renderPortrait() {
    const cv = $("hero-portrait");
    const skin = String(data?.skin || "sol").toLowerCase();
    const bounds = atlas?.sprites?.[skin]?.portrait;
    if (!cv || !bounds || !heroImg.complete || !heroImg.naturalWidth) return;
    const g = cv.getContext("2d");
    g.clearRect(0, 0, cv.width, cv.height);
    g.imageSmoothingEnabled = true; g.imageSmoothingQuality = "high";
    const [x, y, w, h] = bounds;
    const edge = Math.min(w, h);
    g.drawImage(heroImg, x + (w - edge) / 2, y + (h - edge) / 2, edge, edge, 0, 0, cv.width, cv.height);
  }

  function renderHeartsHtml(hp, maxHp) {
    const slots = Math.max(1, Math.ceil(maxHp / 2));
    let out = "";
    for (let i = 0; i < slots; i++) {
      const rem = hp - i * 2;
      const cls = rem >= 2 ? "heart full" : rem === 1 ? "heart half" : "heart";
      out += `<span class="${cls}"></span>`;
    }
    return out;
  }

  const combatActorNames = {
    BELL_WARDEN: "守钟人", DEAD_RINGER: "守钟人", CONDUCTOR: "指挥家", NECRODANCER: "指挥家",
    OGRE: "食人魔", RIFT_SPECTER: "裂界幽影", MONKEY: "猴子", WHITE_MONKEY: "白猴",
    RED_BAT: "红蝙蝠", GIANT_BAT: "巨蝠", HELLHOUND: "猎犬", LIGHT_MINOTAUR: "牛头人", HEAVY_MINOTAUR: "重牛头人",
    GREEN_DRAGON: "绿龙", BLUE_DRAGON: "蓝龙", RED_DRAGON: "红龙",
    BLACK_SKELETON: "黑骷髅", BLACK_SKELETON_MAGE: "黑骷髅法师", BLACK_SKELETON_KNIGHT: "黑骷髅骑士", BLACK_ARMORED_SKELETON: "黑甲骷髅",
    YELLOW_SKELETON: "黄骷髅", YELLOW_SKELETON_MAGE: "黄骷髅法师", YELLOW_SKELETON_KNIGHT: "黄骷髅骑士", YELLOW_ARMORED_SKELETON: "黄甲骷髅",
    WHITE_SKELETON: "白骷髅", WHITE_SKELETON_MAGE: "白骷髅法师", WHITE_SKELETON_KNIGHT: "白骷髅骑士", WHITE_ARMORED_SKELETON: "白甲骷髅",
  };
  const combatActorName = id => data?.actors?.[id] || combatActorNames[id] || "";
  const damageSourceNames = {
    FIRE: "火焰灼烧", CROSS_FIRE: "十字烈焰", DRAGON_BREATH: "红龙火息", ICE_BREATH: "蓝龙冰息",
    OGRE_SMASH: "食人魔挥击", RINGER_CHARGE: "守钟人冲锋", RINGER_MELEE: "守钟人挥锤",
    STAGE_BOMB: "舞台炸弹", BOMB: "炸弹", PURPLE_BLAST: "暗紫爆震", DISSONANCE: "不协和音",
    golden_lute: "黄金鲁特琴", WEAPON_THROW: "投掷武器", SCROLL_FIREBALL: "火球卷轴", THROWING_STARS: "飞镖",
  };
  const skillReleaseText = {
    DRAGON_BREATH: "红龙喷出火息", ICE_BREATH: "蓝龙喷出冰息", OGRE_SMASH: "食人魔挥锤重击",
  };

  function describeEvent(ev, frame, prevFrame) {
    const who = id => combatActorName(id) || (id === "lead" || id === "cadence" ? "主角" : id === "partner" || id === "dorian" ? "搭档" : "玩家");
    const events = frame.events || [];
    const eventIndex = events.indexOf(ev);
    const stageChange = events.findIndex(e => e.type === "STAGE_CHANGED");
    const beforeStageChange = stageChange >= 0 && eventIndex >= 0 && eventIndex < stageChange;
    const latestEnemy = !beforeStageChange && frame.enemies?.find(e => e.id === ev.enemy);
    const previousEnemy = (beforeStageChange || prevFrame?.stage === frame.stage) && prevFrame?.enemies?.find(e => e.id === ev.enemy);
    const defeatedEnemy = events.find(e => e.type === "ENEMY_DEFEATED" && e.enemy === ev.enemy);
    const beheaded = eventIndex >= 0 && events.some((e, i) => i > eventIndex && e.type === "ENEMY_BEHEADED" && e.enemy === ev.enemy);
    const enemy = combatActorName(ev.kind || (beheaded && previousEnemy?.kind) || latestEnemy?.kind || defeatedEnemy?.kind || previousEnemy?.kind);
    const target = ev.player != null ? who(ev.player) : enemy || "一名敌人";
    const source = damageSourceNames[ev.source] || combatActorName(ev.source) ||
      (["cadence", "dorian", "lead", "partner"].includes(ev.source) ? who(ev.source) : "");
    switch (ev.type) {
      case "FOOD_USED": return { cls:"good", text:`${who(ev.player)}吃下${GEAR_CN[ev.item] || ev.item}，回复 +${ev.healed} HP` };
      case "PLAYER_DAMAGED": return { cls:"warn", text:`${target}${source ? "受到" + source + "伤害" : "受到伤害"}，损失 ${ev.amount} 点生命` };
      case "DAMAGE_BLOCKED": return { cls:"", text:`${target}免受${source || "此次攻击"}伤害` };
      case "ENEMY_DEFEATED": return { cls:"good", text:`${enemy || "敌人"}倒下` };
      case "ENEMY_BEHEADED": return { cls:"", text:ev.shield_dropped ? "骷髅断首弃盾" : EV_CN[ev.type] };
      case "ENEMY_DAMAGED":
        return { cls:"", text:`${target}损失 ${ev.amount} 点生命${source ? "（" + source + "）" : ""}` };
      case "BLOCKED_HIT": return { cls:"", text:`${target}挡下${source || "攻击"}` };
      case "GRAB": return { cls:"warn", text:`${target}被${enemy || "猴子"}抱住` };
      case "GRAB_STRUGGLE": return { cls:"", text:`${target}在${enemy || "猴子"}怀中挣扎` };
      case "GRAB_RELEASE": return { cls:"good", text:`${enemy || "猴子"}松开了${target}` };
      case "FROZEN":
      case "ICE_HIT": return { cls:ev.player != null ? "warn" : "", text:`${target}被冻住` };
      case "THAWED": return { cls:"", text:`${target}解冻` };
      case "INVERTED":
      case "REVERSE": return { cls:"warn", text:`${target}操作方向反转${ev.beats ? " " + ev.beats + " 拍" : ""}` };
      case "FIELD_RESOLVED": return { cls:"warn", text:ev.kind === "CROSS_FIRE" ? "十字烈焰爆发" : "场域效果生效" };
      case "THROW": {
        const outcome = throwOutcome(events, eventIndex);
        const ending = outcome === "throwHit" ? "，命中敌人" : outcome === "throwBlocked" ? "，被挡下" : "，落空";
        return { cls:"good", text:`${target}投出${GEAR_CN[ev.weapon] || "武器"}${ending}` };
      }
      case "THROW_BLOCKED": return { cls:"", text:`${target}未能投出武器` };
      case "WEAPON_PICKED_UP": return { cls:"good", text:`${target}拾回${GEAR_CN[ev.weapon] || "武器"}` };
      case "WEAPON_RELOCATED": return { cls:"", text:`${GEAR_CN[ev.weapon] || "武器"}移到${ev.reason === "stage_changed" ? "下一关入口" : "新的落点"}` };
      case "ITEM_USED": return { cls:"", text:`${target}使用${GEAR_CN[ev.item] || "道具"}` };
      case "GONG_STRUCK": return { cls:"boss", text:"守钟人撞响金锣，眩晕破防，可发动攻击！" };
      case "LUTE_PICKED_UP": return { cls:"good", text:"主角拾取黄金鲁特琴，可以破防指挥家！" };
      case "BUTTON_PAIR_ACTIVATED": return { cls:"good", text:`双人同步踩亮第 ${ev.completed || ""} 组踏板` };
      case "STAGE_SECTION_COLLAPSED": return { cls:"boss", text:`舞台第 ${ev.section || ""} 区炸塌！` };
      case "SKILL": return { cls:"warn", text:skillReleaseText[ev.skill] || `${enemy || "敌人"}释放${TELEGRAPH_CN[ev.skill] || "技能"}` };
      case "MAGE_WIND": return { cls:"warn", text:`${who(ev.player)}被法师拉动一格` };
      case "MAGE_WIND_BLOCKED": return { cls:"", text:`${who(ev.player)}抵住法师引风` };
      case "DISSONANCE_WIND": {
        const moved = ev.from && ev.to && (ev.from.x !== ev.to.x || ev.from.y !== ev.to.y);
        return { cls:"warn", text:moved ? `${target}被不协和狂风吹动` : `不协和狂风未推动${target}` };
      }
      case "CONDUCTOR_TELEPORT":
      case "NECRODANCER_TELEPORT": return { cls:"boss", text:"指挥家闪现瞬移" };
      case "BELL_BROKEN": return { cls:"boss", text:"大钟被守钟人冲锋撞碎！" };
      case "BELL_RUNG": {
        const ringer = combatActorName(ev.by) || (["dead_ringer", "bell_warden"].includes(ev.by) ? "守钟人" : who(ev.by));
        return { cls:"warn", text:`${ringer}敲响大钟` };
      }
      case "RINGER_REINFORCEMENT":
      case "BELL_RESUMMONED": return { cls:"warn", text:`${enemy || "敌人"}被召来` };
      case "CHARGE_BLOCKED": return { cls:"warn", text:`${enemy || "敌人"}挡住守钟人的冲锋` };
      case "RINGER_GATE_KILL": return { cls:"good", text:`新金锣解锁进度 ${ev.kills} / ${ev.required}` };
      case "RINGER_KNOCKBACK": return { cls:"", text:"守钟人被击退" };
      case "RINGER_STUNNED": return { cls:"good", text:"守钟人眩晕破防，可发动攻击！" };
      case "RINGER_WOKE": return { cls:"warn", text:"守钟人苏醒，重披护甲！" };
      default: return { cls:"", text: EV_CN[ev.type] || "战斗事件" };
    }
  }

  function visibleFrameEvents(frame, prev) {
    const events = frame.events || [];
    const matches = (type, player) => events.some(other => other.type === type && (player == null || other.player === player));
    const distinct = events.filter(ev => {
      if (ev.type === "ICE_HIT" && ev.player != null) return !matches("FROZEN", ev.player);
      if (ev.type === "INVERTED" && ev.player != null) return !matches("REVERSE", ev.player);
      if (ev.type === "FIELD_RESOLVED" && ev.kind === "REVERSE") return !matches("REVERSE");
      if (ev.type === "RINGER_STUNNED") return !matches("GONG_STRUCK");
      return true;
    });
    const priority = ev => {
      if (ev.type === "PLAYER_DAMAGED") return 0;
      if (ev.player != null && ["FROZEN", "ICE_HIT", "THAWED", "GRAB", "GRAB_RELEASE", "REVERSE", "INVERTED"].includes(ev.type)) return 1;
      if (["GONG_STRUCK", "RINGER_STUNNED", "LUTE_PICKED_UP", "STAGE_CHANGED", "THROW"].includes(ev.type)) return 2;
      return 3;
    };
    return [...distinct, ...naturalThaws(prev, frame)].sort((a, b) => priority(a) - priority(b));
  }

  function updateHud() {
    if (!data) return;
    const f = data.frames[step];
    const en = f.encounter || {};
    const stageName = f.stage === "ringer" ? "守钟人" : "指挥家";
    const turnNow = f.turn_id ?? f.beats ?? step;

    $("phase-pill").textContent = `${stageName} · 阶段 ${f.phase || 1}`;
    const outEl = $("outcome-pill");
    if (f.type === "result") {
      outEl.hidden = false;
      outEl.textContent = f.outcome === "WIN" ? "✓ 通关胜利" : "✕ 挑战阵亡";
      outEl.className = "pill " + (f.outcome === "WIN" ? "outcome-win" : "outcome-loss");
    } else {
      outEl.hidden = true;
    }

    const actKey = step ? data.actions[step - 1] : null;
    $("act-box").innerHTML = step ? `本拍指令：<strong>${ACTION_CN[actKey] || actKey || "—"}</strong>` : `本拍指令：<strong>开局就位</strong>`;

    const boss = (f.enemies || []).find(e => e.kind === "BELL_WARDEN" || e.kind === "CONDUCTOR");
    const telPill = $("tel-pill");
    const activeTels = (f.enemies || []).filter(e => e.telegraph);
    if (activeTels.length) {
      const top = boss?.telegraph ? boss : activeTels[0];
      const isStun = top.telegraph === "RINGER_STUNNED";
      const rem = top.telegraph_data?.resolves_on != null ? Math.max(0, top.telegraph_data.resolves_on - turnNow)
        : (top.telegraph_data?.through_turn != null ? Math.max(0, top.telegraph_data.through_turn - turnNow) : null);
      const timing = rem == null ? "" : (isStun ? `（剩 ${rem} 拍）` : (rem <= 0 ? "（下拍爆发！）" : `（${rem} 拍后）`));
      telPill.hidden = false;
      telPill.textContent = `⚠ ${combatActorName(top.kind) || "敌人"}：${TELEGRAPH_CN[top.telegraph] || "蓄势"}${timing}`;
    } else if (en.field_warning) {
      const rem = en.field_warning.resolves_on != null ? Math.max(0, en.field_warning.resolves_on - turnNow) : null;
      const timing = rem == null ? "" : (rem <= 0 ? "（下拍爆发！）" : `（${rem} 拍后）`);
      telPill.hidden = false;
      telPill.textContent = `⚠ 场域预警：${TELEGRAPH_CN[en.field_warning.kind] || en.field_warning.kind}${timing}`;
    } else {
      telPill.hidden = true;
    }

    // Boss Card
    $("boss-name").textContent = boss ? (data.actors?.[boss.kind] || stageName) : stageName;
    if (boss) {
      $("boss-hp-text").textContent = `${boss.hp} / ${boss.max_hp} HP${boss.invulnerable ? " · 护盾免伤" : " · 可伤害"}`;
      $("boss-hp-fill").style.width = `${Math.max(0, Math.min(100, (boss.hp / boss.max_hp) * 100))}%`;
      paintCanvasIcon($("boss-icon"), g => drawEnemyEntity(g, boss, step, f.phase || 1, en, null));
    } else {
      $("boss-hp-text").textContent = f.outcome === "WIN" ? "已击败" : "—";
      $("boss-hp-fill").style.width = "0%";
    }

    const stats = [];
    if (f.stage === "ringer") {
      const doneB = (en.bells || []).filter(b => b.rung || b.broken).length;
      $("stage-progress").textContent = `大钟 ${doneB}/4`;
      stats.push(`<span class="mini-tag ${doneB >= 4 ? "ok" : ""}">大钟 ${doneB}/4</span>`);
      if (en.gong) stats.push(`<span class="mini-tag alert">金锣已显现</span>`);
      if (en.wake_gate) stats.push(`<span class="mini-tag">清怪唤醒 ${en.wake_gate.kills}/${en.wake_gate.required}</span>`);
    } else {
      const doneP = en.completed || 0, totP = en.total || 4;
      $("stage-progress").textContent = `踏板 ${doneP}/${totP}`;
      stats.push(`<span class="mini-tag ${doneP >= totP ? "ok" : ""}">双人踏板 ${doneP}/${totP}</span>`);
      if (en.lute?.held_by) stats.push(`<span class="mini-tag ok">已持黄金鲁特琴</span>`);
      else if (en.lute) stats.push(`<span class="mini-tag">金琴在场上</span>`);
      if (en.stage_bomb) {
        const br = Math.max(0, (en.stage_bomb.resolves_on ?? turnNow) - turnNow);
        stats.push(`<span class="mini-tag alert">舞台炸弹 ${br <= 0 ? "下拍爆!" : br + " 拍"}</span>`);
      }
      if (en.field_warning) {
        const fr = Math.max(0, (en.field_warning.resolves_on ?? turnNow) - turnNow);
        stats.push(`<span class="mini-tag alert">场域${TELEGRAPH_CN[en.field_warning.kind] || en.field_warning.kind} ${fr <= 0 ? "下拍!" : fr + " 拍"}</span>`);
      }
    }
    if (boss?.telegraph) {
      stats.push(`<span class="mini-tag ${boss.telegraph === "RINGER_STUNNED" ? "ok" : "alert"}">抬手：${TELEGRAPH_CN[boss.telegraph] || boss.telegraph}</span>`);
    }
    $("boss-stats").innerHTML = stats.join("");

    // Players Card (Necro-style detailed 2-column pixel equipment slots!)
    const pWrap = $("players");
    pWrap.innerHTML = "";
    (f.players || []).forEach((p, idx) => {
      const isLead = idx === 0;
      const div = document.createElement("div");
      div.className = "unit-card " + (isLead ? "lead" : "partner");

      const items = p.items || [];
      const armor = items.find(x => x === "heavyplate" || x === "chainmail" || x === "armor") || null;
      const foods = (p.food || []).filter(Boolean);
      const foodKind = foods[0] || null;
      const foodCount = foods.length;
      const foodLabel = foodKind
        ? (foodCount > 1 && foods.every(x => x === foodKind)
            ? `${GEAR_CN[foodKind] || foodKind} ×${foodCount}`
            : foods.map(x => GEAR_CN[x] || x).join("/"))
        : "无食物";

      const cons = (p.consumables || []).filter(Boolean);
      const scrollSlot = cons.find(c => c.id && c.id.startsWith("scroll_"));
      const hasBackpack = items.includes("backpack");
      const hasHeart = items.includes("heart");
      const bombs = p.bombs || 0;

      let utilKind = null, utilLabel = "无道具", utilCount = 1, utilTitle = "道具";
      const extraTags = [];
      if (scrollSlot) {
        utilKind = scrollSlot.id;
        utilLabel = GEAR_CN[scrollSlot.id] || scrollSlot.id;
        utilCount = scrollSlot.count || 1;
        if (hasBackpack) extraTags.push("背包");
        if (hasHeart) extraTags.push("心之容器");
        if (bombs > 0) extraTags.push(`炸弹 ×${bombs}`);
      } else if (bombs > 0) {
        utilKind = "bomb"; utilLabel = `炸弹 ×${bombs}`; utilCount = bombs;
        if (hasBackpack) extraTags.push("背包");
        if (hasHeart) extraTags.push("心之容器");
      } else if (hasBackpack || hasHeart) {
        utilTitle = "辅助";
        utilKind = hasBackpack ? "backpack" : "heart";
        utilLabel = (hasBackpack && hasHeart) ? "背包·心容器" : (hasBackpack ? "背包" : "心之容器");
      }

      const slots = [
        {
          title: "武器",
          label: GEAR_CN[p.weapon] || p.weapon || "徒手",
          empty: !p.weapon || p.weapon === "fists",
          draw: g => (!p.weapon || p.weapon === "fists") ? drawFistsIcon(g) : drawWeapon(g, p.weapon),
        },
        {
          title: "护甲",
          label: armor ? GEAR_CN[armor] : "无护甲",
          empty: !armor,
          draw: g => drawArmorIcon(g, armor),
        },
      ];
      if (isLead || foodKind || utilKind) {
        if (isLead || foodKind) {
          slots.push({
            title: "食物",
            label: foodLabel,
            empty: !foodKind,
            draw: g => drawFoodIcon(g, foodKind, foodCount),
          });
        }
        if (isLead || utilKind) {
          slots.push({
            title: utilTitle,
            label: utilLabel,
            empty: !utilKind,
            draw: g => drawUtilityIcon(g, utilKind, utilCount),
          });
        }
      }

      const flags = [];
      for (const et of extraTags) flags.push(`<span class="mini-tag">${et}</span>`);
      if (p.frozen) flags.push(`<span class="mini-tag ice">冰冻 ${p.frozen_beats || ""}拍</span>`);
      if (p.inverted) flags.push(`<span class="mini-tag rev">反向 ${p.inverted_beats || ""}拍</span>`);
      if (p.grabbed_by) flags.push(`<span class="mini-tag alert">被猴抱住</span>`);

      div.innerHTML = `
        <div class="unit-row">
          <div class="unit-name">
            <span style="display:inline-block;width:9px;height:9px;border-radius:50%;background:${isLead ? ACCENT : PARTNER_COL}"></span>
            ${isLead ? (data.name + "（主角）") : "Dorian（搭档）"}
          </div>
          <div class="unit-hp-num">${p.hp} / ${p.max_hp} HP</div>
        </div>
        <div class="hearts">${renderHeartsHtml(p.hp, p.max_hp)}</div>
        <div class="equip-slots"></div>
        ${flags.length ? `<div class="unit-flags">${flags.join("")}</div>` : ""}`;

      const slotsWrap = div.querySelector(".equip-slots");
      for (const sl of slots) {
        const sc = document.createElement("div");
        sc.className = "equip-slot" + (sl.empty ? " empty" : "");
        sc.innerHTML = `<canvas width="64" height="64"></canvas><div><small>${sl.title}</small><strong title="${sl.label}">${sl.label}</strong></div>`;
        paintCanvasIcon(sc.querySelector("canvas"), sl.draw);
        slotsWrap.append(sc);
      }
      pWrap.append(div);
    });

    // Events Card
    const evList = $("events");
    const prevF = step > 0 ? data.frames[step - 1] : null;
    const evs = visibleFrameEvents(f, prevF).map(ev => describeEvent(ev, f, prevF));
    if (actKey === "WAIT") {
      evs.push({ cls:"wait", text:"原地等待" });
    }
    if (!evs.length) {
      let idleText = step === 0 ? "开局就位，准备迎战首领" : "双方依节拍走位";
      if (prevF && prevF.stage === f.stage && (f.players || []).length >= 2) {
        const moved = (f.players || []).map((p, idx) => {
          const pp = (prevF.players || []).find(u => u.id === p.id);
          return { name: idx === 0 ? (data.name || "主角") : "Dorian", did: Boolean(pp && (pp.x !== p.x || pp.y !== p.y)) };
        });
        if (moved[0]?.did && !moved[1]?.did) idleText = `${moved[0].name} 走位，${moved[1].name} 原地未动`;
        else if (!moved[0]?.did && moved[1]?.did) idleText = `${moved[1].name} 走位，${moved[0].name} 原地未动`;
        else if (!moved[0]?.did && !moved[1]?.did) idleText = "双方原地未动（受阻/等待）";
      }
      evs.push({ cls:"", text:idleText });
    }
    evList.replaceChildren(...evs.map(ev => {
      const item = document.createElement("li");
      item.className = ev.cls;
      item.textContent = ev.text;
      return item;
    }));
    evList.scrollTop = 0;

    $("count").textContent = `${step} / ${data.frames.length - 1} 拍`;
    $("seek").value = step;
    updateAudioBadge();
    for (const btn of $("marks").querySelectorAll("button")) {
      btn.classList.toggle("active", Number(btn.dataset.step) === step);
    }
  }

  function buildLegend() {
    const items = [
      ["守钟人·举锤", g => drawBellWarden(g, { kind:"BELL_WARDEN", hp:4, max_hp:4, telegraph:"MALLET_RAISED" }, 1, 1, false)],
      ["守钟人·眩晕", g => drawBellWarden(g, { kind:"BELL_WARDEN", hp:2, max_hp:4, telegraph:"RINGER_STUNNED" }, 1, 2, false)],
      ["指挥家·施法", g => drawConductor(g, { kind:"CONDUCTOR", hp:6, max_hp:6, telegraph:"PURPLE_BLAST" }, 1, 2, false)],
      ["红龙·喷火前摇", g => drawDragon(g, { kind:"RED_DRAGON", telegraph:"DRAGON_BREATH", telegraph_data:{direction:{dx:1,dy:0}} }, 1, false)],
      ["蓝龙·冰息前摇", g => drawDragon(g, { kind:"BLUE_DRAGON", telegraph:"ICE_BREATH", telegraph_data:{direction:{dx:1,dy:0}} }, 1, false)],
      ["巨蝠", g => drawBat(g, { kind:"GIANT_BAT" }, 0)],
      ["红蝙蝠", g => drawBat(g, { kind:"RED_BAT" }, 0)],
      ["食人魔·举棒", g => drawOgre(g, { kind:"OGRE", telegraph:"OGRE_SMASH" }, 1, false)],
      ["重牛头人", g => drawMinotaur(g, { kind:"HEAVY_MINOTAUR" }, 0, false)],
      ["黑骷髅骑士", g => drawSkeleton(g, { kind:"BLACK_SKELETON_KNIGHT" }, 0, false)],
      ["黑骷髅法师", g => drawSkeleton(g, { kind:"BLACK_SKELETON_MAGE", telegraph:"MAGE_WIND" }, 1, false)],
      ["裂界幽影", g => drawSpecter(g, { kind:"RIFT_SPECTER" }, 0, false)],
      ["地狱猎犬", g => drawHellhound(g, { kind:"HELLHOUND" }, 0, false)],
      ["红钟 / 金锣", g => drawGong(g, 1)],
      ["黄金鲁特琴", g => drawGoldenLute(g, 0, true)],
      ["舞台炸弹", g => drawStageBomb(g, { resolves_on:2 }, 0, 1)],
    ];
    const grid = $("legend-grid");
    grid.innerHTML = "";
    for (const [label, fn] of items) {
      const row = document.createElement("div");
      row.className = "legend-item";
      const cv = document.createElement("canvas");
      cv.width = 64; cv.height = 64;
      paintCanvasIcon(cv, fn);
      row.append(cv, document.createTextNode(label));
      grid.append(row);
    }
  }

  // --- Playback & 140 BPM Clock ---
  function stageStartOf(idx) {
    const st = data.frames[idx].stage;
    let p = idx;
    while (p > 0 && data.frames[p - 1].stage === st) p--;
    return p;
  }

  function syncClock(restartAudio = true) {
    const rate = Number($("rate").value) || 1;
    playback.speed = rate;
    playback.stageStartStep = stageStartOf(step);
    playback.anchorBeat = step;
    playback.anchorPerf = performance.now() / 1000;
    playback.beatPhase = 0;
    playback.heartPulse = 1.0;

    const ac = ensureAudio();
    const st = data.frames[step].stage;
    if (ac && ac.state === "running") {
      playback.anchorAudio = ac.currentTime;
      if (restartAudio) {
        if (!startOst(st, step - playback.stageStartStep, rate)) {
          if (!playback.intermission) startBossMusic(st, step - playback.stageStartStep, rate);
        }
      }
    } else {
      stopOst();
      playback.anchorAudio = null;
    }
  }

  function elapsedBeats() {
    const ac = audio.ctx;
    const sec = (playback.anchorAudio !== null && ac && ac.state === "running")
      ? Math.max(0, ac.currentTime - playback.anchorAudio)
      : Math.max(0, performance.now() / 1000 - playback.anchorPerf);
    return sec * playback.speed / BEAT_SEC;
  }

  function stop() {
    playing = false;
    if (rafId !== null) { cancelAnimationFrame(rafId); rafId = null; }
    stopOst();
    resetMotion();
    playback.beatPhase = 0;
    playback.heartPulse = 0;
    $("play").textContent = (data && step === data.frames.length - 1) ? "↺ 重播" : "▶ 播放";
    drawBoard();
    drawBeatBar();
  }

  let selectedBellPending = false;

  function go(n, pauseFirst = false, withStepSfx = false) {
    if (!data) return;
    if (pauseFirst) stop();
    const prevIdx = step;
    step = Math.max(0, Math.min(data.frames.length - 1, n));
    selectedBellPending = true;
    resetMotion();
    drawBoard();
    drawBeatBar();
    updateHud();
    if (withStepSfx && step === prevIdx + 1) {
      selectedBellPending = false;
      const ac = ensureAudio();
      const prevF = data.frames[prevIdx], nextF = data.frames[step];
      const fire = () => playEventSfx(prevF, nextF, 1, step);
      if (ac && ac.state === "suspended") {
        ac.resume().then(() => decodeEmbeddedSfx()).then(fire).catch(() => {});
      } else if (audio.sfxRaw && audio.sfxBuffers.size === 0) {
        decodeEmbeddedSfx().then(fire).catch(() => {});
      } else {
        fire();
      }
    }
    if (step === data.frames.length - 1 && playing) stop();
  }

  function previewSelectedBell() {
    if (!selectedBellPending || !audio.sfxEnabled) return;
    const selected = step;
    const cues = bellCues(data?.frames[selected]?.events || []);
    if (!cues.length) {
      selectedBellPending = false;
      return;
    }
    const ac = ensureAudio();
    const fire = () => {
      if (!selectedBellPending || step !== selected || ac?.state !== "running") return;
      selectedBellPending = false;
      playSceneSounds(cues, playing ? playback.speed : 1);
    };
    if (ac?.state === "suspended") ac.resume().then(fire).catch(() => {});
    else fire();
  }

  function tick() {
    if (!playing) return;
    const now = performance.now() / 1000;
    const dt = Math.min(0.08, Math.max(0, now - (playback.lastPerf || now)));
    playback.lastPerf = now;
    stepMotion(dt);
    playback.heartPulse = Math.max(0, playback.heartPulse - dt * 3.5);

    // Pause smoothly during relay stage transition (Bell Warden cleared -> Conductor Duet!)
    if (playback.intermission) {
      updateIntermissionUI(now);
      drawBoard();
      drawBeatBar();
      if (playing) rafId = requestAnimationFrame(tick);
      return;
    }

    const rel = elapsedBeats();
    const targetStep = Math.floor(playback.anchorBeat + rel);
    playback.beatPhase = (playback.anchorBeat + rel) - targetStep;

    if (targetStep > step) {
      if (step + 1 >= data.frames.length) { stop(); return; }
      const prevF = data.frames[step];
      const nextIdx = Math.min(data.frames.length - 1, step + 1);
      const nextF = data.frames[nextIdx];
      // Intercept relay transition (ringer -> duet) with a 6-beat dramatic breathing intermission!
      if (prevF.stage === "ringer" && nextF.stage === "duet") {
        beginIntermission(prevF, nextF, nextIdx);
        drawBoard();
        drawBeatBar();
        rafId = requestAnimationFrame(tick);
        return;
      }
      step = nextIdx;
      selectedBellPending = false;
      triggerBeatFx(prevF, nextF);
      playback.heartPulse = 1.0;
      playEventSfx(prevF, nextF, playback.speed, step);
      if (nextF.stage !== prevF.stage) {
        syncClock(true);
      }
      updateHud();
      if (step === data.frames.length - 1) {
        drawBoard(); drawBeatBar(); stop(); return;
      }
    }
    drawBoard();
    drawBeatBar();
    rafId = requestAnimationFrame(tick);
  }

  function play() {
    if (!data || data.frames.length < 2) return;
    if (step >= data.frames.length - 1) go(0, false);
    playing = true;
    $("play").textContent = "Ⅱ 暂停";
    const ac = ensureAudio();
    if (ac && audio.sfxEnabled && !Object.keys(audio.sfxRaw || {}).length) audio.foley ??= makeFoleyKit(ac);
    if (ac && ac.state === "suspended") {
      ac.resume().then(() => {
        if (playing) {
          syncClock(true);
          previewSelectedBell();
        }
      }).catch(() => {});
    }
    syncClock(true);
    if (ac?.state === "running") previewSelectedBell();
    playback.lastPerf = performance.now() / 1000;
    rafId = requestAnimationFrame(tick);
  }


  // Expose lightweight debug / showcase inspection hook on window for verification
  window.__duetViewer = {
    go: n => go(n, true, false),
    getStep: () => step,
    getFrameCount: () => data ? data.frames.length : 0,
    getSfxKeys: () => audio.sfxRaw ? Object.keys(audio.sfxRaw) : [],
    getDecodedSfxCount: () => audio.sfxBuffers.size,
    getCuesAt: (idx, rate = 1) => sceneCues(idx > 0 ? data.frames[idx - 1] : null, data.frames[idx], rate),
    getMixAt: (idx, rate = 1) => planSceneMix(
      sceneCues(idx > 0 ? data.frames[idx - 1] : null, data.frames[idx], rate), rate),
    getFoleyReport: () => {
      const ac = ensureAudio();
      audio.foley ??= makeFoleyKit(ac);
      const out = {};
      for (const [k, buf] of Object.entries(audio.foley)) {
        const d = buf.getChannelData(0);
        let peak = 0, bad = 0;
        for (let i = 0; i < d.length; i++) {
          if (!Number.isFinite(d[i])) bad++;
          const a = Math.abs(d[i]);
          if (a > peak) peak = a;
        }
        out[k] = { sec: Number(buf.duration.toFixed(3)), peak: Number(peak.toFixed(3)), bad };
      }
      return out;
    },
    exportFoleyWavBase64: key => {
      const ac = ensureAudio();
      audio.foley ??= makeFoleyKit(ac);
      const buf = audio.foley[key];
      if (!buf) return "";
      const ch = buf.getChannelData(0), sr = buf.sampleRate, n = ch.length;
      const ab = new ArrayBuffer(44 + n * 2);
      const dv = new DataView(ab);
      const ws = (off, s) => { for (let i = 0; i < s.length; i++) dv.setUint8(off + i, s.charCodeAt(i)); };
      ws(0, "RIFF"); dv.setUint32(4, 36 + n * 2, true); ws(8, "WAVE");
      ws(12, "fmt "); dv.setUint32(16, 16, true); dv.setUint16(20, 1, true); dv.setUint16(22, 1, true);
      dv.setUint32(24, sr, true); dv.setUint32(28, sr * 2, true); dv.setUint16(32, 2, true); dv.setUint16(34, 16, true);
      ws(36, "data"); dv.setUint32(40, n * 2, true);
      for (let i = 0; i < n; i++) dv.setInt16(44 + i * 2, Math.max(-1, Math.min(1, ch[i])) * 32767, true);
      const bytes = new Uint8Array(ab);
      let bin = "";
      for (let i = 0; i < bytes.length; i += 0x8000) bin += String.fromCharCode(...bytes.subarray(i, i + 0x8000));
      return btoa(bin);
    },
    getSpeechLog: () => Array.from(speechByFrame.entries()).map(([s, v]) => ({ step: s, key: v.key, kind: v.kind, en: v.en, cn: v.cn, voice: v.voice })),
    ensureAudio: () => { ensureAudio(); return decodeEmbeddedSfx(); },
    previewIntermission: () => {
      const idx = data.frames.findIndex((fr, i) => i > 0 && data.frames[i - 1].stage === "ringer" && fr.stage === "duet");
      if (idx > 0) {
        go(idx - 1, true, false);
        playing = true;
        beginIntermission(data.frames[idx - 1], data.frames[idx], idx);
        playback.intermission.startPerf = performance.now() / 1000 - playback.intermission.bannerAfterSec - 0.8;
        updateIntermissionUI(performance.now() / 1000);
        drawBoard();
        playing = false;
      }
    },
    drawBoard,
  };

  async function boot() {
    atlas = window.duetAtlas;
    const sfxText = $("sfx-data")?.textContent.trim();
    if (sfxText) {
      try { audio.sfxRaw = JSON.parse(sfxText); } catch {}
    }
    heroImg.onload = () => { heroCache.clear(); renderPortrait(); drawBoard(); };
    heroImg.src = atlas.src;

    const raw = Uint8Array.from(atob($("data").textContent.trim()), c => c.charCodeAt(0));
    const jsonText = await new Response(new Blob([raw]).stream().pipeThrough(new DecompressionStream("gzip"))).text();
    data = JSON.parse(jsonText);
    data.actors = window.duetActors;
    speechByFrame = buildBossSpeechTimeline(data.frames);

    $("seek").max = data.frames.length - 1;
    $("seek").oninput = e => go(Number(e.target.value), true, false);
    $("seek").onchange = previewSelectedBell;
    $("play").onclick = () => playing ? stop() : play();
    $("prev").onclick = () => go(step - 1, true, false);
    $("next").onclick = () => go(step + 1, true, true);
    $("rate").onchange = () => { updateAudioBadge(); if (playing) syncClock(true); else drawBeatBar(); };
    $("audio-toggle").onclick = () => {
      audio.enabled = !audio.enabled;
      ensureAudio(); applyVolume();
      if (!audio.enabled) stopOst();
      else if (playing) syncClock(true);
      updateAudioBadge();
    };
    $("sfx-toggle").onclick = () => {
      audio.sfxEnabled = !audio.sfxEnabled;
      const ac = ensureAudio();
      if (ac && ac.state === "suspended") ac.resume().catch(() => {});
      applyVolume();
      updateAudioBadge();
    };
    $("volume").oninput = e => {
      audio.volume = Number(e.target.value) / 100;
      ensureAudio(); applyVolume();
    };
    $("intermission").onclick = () => { if (playback.intermission) finishIntermission(); };

    document.addEventListener("keydown", e => {
      if (["INPUT","SELECT","BUTTON","SUMMARY"].includes(e.target.tagName)) return;
      if (e.code === "Space") {
        e.preventDefault();
        if (playback.intermission) finishIntermission();
        else playing ? stop() : play();
      }
      else if (e.code === "ArrowRight") { e.preventDefault(); go(step + 1, true, true); }
      else if (e.code === "ArrowLeft") { e.preventDefault(); go(step - 1, true, false); }
      else if (e.code === "KeyM") { e.preventDefault(); $("audio-toggle").click(); }
      else if (e.code === "KeyS") { e.preventDefault(); $("sfx-toggle").click(); }
    });

    new ResizeObserver(() => { drawBoard(); drawBeatBar(); }).observe($("board-wrap"));

    const marks = $("marks");
    for (const [n, title] of data.milestones || []) {
      const b = document.createElement("button");
      b.type = "button"; b.dataset.step = String(n);
      b.textContent = `${n} · ${title}`;
      b.onclick = () => {
        go(n, true);
        previewSelectedBell();
      };
      marks.append(b);
    }

    const kitDesc = Object.entries(data.kit || {}).map(([k, v]) =>
      `${data.actors?.[k] || k}：${(v || []).map(i => GEAR_CN[i] || i).join("、") || "默认装备"}`
    ).join("　｜　");
    $("meta").textContent = `选手 ${data.name}　｜　原关序号 ${data.id}　｜　${kitDesc}　｜　完整观测 SHA-256 ${data.hash}`;

    buildLegend();
    renderPortrait();

    // Support URL hash #step=123 for instant jumping!
    const m = location.hash.match(/step=(\d+)/);
    go(m ? Number(m[1]) : 0, false);
    window.addEventListener("hashchange", () => {
      const target = location.hash.match(/step=(\d+)/);
      go(target ? Number(target[1]) : 0, true, false);
    });
  }

  boot().catch(err => {
    $("phase-pill").textContent = "回放加载失败";
    $("events").innerHTML = `<li class="warn">${String(err)}</li>`;
  });
})();
