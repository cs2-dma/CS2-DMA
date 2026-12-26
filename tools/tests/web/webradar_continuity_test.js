"use strict";

// Test the actual viewer functions without starting the game, DMA or a server.
const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const vm = require("node:vm");
const source = fs.readFileSync(path.join(__dirname,
  "../../../src/Features/WebRadar/Assets/viewer.js"), "utf8");
let now = 1000;
const marker = { state: {} };
const state = {};
const context = vm.createContext({
  S: state,
  performance: { now: () => now },
  ensureBombMarker: () => marker,
  getBombMarkerSize: () => 10
});
function loadFunction(name, targetContext = context) {
  const start = source.indexOf(`function ${name}(`);
  assert.ok(start >= 0, `Missing viewer function: ${name}`);
  // Top-level functions in viewer.js close at column zero.
  const end = source.indexOf("\n}", start);
  assert.ok(end > start, `Missing closing brace: ${name}`);
  vm.runInContext(source.slice(start, end + 2), targetContext, { filename: `viewer.js:${name}` });
}
const languageClient = vm.createContext({
  S:{language:"en",pendingLanguage:""}, LANGUAGE_CATALOGS:new Map([["en",{}]]),
  normalizeLanguageCode:code=>code, loadLanguageCatalog:()=>new Promise(()=>{})
});
loadFunction("requestLanguage", languageClient);
languageClient.requestLanguage("zh-CN");
assert.equal(languageClient.S.pendingLanguage,"zh-CN");
languageClient.requestLanguage("en");
assert.equal(languageClient.S.pendingLanguage,"","a late translation must not override the latest selection");

for (const name of ["clamp", "compactVec3", "hasFiniteVec3", "cloneVec3",
  "lerp", "deriveVelocity", "addVelocity", "sampleBombState", "getRadarPosition",
  "updateBombMarker"]) loadFunction(name);

for (const invalid of [null, undefined, [], [1, 2], [null, 2, 3], [NaN, 2, 3], [Infinity, 2, 3]]) {
  assert.equal(context.compactVec3(invalid), null);
}
assert.equal(context.hasFiniteVec3({ x: null, y: 1, z: 2 }), false);
assert.equal(context.hasFiniteVec3(context.compactVec3([0, 0, 0])), true);

// Decode the exact compact wire shape emitted when bomb state is known but
// its coordinate is not. Use the viewer's actual flag definitions/normalizer.
const flagsStart = source.indexOf("const BOMB_FLAGS_V2 =");
const flagsEnd = source.indexOf("\n};", flagsStart);
assert.ok(flagsStart >= 0 && flagsEnd > flagsStart);
vm.runInContext(source.slice(flagsStart, flagsEnd + 3), context);
context.normalizeLanguageCode = value => value;
loadFunction("normalizePayloadV2");
const wireBomb = context.normalizePayloadV2({ v: 2, seq: 1, ts: 1000,
  map: "test_map", p: [], b: [5, null, 30, 40, 0, 10], w: [] }).m_bomb;
assert.equal(wireBomb.m_is_planted, true);
assert.equal(wireBomb.m_is_ticking, true);
assert.equal(wireBomb.m_position, null);
assert.equal(wireBomb.m_blow_time, 30);

const planted = { m_is_planted: true, m_is_ticking: true, m_blow_time: 30,
  m_position: { x: 100, y: -100, z: 300 } };
{
  const classes = new Set(["hidden"]);
  const defuseClasses = new Set(["hidden"]);
  const classList = set => ({
    contains: key => set.has(key), add: key => set.add(key), remove: key => set.delete(key),
    toggle: (key, on) => on ? set.add(key) : set.delete(key)
  });
  const el = {bombStatus: {classList: classList(classes)}, bombTimeLeft: {}, bombTimeProgress: {style: {}},
    defuseTimerRow: {classList: classList(defuseClasses)}, defuseTimeLeft: {}, defuseTimeProgress: {style: {}}};
  const timer = vm.createContext({S: {bombUi: {active: false}, bombTimerSuppressUntil: 0}, el,
    performance: {now: () => now}, clamp: context.clamp});
  loadFunction("updateBombStatus", timer);
  timer.updateBombStatus(null);
  assert.ok(classes.has("hidden"));
  timer.updateBombStatus(planted);
  assert.ok(!classes.has("hidden"));
  assert.equal(el.bombTimeLeft.textContent, "30.0s");
  assert.equal(el.bombTimeProgress.style.transform, "scaleX(0.7500)");
  const defusing = {...planted, m_is_defusing: true, m_defuse_time: 5};
  timer.updateBombStatus(defusing);
  assert.ok(!defuseClasses.has("hidden") && classes.has("is-defuse-safe"));
  assert.equal(el.defuseTimeProgress.style.transform, "scaleX(0.5000)");
  timer.updateBombStatus({...defusing, m_blow_time: 3});
  assert.ok(classes.has("is-critical") && classes.has("is-defuse-late") && !classes.has("is-defuse-safe"));
  timer.updateBombStatus({...planted, m_blow_time: 2.9});
  assert.ok(defuseClasses.has("hidden") && classes.has("is-critical") && !classes.has("is-defuse-late"));
  timer.updateBombStatus({...defusing, m_is_defused: true});
  assert.ok(classes.has("hidden") && !timer.S.bombUi.active);
  timer.updateBombStatus(planted);
  assert.ok(defuseClasses.has("hidden") && !classes.has("is-defuse-late") && !classes.has("is-critical"));
}
const missing = { ...planted, m_position: null };
const sampled = context.sampleBombState(planted, missing, 1, 8, 0);
assert.equal(sampled.m_position, null, "Missing position must not become old coordinates/origin");
assert.equal(sampled.m_is_planted, true);
assert.equal(sampled.m_blow_time, 30, "A missing coordinate must not hide a valid timer");
assert.equal(context.sampleBombState(missing, missing, 1, 8, 0).m_position, null);

