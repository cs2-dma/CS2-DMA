"use strict";

const http = require("node:http");
const fs = require("node:fs");
const path = require("node:path");
const root = path.resolve(__dirname, "../../..");
const assets = path.join(root, "src/Features/WebRadar/Assets");
const viewer = fs.readFileSync(path.join(assets, "viewer.js"), "utf8");
const page = fs.readFileSync(path.join(assets, "index.html"), "utf8");
const names = ["normalizeDisplayText", "setMaskedIcon", "setWeaponIcon", "weaponUsesAmmo", "resolveIconName",
  "render", "buildRosterSignature", "renderRoster", "shouldShowOnRadar", "followPlayerKey",
  "syncFollowPlayers", "updateBombStatus", "clamp",
  "createMarkerImage", "rectsOverlap", "grenadeCaption", "placeGrenadeCaption", "isRosterPlayerAlive",
  "getRadarPosition", "projectRadarPoint", "drawWorldGrenades", "drawPlayerMarker", "drawSmokeTimers",
  "createPlayerCard", "updatePlayerCard", "formatWeaponName", "weaponNameFromId"];
const renderer = names.map(name => {
  const start = viewer.indexOf(`function ${name}(`);
  const end = viewer.indexOf("\n}", start);
  if (start < 0 || end < start) throw new Error(`Missing function ${name}`);
  return viewer.slice(start, end + 2);
}).join("\n");
const labels = [["KNOWN_ICONS", "\n]);"], ["GRENADE_ICONS", "\n]);"],
  ["ICON_ALIASES", "\n});"], ["WEAPON_ID_TO_ICON", "\n};"], ["WEAPON_LABELS", "\n};"],
  ["GRENADE_STYLES", "\n};"]].map(([name, ending]) => {
  const start = viewer.indexOf(`const ${name} =`);
  const end = viewer.indexOf(ending, start);
  if (start < 0 || end < start) throw new Error(`Missing catalog ${name}`);
  return viewer.slice(start, end + ending.length);
}).join("\n");
const manifest = JSON.parse(fs.readFileSync(path.join(root, "src/assets/weapon_icons/manifest.json"), "utf8"));
const html = `<!doctype html><html lang="en"><head><meta charset="utf-8">
<title>WebRadar card regression</title><link rel="icon" href="data:,"><link rel="stylesheet" href="/viewer.css">
<style>html,body{height:auto;overflow:auto}body{padding:24px}body::before,body::after{display:none}
main{display:flex;flex-wrap:wrap;gap:20px}section.team-panel{height:clamp(606px, 85dvh, 748px)}
#preview{display:flex;gap:24px;width:fit-content;padding:18px;background:#09090b}
h1{font-size:20px}h2{font-size:16px}#result{white-space:pre-wrap}#icon{width:48px;height:48px}
#catalog{display:grid;grid-template-columns:repeat(auto-fill,minmax(160px,1fr));gap:12px;margin-top:16px}
.sample{display:flex;align-items:center;gap:10px;min-height:30px;padding:8px;background:#091723;border-radius:8px}
.sample label{font-size:12px}</style>
</head><body><h1>WebRadar card regression</h1><pre id="result">Running</pre><div id="preview"></div><main id="cards"></main>
<h2>All equipment: consistent silhouettes</h2><div id="catalog"></div>
<h2>CT incendiary: original proportions</h2><div id="icon"></div>`;
const fixtureScript = `<script>
const tr = text => text;
const S = {language: 'en', settings: {cameraMode: 'north', showAlive: true, showT: true, showCt: true},
  followPlayer: 'local', rosterSignatures: {}, rosterCards: {t: new Map(), ct: new Map()},
  bombUi: {active: false}, bombTimerSuppressUntil: 0, grenadeCaptions: []};
const TEAM_T = 2, TEAM_CT = 3, IS_ONLY_RADAR = false;
const el = {followPlayer: document.createElement('select')};
for (const id of ['terrorist-list', 'counter-terrorist-list', 'terrorist-count', 'counter-terrorist-count',
  'radar-message', 'bomb-status', 'bomb-time-left', 'bomb-time-progress', 'defuse-timer-row',
  'defuse-time-left', 'defuse-time-progress']) {
  el[id.replace(/-(.)/g, (_, c) => c.toUpperCase())] = document.getElementById(id) || document.createElement('div');
}
const getRosterAccent = p => p.m_team === 3 ? '#84c8ed' : '#df7d29';
const resolveModelName = p => p.m_team === 3 ? 'ctm_sas' : 'tm_phoenix';
${labels}
${renderer}
const manifest = ${JSON.stringify(manifest.icons)};
const inventory = ['hegrenade','incgrenade','flashbang','smokegrenade'];
function examplePlayer(right, i) {
  const names = right ? ['Dayo','Harvey','Ulric','Uri','Walt'] : ['Panama','Pines','Vox','York','Xonsu'];
  return {m_team: right ? 3 : 2, m_name: names[i], m_money: [800,4700,16000,2000,100][i],
    m_health: [100,82,100,46,100][i], m_armor: [0,95,100,0,100][i],
    m_weapon_id: (right ? [32,10,61,1,16] : [4,13,19,17,49])[i],
    m_ammo_clip: (right ? [13,25,12,7,30] : [20,33,40,30,0])[i],
    m_has_defuser: right && i % 2, m_has_bomb: !right && i === 4, m_grenades: inventory.slice(0,i)};
}
(async () => {
  // Render the real application shell with deterministic players, without connecting to a game.
  if (document.getElementById('app')) {
    const m_players = [];
    for (const right of [false, true]) {
      for (let i = 0; i < 5; ++i) {
        const p = examplePlayer(right, i);
        p.m_idx = i + (right ? 6 : 1);
        if (right ? i < 2 : i === 0) Object.assign(p, {m_is_dead: true, m_health: 0, m_armor: 0, m_grenades: []});
        m_players.push(p);
      }
    }
    S.payload = {m_players, m_local_team: 3};
    render();
    const phase = new URLSearchParams(location.search).get("phase") || "planted";
    const defusing = phase === "safe" || phase === "late";
    updateBombStatus({m_is_planted: true, m_is_ticking: true, m_is_defusing: defusing,
      m_is_defused: phase === "done", m_blow_time: phase === "planted" ? 26.7 : phase === "late" ? 2.4 : 8.2,
      m_defuse_time: defusing ? 3.6 : 0, m_defuse_length: 5});
    const shell = document.querySelector('.map-shell');
    shell.style.width = shell.style.height = Math.min(shell.clientWidth, shell.clientHeight) - 48 + 'px';
    document.getElementById('map-image').src = './data/de_dust2/radar.webp';
    document.getElementById('radar-message').classList.add('hidden');
    const canvas = document.getElementById('radar-overlay');
    const size = shell.clientWidth;
    const dpr = window.devicePixelRatio;
    canvas.width = canvas.height = Math.round(size * dpr);
    const ctx = canvas.getContext('2d');
    ctx.scale(dpr, dpr);
    const m_world_grenades = [
      {type: 'smoke', life: .8, position: {x: 340, y: -520}},
      {type: 'smoke', life: 14.3, position: {x: 650, y: -410}}
    ];
    const captions = drawWorldGrenades(ctx, {m_world_grenades}, {x:0, y:0, scale:1}, size, size, dpr);
    drawPlayerMarker(ctx, {isDead: true, state: {active:true, renderOpacity:1,
      renderX: size * 340 / 1024 - 30, renderY: size * 520 / 1024 - 28}}, 46, captions);
    drawSmokeTimers(ctx, captions);
    return;
  }
  const checks = [];
  // Count actual DOM mutations after initial layout, independently of device speed.
  const roster = document.createElement('div');
  roster.append(...Object.values(el));
  const players = Array.from({length: 10}, (_, i) => ({m_idx: i + 1, m_team: i < 5 ? 2 : 3,
    m_name: 'Player ' + i, m_money: 800, m_health: 100, m_armor: 100, m_weapon_id: 7, m_ammo_clip: 30}));
  S.payload = {m_players: players, m_local_team: 3};
  render();
  updateBombStatus(null);
  const observer = new MutationObserver(() => {});
  observer.observe(roster, {childList: true, attributes: true, characterData: true, subtree: true});
  for (let i = 0; i < 600; ++i) {
    render();
    updateBombStatus(null);
  }
  const idleChanges = observer.takeRecords().length;
  for (let i = 0; i < 600; ++i) {
    players[0].m_ammo_clip = 29 - i % 30;
    render();
    updateBombStatus(null);
  }
  const ammoChanges = observer.takeRecords().length;
  observer.disconnect();
  checks.push({ok: idleChanges === 0, test: 'unchanged roster mutations: ' + idleChanges});
  checks.push({ok: ammoChanges === 1200 && el.terroristList.querySelector('.player-card__weapon-name').textContent === 'AK-47 (0)',
    test: 'only the ammo caption and title should change: ' + ammoChanges});
  const checkTeams = (t, ct, test) => {
    render();
    checks.push({ok: el.terroristCount.textContent === String(t) && el.counterTerroristCount.textContent === String(ct) &&
      el.terroristList.querySelectorAll('.player-card:not(.is-dead)').length === t &&
      el.counterTerroristList.querySelectorAll('.player-card:not(.is-dead)').length === ct &&
      roster.querySelectorAll('.player-card').length === S.payload.m_players.length, test});
  };
  checkTeams(5, 5, 'full teams');
  S.renderPayload = {m_players: players.map(p => ({...p}))};
  players[1].m_is_dead = true;
  players[5].m_health = 0;
  players[7].m_is_dead = true;
  checkTeams(4, 3, 'live roster takes precedence over delayed positions');
  for (const p of players) p.m_is_dead = true;
  checkTeams(0, 0, 'round over');
  for (const p of players) Object.assign(p, {m_is_dead: false, m_health: 100});
  checkTeams(5, 5, 'respawn');
  S.payload.m_players = players.slice(2, 7);
  checkTeams(3, 2, 'partial teams');
  S.payload.m_players = [];
  checkTeams(0, 0, 'empty teams');
  const cards = [];
  const grenadeCards = [];
  const examples = ['VeryLongNicknameWithoutAnySpaces123456789', 'ОченьДлинныйНикИгрокаБезПробелов',
    '全世界最長的玩家名字測試測試測試測試', '😎🎮Игрок😎🎮LongName', 'Short'];
  for (const width of [360, 304, 232, 260, 320, 400, 220, 275, 253, 281, 305, 372]) for (const right of [false, true]) {
    const section = document.createElement('section');
    section.className = 'team-panel team-panel--' + (right ? 'right' : 'left');
    section.style.width = width + 'px';
    const title = document.createElement('div');
    title.className = 'team-panel__header';
    const side = right ? 'Counter-Terrorists' : 'Terrorists';
    title.innerHTML = '<span class="team-panel__name">' + side + '</span><span class="team-panel__count">' +
      (width === 360 ? examples.length : width + 'px') + '</span>';
    const list = document.createElement('div');
    list.className = 'team-panel__list';
    section.append(title, list);
    for (const name of examples) {
      const card = createPlayerCard(right);
      updatePlayerCard(card, {m_name: name, m_money: 16000, m_health: 100, m_armor: 100,
        m_team: right ? 3 : 2, m_weapon: right ? 'incgrenade' : 'molotov',
        m_weapon_id: right ? 48 : 46, m_grenades: ['incgrenade', 'molotov', 'flashbang', 'smokegrenade'],
        m_has_defuser: right}, 3);
      list.append(card.root);
      cards.push({card, width, right, name});
    }
    document.querySelector(width === 360 ? '#preview' : '#cards').append(section);
  }
  await document.fonts.ready;
  for (const {card, width, right, name} of cards) {
    for (const dead of [false, true, false]) {
      updatePlayerCard(card, {m_name: name, m_team: right ? 3 : 2, m_health: dead ? 0 : 100,
        m_money: 16000, m_armor: dead ? 0 : 100, m_is_dead: dead, m_weapon_id: 0}, 3);
      checks.push({ok: card.weaponName.textContent === '' && card.weaponIcon.hidden &&
        card.name.textContent === name, test: 'unknown weapon/death/' + dead + '/' + width});
    }
    updatePlayerCard(card, {m_name: name, m_team: right ? 3 : 2, m_health: 100, m_armor: 100,
      m_money: 16000, m_weapon_id: 7, m_ammo_clip: 30,
      m_grenades: ['incgrenade', 'molotov', 'flashbang', 'smokegrenade']}, 3);
    checks.push({ok: card.weaponName.textContent === 'AK-47 (30)' && !card.weaponIcon.hidden,
      test: 'weapon recovered/' + width});
  }
  await Promise.all(cards.map(({card}) => card.weaponIcon.decode()));
  const portraitGaps = new Map();
  for (const {card, width, right, name} of cards) {
    const top = card.root.querySelector('.player-card__top').getBoundingClientRect();
    const n = card.name.getBoundingClientRect();
    const money = card.money.getBoundingClientRect();
    const root = card.root.getBoundingClientRect();
    const portrait = card.model.getBoundingClientRect();
    const hp = card.healthValue.getBoundingClientRect();
    const armor = card.armorValue.getBoundingClientRect();
    const gap = right ? portrait.left - top.right : top.left - portrait.right;
    if (!portraitGaps.has(width)) portraitGaps.set(width, gap);
    checks.push({ok: Math.abs(gap - portraitGaps.get(width)) < 0.1,
      test: 'mirrored portrait gap/' + width + '/' + right + '/' + gap});
    checks.push({ok: Math.abs(hp.top - armor.top) < 1 &&
      (right ? armor.right < hp.left : hp.right < armor.left) &&
      gap >= (width >= 360 ? 19 : 12) &&
      portrait.width >= root.width * 0.29 && root.height >= 104,
      test: 'separate portrait and level HP/armor/' + width + '/' + right});
    const edgeGap = right ? money.left - root.left : root.right - money.right;
    const ok = n.left >= top.left - 1 && n.right <= top.right + 1 &&
      money.left >= top.left - 1 && money.right <= top.right + 1 &&
      (right ? money.right <= n.left : n.right <= money.left) &&
      card.money.clientWidth >= card.money.scrollWidth && edgeGap >= 17;
    checks.push({ok, test: (right ? 'CT' : 'T') + '/' + width + '/' + name});
    for (const util of card.util.querySelectorAll('.player-card__util-icon')) {
      const bounds = util.getBoundingClientRect();
      checks.push({ok: bounds.width === bounds.height && bounds.width >= (width >= 320 ? 18 : 16),
        test: 'utility frame/' + util.title + '/' + width});
    }
  }
  for (const {card, width, right, name} of cards) {
    const player = {m_team: right ? 3 : 2, m_name: name, m_health: 100, m_armor: 100,
      m_money: 16000, m_weapon_id: 7, m_ammo_clip: 30};
    const slots = () => [...card.util.children].map(el => {
      const box = el.getBoundingClientRect();
      return box.left + box.width / 2;
    });
    const baseline = slots();
    for (let i = 0; i <= 4; ++i) {
      updatePlayerCard(card, {...player, m_has_defuser: right, m_has_bomb: !right,
        m_grenades: inventory.slice(0,i)}, 3);
      const row = card.root.querySelector('.player-card__equipment').getBoundingClientRect();
      const stats = card.root.querySelector('.player-card__stats').getBoundingClientRect();
      const gear = card.util.getBoundingClientRect();
      const item = (right ? card.kit : card.bomb).getBoundingClientRect();
      const weapon = card.root.querySelector('.player-card__weapon').getBoundingClientRect();
      const header = card.root.querySelector('.player-card__top').getBoundingClientRect();
      const positions = slots();
      checks.push({ok: positions.length === 4 && positions.every((x,j) => Math.abs(x-baseline[j]) < 1) &&
        (right ? positions[0] > positions[3] : positions[0] < positions[3]) &&
        gear.left >= row.left - 1 && gear.right <= row.right + 1 &&
        header.bottom + 2 <= stats.top && stats.bottom + 2 <= weapon.top && weapon.bottom + 2 <= gear.top &&
        Math.abs(item.top - gear.top) < 1 &&
        (right ? gear.left - item.right : item.left - gear.right) >= 11 &&
        (right ? gear.left - item.right : item.left - gear.right) <= 21 &&
        item.left >= row.left - 1 && item.right <= row.right + 1 &&
        Math.abs(positions[1] - positions[0]) >= 24 && Math.abs(positions[1] - positions[0]) <= 32 &&
        card.weaponName.scrollWidth <= card.weaponName.clientWidth &&
        card.root.scrollWidth <= card.root.clientWidth && card.root.scrollHeight <= card.root.clientHeight,
        test: 'stable inventory/' + width + '/' + right + '/' + i});
    }
    const i = examples.indexOf(name);
    updatePlayerCard(card, examplePlayer(right, i), 3);
  }
  // Measure both painted edges, including transparent PNG padding and contain scaling.
  const probes = cards.filter(c => c.name === 'Short' && [220,260,360].includes(c.width));
  const canvas = document.createElement('canvas');
  const ctx = canvas.getContext('2d', {willReadFrequently:true});
  for (const item of manifest) {
    const sample = document.createElement('div');
    sample.className = 'sample';
    const icon = document.createElement('img');
    icon.className = 'player-card__weapon-icon';
    setWeaponIcon(icon, item.key);
    const label = document.createElement('label');
    label.textContent = formatWeaponName(item.key);
    sample.append(icon, label);
    document.querySelector('#catalog').append(sample);
    await icon.decode();
    const bounds = icon.getBoundingClientRect();
    checks.push({ok: icon.naturalWidth > 0 && bounds.height === 18 &&
      Math.abs(bounds.width - Math.min(52, 18*icon.naturalWidth/icon.naturalHeight)) < 0.1 &&
      weaponNameFromId(item.item_id) === item.key,
      test: 'weapon frame/asset/id/' + item.key});
    const w = canvas.width = icon.naturalWidth, h = canvas.height = icon.naturalHeight;
    ctx.drawImage(icon, 0, 0);
    const rgba = ctx.getImageData(0, 0, w, h).data;
    let left = w, rightPad = w;
    for (let pixel = 0; pixel < w*h; ++pixel) {
      if (rgba[pixel*4+3] < 35) continue;
      left = Math.min(left, pixel % w);
      rightPad = Math.min(rightPad, w - 1 - pixel % w);
    }
    for (const {card, right} of probes)
      updatePlayerCard(card, {...examplePlayer(right, 4), m_weapon_id: item.item_id}, 3);
    await Promise.all(probes.map(({card}) => card.weaponIcon.decode()));
    for (const {card, right, width} of probes) {
      const edge = right ? 'right' : 'left';
      const hp = card.root.querySelector('.player-card__stat-icon').getBoundingClientRect()[edge];
      const text = card.weaponName.getBoundingClientRect()[edge];
      const box = card.weaponIcon.getBoundingClientRect();
      const style = getComputedStyle(card.weaponIcon);
      const scale = Math.min(box.width/w, box.height/h);
      const x = box.left + (box.width - w*scale)/2;
      const start = x + left*scale, end = x + (w - rightPad)*scale;
      const gap = right ? start - text : text - end;
      const offset = (right ? end : start) - hp;
      checks.push({ok: !card.weaponIcon.hidden && style.objectFit === 'contain' &&
        card.weaponIcon.currentSrc === icon.currentSrc && Math.abs(offset) < 1 &&
        Math.abs(gap - 8) < 1,
        test: 'weapon edge/caption ' + item.key + '/' + width + '/' + right +
          ' gap=' + gap.toFixed(2) + ' offset=' + offset.toFixed(2)});
    }
    if (GRENADE_ICONS.has(item.key)) {
      checks.push({ok: icon.naturalHeight === 50 && icon.naturalWidth <= 50,
        test: 'grenade proportions/' + item.key});
      const card = createPlayerCard(false);
      updatePlayerCard(card, {m_name: item.key, m_team: 2, m_weapon: item.key,
        m_weapon_id: item.item_id, m_grenades: [item.key]}, 2);
      sample.append(card.root);
      grenadeCards.push(card.root);
      const util = card.util.querySelector('.player-card__util-icon');
      checks.push({ok: util.style.maskImage.includes(card.weaponIcon.getAttribute('src')) &&
        card.weaponIcon.getBoundingClientRect().height === util.getBoundingClientRect().height &&
        card.weaponIcon.title === util.title && card.weaponName.textContent === util.title,
        test: 'held/inventory asset/size/label/' + item.key});
    }
  }
  for (const {card, right} of probes) updatePlayerCard(card, examplePlayer(right, 4), 3);
  for (const card of grenadeCards) card.remove();
  document.querySelector('#icon').innerHTML = await (await fetch('/assets/icons/incgrenade.svg')).text();
  const group = document.querySelector('#icon svg g');
  const matrix = group.transform.baseVal.consolidate().matrix;
  const bounds = group.getBBox();
  checks.push({ok: matrix.a === matrix.d && bounds.width / bounds.height < 0.5,
    test: 'incendiary aspect ratio'});
  const failures = checks.filter(check => !check.ok);
  document.querySelector('#result').textContent = failures.length
    ? 'FAIL: ' + failures.length + ' ' + JSON.stringify(failures.slice(0, 10), null, 2)
    : 'PASS: ' + checks.length + ' layout / icon checks';
  fetch('/result', {method: 'POST', body: JSON.stringify({checks: checks.length, failures: failures.slice(0, 10)})});
})().catch(error => { (document.querySelector('#result') || document.body).textContent = 'ERROR: ' + error; });
</script>`;
const matchHtml = page.replace(/<script src="\.\/viewer\.js[^"]*"><\/script>/, () => fixtureScript);
if (matchHtml === page) throw new Error("Missing viewer script in index.html");