const dropped = { m_is_dropped: true, m_position: { x: 300, y: -100, z: 0 } };
const transition = context.sampleBombState(dropped, planted, 0.25, 8, 0);
assert.equal(transition.m_is_dropped, true);
assert.equal(transition.m_position.x, 300, "Do not combine old mode with new position");

const map = { x: 0, y: 0, scale: 1 };
function update(bomb, mapName = "test_map") {
  context.updateBombMarker(bomb, map, 1024, 1024, mapName);
}
update(planted);
assert.equal(marker.state.active, true);
const positionStamp = state.lastKnownBombPositionAt;
now += 300;
update(missing);
assert.equal(marker.state.active, true, "Brief coordinate gap retains planted marker");
assert.equal(state.lastKnownBombPositionAt, positionStamp, "Fallback must not renew its own TTL");
now += 351;
update(missing);
assert.equal(marker.state.active, false, "Repeated missing samples eventually expire");
now += 1;
update(planted);
update(missing, "different_map");
assert.equal(marker.state.active, false, "Never reuse a position from a different map");
update({ m_is_planted: false, m_is_dropped: false, m_position: null });
assert.equal(state.lastKnownBombPosition, null, "Terminal/inactive state clears marker cache");
update({ ...dropped, m_position: null });
assert.equal(marker.state.active, false, "No planted-to-dropped cache leakage");

let ingested = 0;
let resets = 0;
Object.assign(context, {
  sanitizePayload: p => p,
  requestLanguage: () => {},
  scheduleUiRender: () => {},
  updateMapAssets: () => {},
  ingestSnapshot: () => { ++ingested; return true; },
  getSnapshotSampleTime: p => p.m_ts || 0,
  resetSnapshotTimeline: () => { ++resets; state.renderPayload = null; }
});
state.mapDataCache = new Map([["test_map", {}]]);
state.payload = {m_seq:1,m_ts:1000,m_session:"A", m_map: "test_map", m_players: [{ m_team: 2 }, { m_team: 3 }] };
state.lastEntityPayloadAt = now;
loadFunction("payloadHasLiveEntities");
loadFunction("isSnapshotNewer");
loadFunction("hasSceneBoundary");
loadFunction("clearSceneVisuals");
loadFunction("applyPendingFollowSelection");
loadFunction("bridgePlayerReadGap");
loadFunction("flushPendingPayload");
const collapsed = {m_seq:2,m_ts:1001,m_session:"A", m_map: "test_map", m_players: [{ m_team: 2 }], m_bomb: planted };
state.pendingPayload = collapsed;
context.flushPendingPayload();
assert.equal(ingested, 1, "Team collapse must not suppress the next bomb/frame update");
assert.equal(state.payload, collapsed);
state.pendingPayload = {...collapsed,m_seq:1,m_ts:1000};
context.flushPendingPayload();
assert.equal(state.payload,collapsed,"Rejected frame must not update visible payload");
assert.equal(ingested,1);
assert.equal(context.isSnapshotNewer({...collapsed,m_seq:1,m_session:"B"},collapsed),true);
assert.equal(context.isSnapshotNewer({...collapsed,m_seq:3,m_ts:900},collapsed),false);
const empty = {m_seq:3,m_ts:1002,m_session:"A", m_map: "test_map", m_players: [], m_bomb: null };
state.pendingPayload = empty;
context.flushPendingPayload();
assert.equal(state.payload, empty, "An authoritative empty frame must not be rejected");
assert.equal(resets, 1);
context.schedulePayloadRender = () => {};
loadFunction("queuePayload");
const newestPending = {v:2,seq:100,ts:2000,sid:"C"};
context.queuePayload(newestPending);
assert.equal(state.pendingPayloadAt, now);
now += 12;
context.queuePayload({v:2,seq:99,ts:1999,sid:"C"});
assert.equal(state.pendingPayload,newestPending,"Coalescing replaced newest frame with old polling response");
assert.equal(state.pendingPayloadAt, now - 12, "Rejected frame overwrote arrival timestamp");
context.queuePayload({v:2,seq:1,ts:2001,sid:"D"});
assert.equal(state.pendingPayload.sid,"D");

Object.assign(context, {
  tr: text => text,
  getRosterAccent: () => "#84c8ed",
  resolveModelName: () => "ctm_sas"
});
for (const [name, ending] of [["KNOWN_ICONS", "\n]);"], ["GRENADE_ICONS", "\n]);"],
  ["ICON_ALIASES", "\n});"], ["WEAPON_ID_TO_ICON", "\n};"], ["WEAPON_LABELS", "\n};"]]) {
  const start = source.indexOf(`const ${name} =`);
  assert.ok(start >= 0, `Missing icon catalog: ${name}`);
  const end = source.indexOf(ending, start) + ending.length;
  vm.runInContext(source.slice(start, end), context);
}
for (const name of ["normalizeDisplayText", "resolveIconName", "formatWeaponName",
  "weaponNameFromId", "weaponUsesAmmo", "setMaskedIcon", "setWeaponIcon", "isRosterPlayerAlive", "updatePlayerCard", "buildRosterSignature"])
  loadFunction(name);
const icon = {style: {}};
context.setMaskedIcon(icon, "incgrenade");
assert.match(icon.style.maskImage, /incgrenade\.png/);
assert.equal(icon.style.mask, undefined, "Inline mask shorthand would override CSS alignment");
const manifest = JSON.parse(fs.readFileSync(path.join(__dirname,
  "../../../src/assets/weapon_icons/manifest.json"), "utf8"));
for (const entry of manifest.icons) {
  assert.equal(context.weaponNameFromId(entry.item_id), entry.key, `Wrong item mapping: ${entry.key}`);
  assert.equal(context.resolveIconName(entry.key, ""), entry.key);
  assert.ok(context.formatWeaponName(entry.key));
}
for (const [input, output] of [["weapon_ak47", "ak47"], ["gauge", "sawedoff"],
  ["Smoke", "smokegrenade"], ["weapon_incgrenade", "incgrenade"], ["HE", "hegrenade"],
  ["healthshot", "health"], ["Flash", "flashbang"], ["incendiary", "incgrenade"]]) {
  assert.equal(context.resolveIconName(input, "knife"), output);
  assert.equal(context.formatWeaponName(input), context.formatWeaponName(output));
}
assert.equal(context.resolveIconName("../fake", "knife"), "knife");
assert.equal(context.formatWeaponName("molotov"), "Molotov");
assert.equal(context.formatWeaponName("incgrenade"), "Incendiary");
for (const entry of manifest.icons) {
  const ammoExpected = ![41, 42, 43, 44, 45, 46, 47, 48, 49, 57, 59].includes(entry.item_id) && entry.item_id < 500;
  assert.equal(context.weaponUsesAmmo(entry.item_id, entry.key), ammoExpected, entry.key);
}
assert.equal(context.weaponUsesAmmo(Infinity, "ak47"), false);
assert.equal(context.weaponUsesAmmo(999, "ak47"), false);
assert.notEqual(context.buildRosterSignature([{m_weapon: "ak47", m_weapon_id: 7}]),
  context.buildRosterSignature([{m_weapon: "ak47", m_weapon_id: 0}]));