const types = {".css": "text/css", ".svg": "image/svg+xml", ".png": "image/png",
  ".webp": "image/webp", ".woff2": "font/woff2"};
const server = http.createServer((request, response) => {
  const url = new URL(request.url, "http://127.0.0.1");
  if (url.pathname === "/result" && request.method === "POST") {
    let body = "";
    request.on("data", data => { body += data; if (body.length > 8192) request.destroy(); });
    request.on("end", () => { console.log(body); response.end("OK"); });
    return;
  }
  if (url.pathname === "/" || url.pathname === "/match") {
    response.setHeader("Content-Type", "text/html; charset=utf-8");
    response.end(url.pathname === "/" ? html + fixtureScript + "</body></html>" : matchHtml);
    return;
  }
  const file = /^\/assets\/icons\/[a-z0-9_]+\.png$/.test(url.pathname)
    ? path.join(root, "src/assets/weapon_icons", path.basename(url.pathname) === 'health.png' ? 'healthshot.png' : path.basename(url.pathname))
    : path.resolve(assets, "." + decodeURIComponent(url.pathname));
  if (!file.startsWith(assets + path.sep) && !file.startsWith(path.join(root, "src/assets/weapon_icons") + path.sep)) {
    response.writeHead(403).end();
    return;
  }
  if (!fs.existsSync(file) || !fs.statSync(file).isFile()) {
    response.writeHead(404).end();
    return;
  }
  response.setHeader("Content-Type", types[path.extname(file)] || "application/octet-stream");
  response.setHeader("Cache-Control", "no-store");
  fs.createReadStream(file).pipe(response);
});
server.listen(8768, "127.0.0.1", () => console.log("WebRadar fixture: http://127.0.0.1:8768/"));