const makeElement = () => ({style: {setProperty() {}}, dataset: {}, classList: {toggle() {}}});
context.document = {
  createElement: () => makeElement(),
  createDocumentFragment: () => ({appendChild() {}})
};
const card = {
  root: makeElement(), name: {}, money: {}, healthValue: {}, armorValue: {}, model: {},
  kit: makeElement(), bomb: makeElement(), weaponIcon: makeElement(), weaponName: {},
  modelKey: "", weaponKey: "", utilKey: "0:0:0::en", util: {replaceChildren() {}}
};
for (const name of ["ExtremelyLongUnbrokenNickname0123456789", "ОченьДлинныйНикИмяИгрока😎🎮", "玩家名稱測試測試測試測試測試測試"]) {
  context.updatePlayerCard(card, {m_name: name, m_money: 16000, m_health: 100,
    m_armor: 100, m_weapon: "incgrenade", m_weapon_id: 48}, 3);
  assert.equal(card.name.textContent, name);
  assert.equal(card.name.title, name);
  assert.equal(card.money.textContent, "$16000");
  assert.match(card.weaponIcon.src, /incgrenade\.png$/);
  assert.equal(card.weaponIcon.dataset.weapon, "incgrenade");
}
context.updatePlayerCard(card, {m_name: "Test", m_weapon_id: 7, m_ammo_clip: 30}, 3);
assert.equal(card.weaponName.textContent, "AK-47 (30)");
assert.equal(card.weaponIcon.dataset.weapon, "ak47");
assert.match(card.weaponIcon.src, /ak47\.png$/);
assert.equal(card.weaponIcon.hidden, false);
context.updatePlayerCard(card, {m_name: "Test", m_weapon: "invalid", m_weapon_id: 0}, 3);
assert.equal(card.weaponName.textContent, "");
assert.equal(card.weaponIcon.hidden, true);
assert.equal(card.name.textContent, "Test");
context.updatePlayerCard(card, {m_name: "Test", m_is_dead: true, m_weapon_id: 0}, 3);
assert.equal(card.weaponName.textContent, "");
assert.equal(card.weaponIcon.hidden, true);
const playerFlagsStart = source.indexOf("const PLAYER_FLAGS_V2 =");
vm.runInContext(source.slice(playerFlagsStart, source.indexOf("\n};", playerFlagsStart) + 3), context);
context.TEAM_CT = 3;
loadFunction("compactVec2");
context.document.createDocumentFragment = () => ({children: [], appendChild(el) { this.children.push(el); }});
let utilIcons = [];
card.util.replaceChildren = fragment => { utilIcons = fragment.children; };
for (const stack of [[43, 43], [43], []]) {
  const frame = context.normalizePayloadV2({v: 2, seq: 1, ts: 1000, map: "de_mirage",
    p: [[1, "Test", 3, 0, 0, [0, 0, 0], 100, 0, 0, 0, 7, 30, stack]], b: [], w: []});
  context.updatePlayerCard(card, frame.m_players[0], 3);
  assert.equal(utilIcons.filter(el => el.style.maskImage?.includes("flashbang.png")).length, stack.length);
}
const fullInventory = {m_name: "Test", m_team: 3, m_grenades: ["flashbang","flashbang","hegrenade","smokegrenade"]};
context.updatePlayerCard(card, {...fullInventory, m_has_defuser: true}, 3);
assert.ok(!card.kit.hidden && card.bomb.hidden);
assert.equal(utilIcons.length, 4);
const slots = utilIcons;
context.updatePlayerCard(card, {...fullInventory, m_team: 2, m_has_bomb: true}, 3);
assert.ok(card.kit.hidden && !card.bomb.hidden);
assert.equal(utilIcons, slots, "Objective must not recreate grenade slots");
context.updatePlayerCard(card, {...fullInventory, m_has_defuser: true, m_is_dead: true}, 3);
assert.ok(card.kit.hidden && card.bomb.hidden);
{
  const players = [{m_team: 2, m_health: 100}, {m_team: 2, m_health: 70, m_is_dead: true},
    {m_team: 3, m_health: 0}, {m_team: 3, m_health: 80}, {m_team: 1, m_health: 100}];
  const el = {terroristCount: {}, counterTerroristCount: {}, radarMessage: makeElement()};
  const lengths = {};
  const roster = vm.createContext({el, TEAM_T: 2, TEAM_CT: 3, IS_ONLY_RADAR: false,
    S: {payload: {m_players: players}, renderPayload: {m_players: []}}, tr: value => value,
    renderRoster(_, team, entries) { lengths[team] = entries.length; },
    syncFollowPlayers() {}, shouldShowOnRadar: () => false});
  for (const name of ["isRosterPlayerAlive", "render"]) loadFunction(name, roster);
  const counts = () => {
    roster.render();
    return [el.terroristCount.textContent, el.counterTerroristCount.textContent];
  };
  assert.deepEqual(counts(), ["1", "1"], "Count living players even when no markers are visible");
  assert.deepEqual(lengths, {t: 2, ct: 2}, "Retain dead players in their rosters and exclude spectators");
  players[0].m_health = 0;
  players[3].m_is_dead = true;
  assert.deepEqual(counts(), ["0", "0"]);
  for (const player of players) Object.assign(player, {m_health: 100, m_is_dead: false});
  assert.deepEqual(counts(), ["2", "2"]);
  players[0].m_team = 3;
  assert.deepEqual(counts(), ["1", "3"]);
}
const svg = fs.readFileSync(path.join(__dirname,
  "../../../src/Features/WebRadar/Assets/assets/icons/incgrenade.svg"), "utf8");
assert.match(svg, /transform="translate\(8\.85 0\)"/);
assert.doesNotMatch(svg, /scale\(2\.133/);
const css = fs.readFileSync(path.join(__dirname,
  "../../../src/Features/WebRadar/Assets/viewer.css"), "utf8");
assert.match(css, /\.player-card__top\s*\{[^}]*width:\s*100%/);
assert.match(css, /\.player-card__name\s*\{[^}]*flex:\s*1 1 auto/);
assert.match(css, /\.player-card__money\s*\{[^}]*flex:\s*0 0 auto/);

const viewerHtml = fs.readFileSync(path.join(__dirname, "../../../src/Features/WebRadar/Assets/index.html"), "utf8");
assert.doesNotMatch(viewerHtml, /id="(?:connection-pill|connection-text|map-name)"/);
const labels = vm.createContext({S: {labelMeasureCache: new Map(), grenadeCaptions: []}});
for (const name of ["clamp", "rectsOverlap", "placeGrenadeCaption", "normalizeDisplayText",
  "measureLabelText", "fitLabelTextSafe", "grenadeCaption"]) loadFunction(name, labels);
const textCtx = {measureText: text => ({width: text.length * 6})};
assert.equal(labels.fitLabelTextSafe(textCtx, "🚀Nickname", 12), "🚀");
for (let i = 0; i < 1024; i++) labels.measureLabelText(textCtx, "sample" + i);
assert.ok(labels.S.labelMeasureCache.size <= 512);
const place = (x, y, previous = []) => labels.placeGrenadeCaption(x, y, 14, 72, 16, 300, 200, previous);
const first = place(147.5, 80);
assert.equal(first.x + first.width / 2, 147.5);
assert.ok(first.y > 80 + 14);
const second = place(147.5, 80, [first]);
assert.ok(!labels.rectsOverlap(first, second));
assert.ok(place(4, 100).x >= 0 && place(299, 100).x + 72 <= 300);
assert.ok(place(150, 196).y + 16 < 196 - 14);
assert.equal(labels.placeGrenadeCaption(1, 1, 10, 72, 16, 40, 40, []), null);
const lines = [];
const captionCtx = {...textCtx, clearRect() {}, setTransform() {},
  fill() { assert.fail("Timer text must not have a background"); },
  strokeText() { assert.fail("Timer text must not have an outline"); },
  fillText(text, x) { assert.equal(this.textAlign, "center"); lines.push([text, x]); }};
labels.createMarkerImage = () => ({getContext: () => captionCtx});
const stylesStart = source.indexOf("const GRENADE_STYLES =");
assert.ok(stylesStart >= 0);
labels.WEAPON_LABELS = {};
vm.runInContext(source.slice(stylesStart, source.indexOf("\n};", stylesStart) + 3), labels);
const {smoke, inferno: fire} = vm.runInContext("GRENADE_STYLES", labels);
const image = labels.grenadeCaption(0, smoke, 143, 1);
assert.equal(captionCtx.shadowColor, "transparent");
assert.equal(lines[0][1], image.width / 2);
assert.equal(labels.grenadeCaption(0, smoke, 143, 1), image);
labels.grenadeCaption(0, fire, 42, 1);
labels.grenadeCaption(0, fire, 42, 2);
assert.deepEqual(lines.map(entry => entry[0]), ["14.3s", "Fire 4.2s", "Fire 4.2s"]);
for (const name of ["getRadarPosition", "projectRadarPoint", "drawWorldGrenades", "drawSmokeTimers"]) {
  loadFunction(name, labels);
}
// Match the actual projected circle, including fractional pixels and rotated maps.
for (const size of [320, 600, 749, 1024]) for (const dpr of [1, 1.25, 2]) {
  for (const angle of [0, 43, 90]) {
    labels.S.camera = {x: 0.5, y: 0.5, angle};
    const circles = [], timers = [];
    const ctx = {save() {}, restore() {}, beginPath() {}, fill() {}, stroke() {},
      arc(x, y, radius) { circles.push({x, y, radius}); },
      drawImage(image, x, y, width, height) { timers.push({x, y, width, height}); }};
    const payload = {m_world_grenades: [
      {type: "smoke", life: .8, position: {x: 340, y: -520}},
      {type: "smoke", life: 14.3, position: {x: 650, y: -410}},
      {type: "smoke", life: 0, position: {x: 700, y: -600}}
    ]};
    const captions = labels.drawWorldGrenades(ctx, payload, map, size, size, dpr);
    assert.equal(timers.length, 0, "Smoke timers must draw above the death cross");
    labels.drawSmokeTimers(ctx, captions);
    assert.equal(timers.length, 2);
    for (const [i, timer] of timers.entries()) {
      const circle = circles[i];
      assert.ok(Math.abs(timer.x + timer.width / 2 - circle.x) < 1e-6);
      assert.ok(Math.abs(timer.y + timer.height / 2 - circle.y) < 1e-6);
      assert.ok(timer.width <= circle.radius * 2 + 1e-6);
    }
    assert.equal(labels.S.grenadeCaptions[0].tenths, 8);
    assert.equal(labels.S.grenadeCaptions[1].tenths, 143);
  }
}
console.log("Smoke timers passed: center, rotation, fractional DPR, size and expiry.");

const replayState = {snapshots: [], markers: new Map(), lastKnownPositions: new Map(),
  mapDataCache: new Map([["de_mirage", {}], ["de_inferno", {}]]), bombUi: {}};
const replay = vm.createContext({S: replayState, performance: {now: () => now},
  IS_MOBILE_CLIENT: false, IS_PRIVATE_OR_LOCAL_HOST: true,
  sanitizePayload: value => value, requestLanguage() {},
  tr: key => key,
  updateMapAssets(mapName) { replayState.currentMap = mapName; }, scheduleUiRender() {}});
for (const name of ["SNAPSHOT_BUFFER_LIMIT", "INITIAL_RENDER_DELAY_MS", "RENDER_DELAY_MIN_MS",
  "RENDER_DELAY_MAX_MS", "MARKER_VISUAL_HOLD_MS"]) {
  const start = source.indexOf(`const ${name} =`);
  vm.runInContext(source.slice(start, source.indexOf(";", start) + 1), replay);
}
for (const name of ["clamp", "lerp", "shortestAngleDelta", "hasFiniteVec3", "cloneVec3",
  "deriveVelocity", "addVelocity", "getPlayerVelocity", "hermiteInterpolateVec3",
  "getSnapshotSampleTime", "isSnapshotNewer", "resetSnapshotTimeline", "clearSceneVisuals",
  "applyPendingFollowSelection",
  "hasSceneBoundary", "bridgePlayerReadGap", "payloadHasLiveEntities", "lastStableMapName",
  "updateAdaptiveDelay", "updateFrameGap", "ingestSnapshot", "flushPendingPayload",
  "buildPlayerIndex", "samplePlayerState", "sampleBombState", "buildSampledPayload",
  "estimateServerNow", "sampleRenderPayload", "advanceRenderClock", "smoothMarkerState", "shouldHoldMissingMarker"])
  loadFunction(name, replay);
replay.resetSnapshotTimeline();
assert.equal(replay.advanceRenderClock(1000, 930), 930);
assert.equal(replay.advanceRenderClock(1016, 915), 930, "Jitter must not rewind interpolation");
assert.equal(replay.advanceRenderClock(1032, 999), 950, "Catch-up must not jump ahead");
replay.resetSnapshotTimeline();
assert.equal(replay.advanceRenderClock(1048, 100), 100, "New scene must reset the render clock");
replay.resetSnapshotTimeline();
let sequence = 0;
function replayFrame(time, players, scene = 1, sceneState = "active", mapName = "de_mirage") {
  now = time + 20;
  const frame = {m_seq: ++sequence, m_ts: time, m_session: "replay", m_scene: scene,
    m_scene_state: sceneState, m_source_state: "live", m_map: mapName, m_players: players};
  replayState.pendingPayload = frame;
  replay.flushPendingPayload();
  return frame;
}
function livePlayer(time, identity = 100, x = 100) {
  return {m_idx: 1, m_identity: identity, m_team: 3, m_health: 100, m_is_dead: false,
    m_ts: time, m_position: {x, y: -100, z: 0}, m_velocity: {x: 0, y: 0}};
}
replayFrame(1000, [livePlayer(1000)]);
const savedClock = replayState.serverClockOffsetMs;
replayFrame(1016, []);
assert.equal(replayState.snapshots.length, 2, "Empty active frame reset the interpolation timeline");
assert.equal(replayState.serverClockOffsetMs, savedClock);
assert.equal(replayState.payload.m_players.length, 1, "Brief read gap flickered roster");
assert.equal(replayState.payload.m_players[0].m_ts, 1000, "Read-gap bridge renewed source age");
for (let time = 1032; time <= 1256; time += 16) replayFrame(time, []);
assert.equal(replayState.payload.m_players.length, 0, "Read-gap bridge became an indefinite cache");
const dead = {...livePlayer(1260), m_is_dead: true, m_health: 0};
replayFrame(1260, [dead]);
assert.equal(replayState.payload.m_players[0].m_health, 0, "Death was delayed by old alive state");
assert.equal(replay.samplePlayerState(livePlayer(1240), dead, 0.1, 20, 0).m_health, 0);
const deadWithoutPosition = {...dead, m_position: null};
const deadSample = replay.samplePlayerState(livePlayer(1240), deadWithoutPosition, 0.1, 20, 0);
assert.equal(deadSample.m_health, 0, "Positionless death must update the roster immediately");
assert.equal(deadSample.m_position, null, "Missing death coordinates must not become the world origin");
assert.equal(replay.samplePlayerState(null, deadWithoutPosition, 1, 20, 0).m_name,
  deadWithoutPosition.m_name, "A dead player without previous samples must keep its card");
assert.equal(replay.samplePlayerState(deadWithoutPosition, deadWithoutPosition, 1, 20, 0).m_position,
  null, "Positionless dead cards must survive interpolation");
assert.equal(replay.samplePlayerState(null, {...deadWithoutPosition, m_is_dead: false}, 1, 20, 0),
  null, "Alive markers still require coordinates");
const replacement = livePlayer(1276, 200, 900);
replayFrame(1276, [replacement]);
assert.equal(replay.samplePlayerState(dead, replacement, 0.1, 16, 0).m_position.x, 900,
  "New pawn interpolated through previous pawn position");
assert.equal(replay.samplePlayerState(replacement, null, 1, 16, 0), null,
  "Removed player resurrected from the last interpolation pair");
const markerEntry = {state: {active: true, lastUpdateTime: now}};
replayState.markers.set("1", markerEntry);
replayState.lastKnownPositions.set(1, {x: 0.1, y: 0.2});
replayFrame(1300, [], 2, "active", "de_inferno");
assert.equal(replayState.payload.m_players.length, 0, "First-map roster leaked into second map");
assert.equal(markerEntry.state.active, false, "Old marker survived scene transition");
assert.equal(replayState.lastKnownPositions.size, 0, "Death-position cache survived scene transition");
assert.equal(replayState.snapshots.length, 1);
const secondScene = replayState.payload;
replayState.pendingPayload = {...secondScene, m_seq: ++sequence, m_ts: 1400, m_scene: 1};
replay.flushPendingPayload();
assert.equal(replayState.payload, secondScene, "Late first-map packet replaced second map");
replayFrame(1416, [livePlayer(1416)], 2, "active", "de_inferno");
replayFrame(1432, [], 3, "idle", "unknown");
assert.equal(replayState.payload.m_scene_state, "idle");
assert.equal(replayState.payload.m_world_grenades.length, 0);
assert.equal(replayState.payload.m_players.length, 0);
assert.equal(replayState.snapshots.length, 0, "Menu did not clear interpolation buffer");
replayFrame(1500, [livePlayer(1500)], 4);
assert.equal(replayState.payload.m_players.length, 1);
replayFrame(2001, [livePlayer(1500)], 4, "stale");
assert.equal(replayState.payload.m_scene_state, "stale");
assert.equal(replayState.payload.m_players.length, 0, "Expired producer exposed old data");
markerEntry.state.active = true;
assert.equal(replay.shouldHoldMissingMarker(markerEntry, replayState.payload, now), false);
replayFrame(2016, [livePlayer(2016)], 4);
assert.equal(replayState.payload.m_scene_state, "active");
assert.equal(replayState.payload.m_players.length, 1);
assert.equal(replayState.snapshots.length, 1, "Recovery reused stalled timeline");
for (let frame = 1; frame <= 2000; ++frame) {
  const time = 2016 + frame * 16;
  const gap = frame % 100 >= 30 && frame % 100 <= 34;
  replayFrame(time, gap ? [] : [livePlayer(time, 300, 100 + frame * 0.1)], 4);
  const sampledFrame = replay.sampleRenderPayload(now);
  assert.equal(sampledFrame.m_players.length, 1, `Flicker on replay frame ${frame}`);
  assert.ok(Number.isFinite(sampledFrame.m_players[0].m_position.x));
  assert.ok(replayState.snapshots.length <= 10);
}
const smoothingResults = [];
for (const hz of [60, 144, 240]) {
  now = 1000;
  const motion = {active: true, renderX: 0, renderY: 0, renderRotation: 0,
    renderOpacity: 1, lastUpdateTime: now};
  for (let frame = 0; frame < hz; ++frame) {
    now += 1000 / hz;
    replay.smoothMarkerState(motion, 10, 0, 0, 1, 10, false);
    motion.lastUpdateTime = now;
  }
  smoothingResults.push(motion.renderX);
}
assert.ok(Math.max(...smoothingResults) - Math.min(...smoothingResults) < 0.000001,
  "Marker smoothing depends on monitor refresh rate");
console.log("WebRadar passed: cards, 2000-frame read-gap replay, bounded retention, death/respawn, second map, stale producer, late packets and 60/144/240 Hz smoothing.");

const cameraState = {settings: {cameraMode: "north"}, followPlayer: "local", camera: null,
  cameraTarget: null, cameraTargetAt: 0, serverClockOffsetMs: 0};
const cameraUi = {mapImage: {style: {}}, mapShell: {classList: {toggle() {}}}, followStatus: {textContent: ""}};
const cameraContext = vm.createContext({S: cameraState, el: cameraUi, window: {matchMedia: () => ({matches: false})},
  tr: value => value, localStorage: {setItem() { throw new Error("storage disabled"); }}, STORAGE_KEY: "test"});
const defaultsStart = source.indexOf("const DEFAULT_SETTINGS =");
vm.runInContext(source.slice(defaultsStart, source.indexOf("\n};", defaultsStart) + 3), cameraContext);
for (const name of ["clamp", "shortestAngleDelta", "followPlayerKey", "stepRadarCamera", "updateRadarCamera",
  "projectRadarPoint", "projectRadarMarker", "getRadarPosition", "hasFiniteVec3", "estimateServerNow",
  "getSnapshotSampleTime", "normalizeDisplayText", "sanitizeSettings", "saveSettings"])
  loadFunction(name, cameraContext);
loadFunction("applyPendingFollowSelection", cameraContext);
cameraState.pendingFollowSelection = new URLSearchParams({sid: "live-session", scene: "2", follow: "slot:2:2:Test", mode: "heading"});
cameraContext.applyPendingFollowSelection({m_scene_state: "idle"});
assert.ok(cameraState.pendingFollowSelection);
cameraContext.applyPendingFollowSelection({m_scene_state: "active", m_session: "live-session", m_scene: 2});
assert.equal(cameraState.followPlayer, "slot:2:2:Test");
assert.equal(cameraState.settings.cameraMode, "heading");
assert.equal(cameraState.pendingFollowSelection, null);
cameraState.followPlayer = "local";
cameraState.settings.cameraMode = "north";
cameraState.pendingFollowSelection = new URLSearchParams({sid: "old-session", scene: "2", follow: "slot:2:2:Test", mode: "heading"});
cameraContext.applyPendingFollowSelection({m_scene_state: "active", m_session: "live-session", m_scene: 2});
assert.equal(cameraState.followPlayer, "local");
assert.equal(cameraState.settings.cameraMode, "north");
assert.equal(cameraContext.sanitizeSettings({}).cameraMode, "north");
assert.equal(cameraContext.sanitizeSettings({cameraMode: "invalid"}).cameraMode, "north");
assert.doesNotThrow(() => cameraContext.saveSettings());
assert.equal(cameraContext.shortestAngleDelta(721, -721), -2);
assert.equal(cameraContext.shortestAngleDelta(179, -179), 2);
const followed = {...livePlayer(1000), m_name: "Player A", m_is_local: true, m_eye_angle: 0,
  m_position: {x: 256, y: -768, z: 0}};
const frameForCamera = {m_map: "test", m_ts: 1000, m_players: [followed]};
function updateCamera(time, frame = frameForCamera) {
  cameraContext.updateRadarCamera(frame, map, 1024, 1024, time);
}
updateCamera(1000);
assert.equal(cameraState.camera.key, "north");
assert.equal(cameraContext.projectRadarPoint(100, 200, 1024, 1024).x, 100);
const unchangedMarker = {state: {renderX: 20, renderY: 30, renderRotation: 0}};
assert.equal(cameraContext.projectRadarMarker(unchangedMarker, 10, 1024, 1024), unchangedMarker);
cameraState.settings.cameraMode = "heading";
updateCamera(1000);
assert.equal(cameraState.camera.angle, -90);
let projected = cameraContext.projectRadarPoint(256, 768, 1024, 1024);
assert.ok(Math.abs(projected.x - 512) < 1e-9 && Math.abs(projected.y - 512) < 1e-9);
projected = cameraContext.projectRadarPoint(266, 768, 1024, 1024);
assert.ok(Math.abs(projected.x - 512) < 1e-9 && Math.abs(projected.y - 502) < 1e-9,
  "Player heading and map rotation disagree");
const markerAtPlayer = {state: {renderX: 251, renderY: 763, renderRotation: 90}};
projected = cameraContext.projectRadarMarker(markerAtPlayer, 10, 1024, 1024);
assert.equal(projected.state.renderRotation, 0);
assert.equal(projected.state.renderX, 507);
assert.equal(markerAtPlayer.state.renderX, 251, "Projection modified world-space smoothing state");
const bombAtPlayer = {state: {renderX: 246, renderY: 758}};
assert.equal(cameraContext.projectRadarMarker(bombAtPlayer, 20, 1024, 1024).state.renderX, 502);
assert.ok(Number.isFinite(cameraContext.projectRadarMarker(bombAtPlayer, 20, 1024, 1024).state.renderRotation));
const freshTarget = cameraState.cameraTarget;
updateCamera(1700);
assert.equal(cameraState.cameraTarget, freshTarget, "Frozen input renewed camera target");
assert.equal(cameraState.camera.key, "north", "Camera followed expired data indefinitely");
followed.m_ts = frameForCamera.m_ts = 1800;
updateCamera(1800);
followed.m_is_dead = true;
updateCamera(5000);
assert.notEqual(cameraState.camera.key, "north", "Death unexpectedly switched to another player");
followed.m_is_dead = false;
followed.m_identity = 200;
followed.m_position.x = 800;
followed.m_ts = frameForCamera.m_ts = 5100;
updateCamera(5100);
assert.equal(cameraState.camera.x, 800 / 1024, "Respawn interpolated from previous pawn");
cameraState.followPlayer = cameraContext.followPlayerKey({...followed, m_name: "Other player"});
cameraState.cameraTarget = null;
updateCamera(5100);
assert.equal(cameraState.camera.key, "north", "Slot reuse silently selected a different player");
assert.equal(cameraContext.followPlayerKey({m_steam_id: "76561198000000000", m_idx: 2}), "steam:76561198000000000");
const rates = [];
for (const hz of [60, 144, 240]) {
  let camera = {key: "same", x: 0, y: 0, angle: 179, time: 0};
  const target = {key: "same", x: 1, y: 0.3, angle: -179};
  for (let i = 1; i <= hz; ++i) camera = cameraContext.stepRadarCamera(camera, target, i * 1000 / hz);
  rates.push(camera);
  assert.ok(Math.abs(cameraContext.shortestAngleDelta(camera.angle, -179)) < 0.001);
}
assert.ok(Math.max(...rates.map(c => c.x)) - Math.min(...rates.map(c => c.x)) < 1e-12);
assert.equal(cameraContext.stepRadarCamera(rates[0], {key: "same", x: 0, y: 0, angle: 0}, 1001, true).x, 0);
replayState.followPlayer = "slot:1";
replayState.camera = replayState.cameraTarget = {key: "old scene"};
replay.clearSceneVisuals();
assert.equal(replayState.followPlayer, "local");
assert.equal(replayState.camera, null);
assert.equal(replayState.cameraTarget, null);
console.log("WebRadar camera passed: projection, heading, wraparound, death/respawn, selection, bounded expiry, scene reset, storage denial and frame-rate-independent smoothing.");

const transportState = {reconnectDelay: 400};
const timers = new Map();
let timerId = 0;
class TestWebSocket {
  close() { this.onclose?.(); }
  frame(frame) { this.onmessage({data: JSON.stringify(frame)}); }
}
class TestEventSource {
  addEventListener() {}
  close() { this.closed = true; }
}
const transportFrames = [];
const transport = vm.createContext({S: transportState, URL, WebSocket: TestWebSocket,
  EventSource: TestEventSource, window: {WebSocket: TestWebSocket, EventSource: TestEventSource,
    location: {href: "http://localhost/radar/", protocol: "http:"},
    setTimeout(fn) { timers.set(++timerId, fn); return timerId; },
    clearTimeout(id) { timers.delete(id); }},
  apiUrl: value => value, queuePayload(frame) { transportFrames.push(frame.seq); }});
for (const name of ["clamp", "stopPolling", "stopEventStream", "startEventStream",
  "scheduleWebSocketRetry", "connectWebSocket", "startPolling"]) loadFunction(name, transport);
function runTimer(id) {
  const fn = timers.get(id);
  assert.equal(typeof fn, "function");
  timers.delete(id);
  fn();
}
transport.connectWebSocket();
transportState.socket.frame({v: 2, p: [], seq: 1});
transportState.socket.close();
runTimer(transportState.pollingTimer);
const fallback = transportState.eventSource;
assert.ok(fallback && !fallback.closed);
runTimer(transportState.wsRetryTimer);
transportState.socket.close();
assert.ok(!fallback.closed, "Failed WebSocket retry must keep the fallback alive");
runTimer(transportState.wsRetryTimer);
transportState.socket.frame({});
assert.ok(!fallback.closed, "Invalid frame must not replace working SSE");
transportState.socket.frame({v: 2, p: [], seq: 2});
assert.ok(fallback.closed, "Confirmed recovery must retire the fallback");
assert.equal(transportState.currentTransport, "websocket");
assert.deepEqual(transportFrames, [1, 2]);
console.log("WebRadar transport passed: real arrival time, monotonic interpolation and return from SSE to WebSocket.");
