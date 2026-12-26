"use strict";

const TEAM_T = 2;
const TEAM_CT = 3;
const DOT_SIZE_BASELINE = 1.3;

const KNOWN_MODELS = new Set([
  "ctm_sas",
  "tm_phoenix"
]);

const KNOWN_ICONS = new Set([
  "ak47",
  "aug",
  "awp",
  "bizon",
  "c4",
  "cz75a",
  "deagle",
  "decoy",
  "defuser",
  "elite",
  "famas",
  "fiveseven",
  "flashbang",
  "g3sg1",
  "galilar",
  "gauge",
  "glock",
  "health",
  "hegrenade",
  "incgrenade",
  "kevlar",
  "kevlar_helmet",
  "knife",
  "knifegg",
  "knife_t",
  "bayonet",
  "knife_css",
  "knife_flip",
  "knife_gut",
  "knife_karambit",
  "knife_m9_bayonet",
  "knife_tactical",
  "knife_falchion",
  "knife_survival_bowie",
  "knife_butterfly",
  "knife_push",
  "knife_cord",
  "knife_canis",
  "knife_ursus",
  "knife_gypsy_jackknife",
  "knife_outdoor",
  "knife_stiletto",
  "knife_widowmaker",
  "knife_skeleton",
  "knife_kukri",
  "m249",
  "m4a1",
  "m4a1_silencer",
  "mac10",
  "mag7",
  "molotov",
  "mp5sd",
  "mp7",
  "mp9",
  "negev",
  "nova",
  "p2000",
  "p250",
  "p90",
  "revolver",
  "sawedoff",
  "scar20",
  "sg556",
  "smokegrenade",
  "ssg08",
  "taser",
  "tec9",
  "ump45",
  "usp_silencer",
  "xm1014"
]);

const GRENADE_ICONS = new Set([
  "flashbang", "hegrenade", "smokegrenade", "molotov", "decoy", "incgrenade"
]);
const ICON_ALIASES = Object.freeze({
  gauge: "sawedoff", healthshot: "health", flash: "flashbang", he: "hegrenade",
  smoke: "smokegrenade", incendiary: "incgrenade", incendiarygrenade: "incgrenade"
});

const DEFAULT_SETTINGS = {
  cameraMode: "north",
  softSnow: true,
  dotSize: 1.0,
  bombSize: 0.7,
  viewConeOpacity: 0.22,
  showAllNames: false,
  showEnemyNames: true,
  showViewCones: false,
  showSelf: true,
  showCt: true,
  showT: true,
  showAlive: true,
  showDead: true
};

const STORAGE_KEY = "kevq_webradar_clau_style_v4";
const SNAPSHOT_BUFFER_LIMIT = 10;
const UI_RENDER_INTERVAL_MS = 40;
const POLLING_FALLBACK_INTERVAL_MS = 67;
const HOSTNAME = window.location.hostname.toLowerCase();
const IS_PRIVATE_OR_LOCAL_HOST = /^(localhost|127\.|10\.|192\.168\.|169\.254\.|::1)/.test(HOSTNAME) ||
  /^172\.(1[6-9]|2\d|3[0-1])\./.test(HOSTNAME);
const IS_MOBILE_CLIENT =
  (window.matchMedia && window.matchMedia("(pointer: coarse)").matches) ||
  /Android|iPhone|iPad|iPod|Mobile/i.test(navigator.userAgent || "");
const RENDER_DELAY_MIN_MS = IS_MOBILE_CLIENT ? 72 : (IS_PRIVATE_OR_LOCAL_HOST ? 18 : 44);
const RENDER_DELAY_MAX_MS = IS_MOBILE_CLIENT ? 132 : (IS_PRIVATE_OR_LOCAL_HOST ? 58 : 106);
const INITIAL_RENDER_DELAY_MS = IS_MOBILE_CLIENT ? 90 : (IS_PRIVATE_OR_LOCAL_HOST ? 24 : 64);
const OVERLAY_DPR_LIMIT = IS_MOBILE_CLIENT ? 2 : 2.5;
const MARKER_VISUAL_HOLD_MS = IS_MOBILE_CLIENT ? 1450 : (IS_PRIVATE_OR_LOCAL_HOST ? 900 : 1200);
const MARKER_VISUAL_HOLD_OPACITY = 0.34;
const SUPPORTED_LANGUAGE_CODES = new Set(["en", "zh-CN"]);
const LANGUAGE_CATALOGS = new Map([["en", Object.freeze({})]]);
const LANGUAGE_LOADS = new Map();

const S = {
  payload: null,
  renderPayload: null,
  pendingPayload: null,
  pendingPayloadAt: 0,
  lastPayloadAt: 0,
  lastEntityPayloadAt: 0,
  currentMap: "",
  currentTransport: "idle",
  mapDataCache: new Map(),
  mapsIndex: null,
  markers: new Map(),
  rotations: new Map(),
  snapshots: [],
  rosterCards: {
    t: new Map(),
    ct: new Map()
  },
  lastKnownPositions: new Map(),
  lastKnownBombPosition: null,
  lastKnownBombPositionAt: 0,
  lastKnownBombMode: "",
  lastKnownBombMap: "",
  bombTimerSuppressUntil: 0,
  bombUi: {
    active: false,
    defusing: false,
    bombLeft: 0,
    bombTotal: 40,
    defuseLeft: 0,
    defuseTotal: 10,
    lastUpdateAt: 0
  },
  bombMarker: null,
  settings: loadSettings(),
  followPlayer: "local",
  camera: null,
  cameraTarget: null,
  cameraTargetAt: 0,
  followRosterSignature: "",
  reconnectDelay: 400,
  wsRetryTimer: 0,
  pollGeneration: 0,
  pollAbort: null,
  rttSamples: [],
  rttMedianMs: 0,
  arrivalJitterMs: 0,
  renderDelayMs: INITIAL_RENDER_DELAY_MS,
  serverClockOffsetMs: NaN,
  minClockOffsetMs: Number.POSITIVE_INFINITY,
  lastFrameAt: 0,
  frameGapMs: 8,
  rosterSignatures: {
    t: "",
    ct: ""
  },
  socket: null,
  eventSource: null,
  pollingTimer: 0,
  uiRenderTimer: 0,
  renderHandle: 0,
  animationHandle: 0,
  animationClock: 0,
  statusPrimed: false,
  overlayContext: null,
  layoutDirty: true,
  cachedOverlay: null,
  grenadeCaptions: [],
  cachedFontStr: "",
  labelMeasureCache: new Map(),
  language: "en",
  pendingLanguage: ""
};

const $ = id => document.getElementById(id);
const VIEW_PARAMS = new URLSearchParams(window.location.search);
const IS_ONLY_RADAR = VIEW_PARAMS.get("view") === "radar";
if (IS_ONLY_RADAR && window.location.hash.length <= 2048)
  S.pendingFollowSelection = new URLSearchParams(window.location.hash.slice(1));
const C4_ICON = new Image();
C4_ICON.decoding = "async";
C4_ICON.src = "./assets/icons/c4.svg";
C4_ICON.addEventListener("load", () => drawOverlayCanvas());

if (IS_ONLY_RADAR) {
  document.body.classList.add("only-radar");
}

function apiUrl(path, params = {}) {
  const url = new URL(path, window.location.href);
  for (const [key, value] of Object.entries(params)) {
    url.searchParams.set(key, String(value));
  }
  return url.pathname + url.search;
}

function normalizeLanguageCode(value) {
  return SUPPORTED_LANGUAGE_CODES.has(value) ? value : "en";
}

function tr(key) {
  const source = String(key || "");
  const catalog = LANGUAGE_CATALOGS.get(S.language);
  return catalog && typeof catalog[source] === "string" ? catalog[source] : source;
}

function loadLanguageCatalog(languageCode) {
  const code = normalizeLanguageCode(languageCode);
  if (LANGUAGE_CATALOGS.has(code)) {
    return Promise.resolve(LANGUAGE_CATALOGS.get(code));
  }
  if (LANGUAGE_LOADS.has(code)) {
    return LANGUAGE_LOADS.get(code);
  }

  const pending = fetch(apiUrl("./locales/" + encodeURIComponent(code.toLowerCase()) + ".json"), {
    cache: "no-store"
  }).then(response => {
    if (!response.ok) throw new Error("locale catalog unavailable");
    return response.json();
  }).then(catalog => {
    const translations = catalog && typeof catalog.translations === "object"
      ? Object.freeze({ ...catalog.translations })
      : Object.freeze({});
    LANGUAGE_CATALOGS.set(code, translations);
    LANGUAGE_LOADS.delete(code);
    return translations;
  }).catch(error => {
    LANGUAGE_LOADS.delete(code);
    throw error;
  });

  LANGUAGE_LOADS.set(code, pending);
  return pending;
}

function applyStaticTranslations() {
  document.documentElement.lang = S.language;
  for (const node of document.querySelectorAll("[data-i18n]")) {
    node.textContent = tr(node.dataset.i18n);
  }
  for (const node of document.querySelectorAll("[data-i18n-aria-label]")) {
    node.setAttribute("aria-label", tr(node.dataset.i18nAriaLabel));
  }
  for (const node of document.querySelectorAll("[data-i18n-alt]")) {
    node.setAttribute("alt", tr(node.dataset.i18nAlt));
  }
}

function applyLanguage(languageCode) {
  const code = normalizeLanguageCode(languageCode);
  if (!LANGUAGE_CATALOGS.has(code)) return;

  S.language = code;
  S.pendingLanguage = "";
  S.rosterSignatures.t = "";
  S.rosterSignatures.ct = "";
  applyStaticTranslations();
  document.dispatchEvent(new Event("viewer-language-changed"));
  render();
}

function requestLanguage(languageCode) {
  const code = normalizeLanguageCode(languageCode);
  if (code === S.language && LANGUAGE_CATALOGS.has(code)) {
    S.pendingLanguage = "";
    return;
  }
  if (code === S.pendingLanguage) return;

  S.pendingLanguage = code;
  loadLanguageCatalog(code)
    .then(() => {
      if (S.pendingLanguage === code) applyLanguage(code);
    })
    .catch(() => {
      if (S.pendingLanguage === code) S.pendingLanguage = "";
    });
}

const el = {
  filterSelf: $("filter-self"),
  filterCt: $("filter-ct"),
  filterT: $("filter-t"),
  filterAlive: $("filter-alive"),
  filterDead: $("filter-dead"),
  settingsToggle: $("settings-toggle"),
  softSnow: $("setting-snow"),
  settingsPopover: $("settings-popover"),
  onlyRadarLaunch: $("only-radar-launch"),
  dotSize: $("setting-dot-size"),
  dotSizeValue: $("setting-dot-size-value"),
  bombSize: $("setting-bomb-size"),
  bombSizeValue: $("setting-bomb-size-value"),
  viewConeOpacity: $("setting-view-cone-opacity"),
  viewConeOpacityValue: $("setting-view-cone-opacity-value"),
  allyNames: $("setting-ally-names"),
  enemyNames: $("setting-enemy-names"),
  viewCones: $("setting-view-cones"),
  cameraMode: $("setting-camera-mode"),
  followPlayer: $("setting-follow-player"),
  followStatus: $("follow-status"),
  terroristList: $("terrorist-list"),
  counterTerroristList: $("counter-terrorist-list"),
  terroristCount: $("terrorist-count"),
  counterTerroristCount: $("counter-terrorist-count"),
  mapShell: $("map-shell"),
  mapBackground: $("map-background"),
  mapImage: $("map-image"),
  radarOverlay: $("radar-overlay"),
  radarStage: $("radar-stage"),
  radarMessage: $("radar-message"),
  bombStatus: $("bomb-status"),
  bombTimeLeft: $("bomb-time-left"),
  bombTimeProgress: $("bomb-time-progress"),
  defuseTimerRow: $("defuse-timer-row"),
  defuseTimeLeft: $("defuse-time-left"),
  defuseTimeProgress: $("defuse-time-progress")
};

function loadSettings() {
  try {
    const raw = localStorage.getItem(STORAGE_KEY);
    if (raw) {
      return sanitizeSettings(JSON.parse(raw));
    }

    const legacyRawV3 = localStorage.getItem("kevq_webradar_clau_style_v3");
    if (legacyRawV3) {
      const legacySettings = JSON.parse(legacyRawV3);
      return sanitizeSettings({
        ...legacySettings,
        dotSize: Number(legacySettings?.dotSize ?? DEFAULT_SETTINGS.dotSize) / DOT_SIZE_BASELINE
      });
    }

    const legacyRawV2 = localStorage.getItem("kevq_webradar_clau_style_v2");
    if (legacyRawV2) {
      const legacySettings = JSON.parse(legacyRawV2);
      return sanitizeSettings({
        ...legacySettings,
        dotSize: Number(legacySettings?.dotSize ?? DEFAULT_SETTINGS.dotSize) / DOT_SIZE_BASELINE
      });
    }

    return { ...DEFAULT_SETTINGS };
  } catch {
    return { ...DEFAULT_SETTINGS };
  }
}

function saveSettings() {
  S.settings = sanitizeSettings(S.settings);
  try { localStorage.setItem(STORAGE_KEY, JSON.stringify(S.settings)); } catch {}
}

function clamp(value, min, max) {
  return Math.max(min, Math.min(max, value));
}

function sanitizeSettings(settings) {
  const source = settings && typeof settings === "object" ? settings : {};
  return {
    cameraMode: ["north", "follow", "heading"].includes(source.cameraMode) ? source.cameraMode : "north",
    softSnow: source.softSnow !== false,
    dotSize: clamp(Number(source.dotSize ?? DEFAULT_SETTINGS.dotSize), 0.25, 2),
    bombSize: clamp(Number(source.bombSize ?? DEFAULT_SETTINGS.bombSize), 0.15, 2),
    viewConeOpacity: clamp(Number(source.viewConeOpacity ?? DEFAULT_SETTINGS.viewConeOpacity), 0.05, 0.65),
    showAllNames: !!source.showAllNames,
    showEnemyNames: source.showEnemyNames !== false,
    showViewCones: !!source.showViewCones,
    showSelf: source.showSelf !== false,
    showCt: source.showCt !== false,
    showT: source.showT !== false,
    showAlive: source.showAlive !== false,
    showDead: source.showDead !== false
  };
}

function shortestAngleDelta(from, to) {
  return (((to - from + 180) % 360 + 360) % 360) - 180;
}

function followPlayerKey(player) {
  const steam = String(player?.m_steam_id || "");
  if (/^[1-9]\d{9,19}$/.test(steam)) return "steam:" + steam;
  return "slot:" + Number(player?.m_idx) + ":" + Number(player?.m_team) + ":" + String(player?.m_name || "");
}

function applyPendingFollowSelection(payload) {
  const pending = S.pendingFollowSelection;
  if (!pending || payload.m_scene_state !== "active") return;
  S.pendingFollowSelection = null;
  if (!payload.m_session || pending.get("sid") !== payload.m_session ||
      !Number.isSafeInteger(payload.m_scene) || pending.get("scene") !== String(payload.m_scene)) return;
  const player = pending.get("follow");
  if (player && player.length <= 512) S.followPlayer = player;
  const mode = pending.get("mode");
  if (["north", "follow", "heading"].includes(mode)) S.settings.cameraMode = mode;
}

function syncFollowPlayers(players) {
  const options = players.filter(p => p.m_team === TEAM_T || p.m_team === TEAM_CT)
    .map(p => ({ key: followPlayerKey(p), label: (p.m_team === TEAM_CT ? "CT · " : "T · ") +
      (normalizeDisplayText(p.m_name) || tr("Unknown")) }));
  const signature = JSON.stringify([S.language, S.followPlayer, options]);
  if (signature !== S.followRosterSignature) {
    S.followRosterSignature = signature;
    const items = [new Option(tr("Local player"), "local")];
    for (const item of options) items.push(new Option(item.label, item.key));
    if (S.followPlayer !== "local" && !options.some(item => item.key === S.followPlayer))
      items.push(new Option(tr("Selected player unavailable"), S.followPlayer));
    el.followPlayer.replaceChildren(...items);
    el.followPlayer.value = S.followPlayer;
  }
  const disabled = S.settings.cameraMode === "north";
  if (el.followPlayer.disabled !== disabled) el.followPlayer.disabled = disabled;
}

function stepRadarCamera(previous, target, now, immediate = false) {
  if (!previous || immediate || previous.key !== target.key || now < previous.time || now - previous.time > 500)
    return { ...target, angle: shortestAngleDelta(0, target.angle), time: now };
  const dt = Math.max(0, now - previous.time);
  const blend = -Math.expm1(-dt / 80);
  return { key: target.key, x: previous.x + (target.x - previous.x) * blend,
    y: previous.y + (target.y - previous.y) * blend,
    angle: shortestAngleDelta(0, previous.angle + shortestAngleDelta(previous.angle, target.angle) * blend), time: now };
}

function updateRadarCamera(payload, mapData, width, height, now) {
  const mode = S.settings.cameraMode;
  const player = (payload?.m_players || []).find(p => S.followPlayer === "local"
    ? p.m_is_local : followPlayerKey(p) === S.followPlayer);
  const position = getRadarPosition(mapData, player?.m_position);
  const currentTime = estimateServerNow(now) ?? getSnapshotSampleTime(payload);
  const playerTime = Number(player?.m_ts);
  const fresh = Number.isFinite(playerTime) && playerTime > 0 && Number.isFinite(currentTime) &&
    currentTime >= playerTime - 100 && currentTime - playerTime <= 500;
  const inBounds = !position.invalid && position.x >= -0.05 && position.x <= 1.05 &&
    position.y >= -0.05 && position.y <= 1.05;
  let target = { key: "north", x: 0.5, y: 0.5, angle: 0 };
  let status = "";
  if (mode !== "north") {
    if (player && !player.m_is_dead && inBounds && fresh &&
        (mode !== "heading" || Number.isFinite(player.m_eye_angle))) {
      target = { key: payload.m_map + ":" + followPlayerKey(player) + ":" + player.m_identity,
        x: clamp(position.x, 0, 1), y: clamp(position.y, 0, 1),
        angle: mode === "heading" ? Number(player.m_eye_angle) - 90 : 0 };
      S.cameraTarget = target;
      S.cameraTargetAt = now;
      status = normalizeDisplayText(player.m_name);
    } else {
      status = tr(player?.m_is_dead ? "Player dead — waiting for respawn" : "Selected player unavailable");
      if (S.cameraTarget && (player?.m_is_dead || now - S.cameraTargetAt <= 500)) target = S.cameraTarget;
    }
  } else {
    S.cameraTarget = null;
  }
  S.camera = stepRadarCamera(S.camera, target, now,
    !!window.matchMedia?.("(prefers-reduced-motion: reduce)").matches);
  const c = S.camera;
  el.mapImage.style.transform = `translate(${width / 2}px,${height / 2}px) rotate(${c.angle}deg) translate(${-c.x * width}px,${-c.y * height}px)`;
  el.mapShell.classList.toggle("is-following", c.key !== "north");
  if (el.followStatus.textContent !== status) el.followStatus.textContent = status;
}

function projectRadarPoint(x, y, width, height) {
  const camera = S.camera;
  if (!camera) return { x, y };
  const radians = camera.angle * Math.PI / 180;
  const dx = x - camera.x * width, dy = y - camera.y * height;
  return { x: width / 2 + dx * Math.cos(radians) - dy * Math.sin(radians),
    y: height / 2 + dx * Math.sin(radians) + dy * Math.cos(radians) };
}

function projectRadarMarker(entry, size, width, height) {
  if (!S.camera || S.camera.key === "north") return entry;
  const point = projectRadarPoint(entry.state.renderX + size * 0.5,
    entry.state.renderY + size * 0.5, width, height);
  return { ...entry, state: { ...entry.state, renderX: point.x - size * 0.5,
    renderY: point.y - size * 0.5, renderRotation: (entry.state.renderRotation || 0) + S.camera.angle } };
}

function settleValue(current, target, blend, epsilon) {
  const next = current + (target - current) * blend;
  return Math.abs(target - next) <= epsilon ? target : next;
}

function settleAngle(current, target, blend, epsilon) {
  const next = current + shortestAngleDelta(current, target) * blend;
  return Math.abs(shortestAngleDelta(next, target)) <= epsilon ? target : next;
}

function setPageBackground(imagePath) {
  document.documentElement.style.setProperty(
    "--page-radar-background",
    imagePath ? "url('" + imagePath + "')" : "none"
  );
}

function normalizeMapLabel(mapName) {
  const value = String(mapName || "unknown");
  return value === "unknown" ? tr("Unknown") : value;
}

function pushRttSample(ms) {
  if (!Number.isFinite(ms)) return;
  if (!S.rttSamples.length && ms > 250) return;
  S.rttSamples.push(ms);
  if (S.rttSamples.length > 10) {
    S.rttSamples.shift();
  }
  const sorted = [...S.rttSamples].sort((a, b) => a - b);
  const middle = Math.floor(sorted.length / 2);
  const median = sorted.length % 2
    ? sorted[middle]
    : (sorted[middle - 1] + sorted[middle]) / 2;
  S.rttMedianMs = median;
  updateAdaptiveDelay();
}

async function pingLoop() {
  const controller = new AbortController();
  const timeout = window.setTimeout(() => controller.abort(), 2500);
  try {
    const started = performance.now();
    const response = await fetch(apiUrl("./api/ping", { t: Date.now() }), {
      cache: "no-store", priority: "low", signal: controller.signal
    });
    if (response.ok) pushRttSample(performance.now() - started);
  } catch {
  } finally {
    window.clearTimeout(timeout);
  }
  const now = performance.now();
  const staleFor = S.lastPayloadAt > 0 ? now - S.lastPayloadAt : 0;
  const expectsSnapshots = S.payload && S.payload.m_scene_state !== "idle" &&
    S.payload.m_scene_state !== "stale" &&
    (!S.payload.m_source_state || S.payload.m_source_state === "live");
  const stale = !document.hidden && expectsSnapshots && staleFor > 1500;
  if (stale &&
      (S.socket || S.eventSource) && !S.pollingTimer) {
    if (S.socket) {
      try {
        S.socket.onopen = null;
        S.socket.onmessage = null;
        S.socket.onerror = null;
        S.socket.onclose = null;
        S.socket.close();
      } catch {
      }
      S.socket = null;
    }
    connectWebSocket();
  }
  setTimeout(pingLoop, 1500);
}

function syncSettingsUi() {
  el.cameraMode.value = S.settings.cameraMode;
  el.followPlayer.disabled = S.settings.cameraMode === "north";
  el.dotSize.value = String(S.settings.dotSize);
  el.dotSizeValue.textContent = S.settings.dotSize.toFixed(1) + "x";
  el.bombSize.value = String(S.settings.bombSize);
  el.bombSizeValue.textContent = S.settings.bombSize.toFixed(1) + "x";
  el.viewConeOpacity.value = String(S.settings.viewConeOpacity);
  el.viewConeOpacityValue.textContent = Math.round(S.settings.viewConeOpacity * 100) + "%";
  el.allyNames.checked = !!S.settings.showAllNames;
  el.enemyNames.checked = !!S.settings.showEnemyNames;
  el.viewCones.checked = !!S.settings.showViewCones;
  el.filterSelf.checked = !!S.settings.showSelf;
  el.filterCt.checked = !!S.settings.showCt;
  el.filterT.checked = !!S.settings.showT;
  el.filterAlive.checked = !!S.settings.showAlive;
  el.filterDead.checked = !!S.settings.showDead;
}

function bindSnowfall() {
  if (IS_ONLY_RADAR) return;
  const layer = $("snowfall");
  const reduced = window.matchMedia("(prefers-reduced-motion: reduce)");
  const compact = window.matchMedia("(max-width: 720px)");
  const refresh = () => {
    const count = !S.settings.softSnow || reduced.matches ? 0 : compact.matches ? 32 : 88;
    if (layer.childElementCount === count) return;
    const particles = document.createDocumentFragment();
    for (let i = 0; i < count; ++i) {
      const flake = document.createElement("i");
      const depth = Math.random();
      const period = 24 + (1 - depth) * 30;
      const crystal = i % 8 === 0;
      if (crystal) flake.className = "snow-crystal";
      flake.style.left = (i + Math.random()) * 100 / count + "%";
      flake.style.width = (crystal ? 9 + depth * 9 : 1.5 + depth * 2.5) + "px";
      flake.style.setProperty("--drift", (Math.random() - 0.5) * 84 + "px");
      flake.style.setProperty("--light", 0.22 + depth * 0.42);
      flake.style.animationDuration = period + "s";
      flake.style.animationDelay = -Math.random() * period + "s";
      particles.append(flake);
    }
    layer.replaceChildren(particles);
  };
  el.softSnow.checked = S.settings.softSnow;
  el.softSnow.addEventListener("change", () => {
    S.settings.softSnow = el.softSnow.checked;
    saveSettings();
    refresh();
  });
  reduced.addEventListener("change", refresh);
  compact.addEventListener("change", refresh);
  const pause = () => layer.classList.toggle("paused", document.hidden);
  document.addEventListener("visibilitychange", pause);
  pause();
  refresh();
}

function setViewerSettingsOpen(open) {
  el.settingsPopover.classList.toggle("hidden", !open);
  el.settingsToggle.setAttribute("aria-expanded", String(open));
}

function bindUi() {
  syncSettingsUi();
  bindSnowfall();

  el.cameraMode.addEventListener("change", () => {
    S.settings.cameraMode = el.cameraMode.value;
    S.cameraTarget = null;
    saveSettings();
    render();
  });
  el.followPlayer.addEventListener("change", () => {
    S.followPlayer = el.followPlayer.value;
    S.cameraTarget = null;
    render();
  });

  el.settingsToggle.addEventListener("click", () => {
    setViewerSettingsOpen(el.settingsPopover.classList.contains("hidden"));
  });

  document.addEventListener("keydown", event => {
    if (event.key !== "Escape" || el.settingsPopover.classList.contains("hidden")) return;
    setViewerSettingsOpen(false);
    el.settingsToggle.focus();
  });

  document.addEventListener("click", event => {
    if (el.settingsPopover.classList.contains("hidden")) return;
    if (el.settingsPopover.contains(event.target) || el.settingsToggle.contains(event.target)) return;
    setViewerSettingsOpen(false);
  });

  if (el.onlyRadarLaunch) {
    el.onlyRadarLaunch.addEventListener("click", () => {
      const url = new URL(window.location.href);
      url.searchParams.set("view", "radar");
      url.hash = new URLSearchParams({follow: S.followPlayer, mode: S.settings.cameraMode,
        sid: S.payload?.m_session || "", scene: String(S.payload?.m_scene ?? "")}).toString();
      const popupSize = Math.max(760, Math.min(1100, window.screen.availWidth - 96, window.screen.availHeight - 96));
      const left = Math.max(0, Math.round((window.screen.availWidth - popupSize) * 0.5));
      const top = Math.max(0, Math.round((window.screen.availHeight - popupSize) * 0.5));
      const features = [
        "popup=yes",
        "resizable=yes",
        "scrollbars=no",
        "toolbar=no",
        "menubar=no",
        "location=no",
        "status=no",
        "width=" + popupSize,
        "height=" + popupSize,
        "left=" + left,
        "top=" + top
      ].join(",");
      window.open(url.toString(), "kevq_only_radar", features);
    });
  }

  const bindRange = (input, key, output, formatter) => {
    input.addEventListener("input", event => {
      S.settings[key] = Number(event.target.value);
      output.textContent = formatter ? formatter(S.settings[key]) : (S.settings[key].toFixed(1) + "x");
      saveSettings();
      render();
    });
  };

  const bindToggle = (input, key) => {
    input.addEventListener("change", event => {
      S.settings[key] = !!event.target.checked;
      saveSettings();
      render();
    });
  };

  bindRange(el.dotSize, "dotSize", el.dotSizeValue);
  bindRange(el.bombSize, "bombSize", el.bombSizeValue);
  bindRange(el.viewConeOpacity, "viewConeOpacity", el.viewConeOpacityValue, value => Math.round(value * 100) + "%");
  bindToggle(el.allyNames, "showAllNames");
  bindToggle(el.enemyNames, "showEnemyNames");
  bindToggle(el.viewCones, "showViewCones");
  bindToggle(el.filterSelf, "showSelf");
  bindToggle(el.filterCt, "showCt");
  bindToggle(el.filterT, "showT");
  bindToggle(el.filterAlive, "showAlive");
  bindToggle(el.filterDead, "showDead");

  el.mapImage.addEventListener("load", () => {
    S.layoutDirty = true;
    refreshOverlayMetrics();
    render();
  });

  const resize = () => {
    S.layoutDirty = true;
    if (!S.mapDataCache.has(S.payload?.m_map)) refreshOverlayMetrics();
  };
  if (window.ResizeObserver) new ResizeObserver(resize).observe(el.radarStage);
  else window.addEventListener("resize", resize);
}

function teamColor(team) {
  return Number(team) === TEAM_CT ? "#84c8ed" : "#df7d29";
}

function getPlayerColor(player, localTeam) {
  if (player.m_is_local) return "#ffffff";
  return Number(player.m_team) === Number(localTeam) ? "#84c8ed" : "#ff2f2f";
}

function getRosterAccent(player) {
  if (Number(player.m_team) === TEAM_CT) return "#84c8ed";
  if (Number(player.m_team) === TEAM_T) return "#df7d29";
  return "#b1d0e7";
}

function shouldShowOnRadar(player, localTeam) {
  const isLocal = !!player.m_is_local;
  const dead = !!player.m_is_dead;
  const team = Number(player.m_team || 0);

  if (isLocal && !S.settings.showSelf) return false;
  if (team === TEAM_CT && !S.settings.showCt) return false;
  if (team === TEAM_T && !S.settings.showT) return false;
  if (!dead && !S.settings.showAlive) return false;
  if (dead && !S.settings.showDead) return false;
  return true;
}

function shouldShowName(player, localTeam) {
  if (player.m_is_local) return false;
  if (Number(player.m_team) === Number(localTeam)) return !!S.settings.showAllNames;
  return !!S.settings.showEnemyNames;
}

function getMarkerSize(overlayWidth) {
  const effectiveDotScale = S.settings.dotSize * DOT_SIZE_BASELINE;
  return clamp(overlayWidth * 0.027 * effectiveDotScale, 6, overlayWidth * 0.054 * DOT_SIZE_BASELINE);
}

function getBombMarkerSize(overlayWidth, isDropped) {
  if (!isDropped) {
    return clamp(overlayWidth * 0.028, 13, overlayWidth * 0.05);
  }

  const base = overlayWidth * 0.02 * S.settings.bombSize;
  return clamp(base, 11, overlayWidth * 0.043);
}

function getRadarPosition(mapData, entityCoords) {
  if (!entityCoords || !Number.isFinite(entityCoords.x) || !Number.isFinite(entityCoords.y)) {
    return { x: 0, y: 0, invalid: true };
  }
  if (!mapData || !Number.isFinite(mapData.x) || !Number.isFinite(mapData.y) || !Number.isFinite(mapData.scale) || mapData.scale <= 0) {
    return { x: 0, y: 0, invalid: true };
  }

  return {
    x: (entityCoords.x - mapData.x) / mapData.scale / 1024,
    y: (((entityCoords.y - mapData.y) / mapData.scale) * -1.0) / 1024,
    invalid: false
  };
}

async function ensureMapsIndex() {
  if (S.mapsIndex) return S.mapsIndex;
  try {
    const response = await fetch("./maps.json", { cache: "force-cache" });
    if (!response.ok) return null;
    const json = await response.json();
    const index = new Map();
    const maps = Array.isArray(json.maps) ? json.maps : [];
    for (const map of maps) {
      index.set(String(map.name || ""), map);
    }
    S.mapsIndex = index;
    return index;
  } catch {
    return null;
  }
}

async function ensureMapData(mapName) {
  if (!mapName || mapName === "unknown") return null;
  if (S.mapDataCache.has(mapName)) return S.mapDataCache.get(mapName);

  try {
    const response = await fetch("./data/" + mapName + "/data.json", { cache: "force-cache" });
    if (response.ok) {
      const data = await response.json();
      if (S.mapDataCache.has(mapName)) return S.mapDataCache.get(mapName);
      const normalized = {
        x: Number(data.x),
        y: Number(data.y),
        scale: Number(data.scale),
        name: mapName
      };
      if (![normalized.x, normalized.y, normalized.scale].every(Number.isFinite) || normalized.scale <= 0) return null;
      S.mapDataCache.set(mapName, normalized);
      return normalized;
    }
  } catch {
  }

  const mapsIndex = await ensureMapsIndex();
  if (S.mapDataCache.has(mapName)) return S.mapDataCache.get(mapName);
  const map = mapsIndex && mapsIndex.get(mapName);
  if (!map || map.dynamic) return null;

  const normalized = {
    x: Number(map.origin?.x),
    y: Number(map.origin?.y),
    scale: Number(map.scale),
    name: mapName
  };
  S.mapDataCache.set(mapName, normalized);
  return normalized;
}

function clearMapAssets(mapName = "unknown") {
  const mapLabel = normalizeMapLabel(mapName);
  S.currentMap = "";
  S.lastKnownBombPosition = null;
  S.lastKnownBombPositionAt = 0;
  S.lastKnownBombMode = "";
  S.lastKnownBombMap = mapLabel;
  if (S.bombMarker) {
    S.bombMarker.state.active = false;
  }
  el.mapShell.classList.add("is-map-unknown");
  el.mapImage.removeAttribute("src");
  el.mapImage.alt = "";
  el.mapBackground.removeAttribute("src");
  el.mapBackground.alt = "";
  S.cachedOverlay = null;
  S.grenadeCaptions.length = 0;
  clearOverlay();
}

function updateMapAssets(mapName) {
  if (!mapName || mapName === "unknown") {
    const now = performance.now();
    const canHoldCurrentMap =
      S.currentMap &&
      S.currentMap !== "unknown" &&
      S.lastEntityPayloadAt > 0 &&
      Number.isFinite(now) &&
      (now - S.lastEntityPayloadAt) <= 5000;
    if (canHoldCurrentMap) return;
    clearMapAssets("unknown");
    return;
  }
  const imageMap = mapName === "aim_botz" || mapName.startsWith("dynamic_") ? "aim_custom" : mapName;
  const radarPath = "./data/" + imageMap + "/radar.webp";

  if (S.currentMap !== mapName) {
    S.currentMap = mapName;
    el.mapShell.classList.remove("is-map-unknown");
    S.lastKnownBombPosition = null;
    S.lastKnownBombPositionAt = 0;
    S.lastKnownBombMode = "";
    S.lastKnownBombMap = mapName;
    if (S.bombMarker) {
      S.bombMarker.state.active = false;
    }
    if (!el.mapImage.src.endsWith("/data/" + imageMap + "/radar.webp")) {
      el.mapImage.src = radarPath;
    }
    el.mapBackground.removeAttribute("src");
    el.mapBackground.alt = "";
    el.mapImage.alt = mapName + " radar";
  }
}

function updateFrameGap(snapshot) {
  const now = getSnapshotSampleTime(snapshot);
  if (!Number.isFinite(now) || now <= 0) return;
  if (S.lastFrameAt > 0) {
    const diff = clamp(now - S.lastFrameAt, 4, 42);
    S.frameGapMs = clamp(Math.round(S.frameGapMs * 0.35 + diff * 0.65), 4, 36);
  }
  S.lastFrameAt = now;
  updateAdaptiveDelay();
}

function getSnapshotSampleTime(snapshot) {
  return Number(snapshot?.m_capture_time ?? snapshot?.m_server_time ?? snapshot?.m_ts ?? 0);
}

function updateAdaptiveDelay() {
  const halfRtt = Number.isFinite(S.rttMedianMs) ? (S.rttMedianMs * 0.5) : 0;
  const gap = Number.isFinite(S.frameGapMs) ? S.frameGapMs : 8;
  const jitter = Number.isFinite(S.arrivalJitterMs) ? S.arrivalJitterMs : 0;
  const networkFloor = IS_PRIVATE_OR_LOCAL_HOST && !IS_MOBILE_CLIENT ? 0 : RENDER_DELAY_MIN_MS;
  const target = Math.max(networkFloor, gap * 2.2, halfRtt + 10 + jitter * 1.55);
  if (!Number.isFinite(S.renderDelayMs) || S.renderDelayMs <= 0) {
    S.renderDelayMs = clamp(target, RENDER_DELAY_MIN_MS, RENDER_DELAY_MAX_MS);
    return;
  }
  S.renderDelayMs = clamp(S.renderDelayMs * 0.82 + target * 0.18, RENDER_DELAY_MIN_MS, RENDER_DELAY_MAX_MS);
}

const PLAYER_FLAGS_V2 = {
  dead: 1 << 0,
  scoped: 1 << 1,
  flashed: 1 << 2,
  defusing: 1 << 3,
  hasDefuser: 1 << 4,
  hasBomb: 1 << 5,
  local: 1 << 6
};

const BOMB_FLAGS_V2 = {
  planted: 1 << 0,
  dropped: 1 << 1,
  ticking: 1 << 2,
  defusing: 1 << 3,
  defused: 1 << 4
};

const WEAPON_ID_TO_ICON = {
  1: "deagle",
  2: "elite",
  3: "fiveseven",
  4: "glock",
  7: "ak47",
  8: "aug",
  9: "awp",
  10: "famas",
  11: "g3sg1",
  13: "galilar",
  14: "m249",
  16: "m4a1",
  17: "mac10",
  19: "p90",
  23: "mp5sd",
  24: "ump45",
  25: "xm1014",
  26: "bizon",
  27: "mag7",
  28: "negev",
  29: "sawedoff",
  30: "tec9",
  31: "taser",
  32: "p2000",
  33: "mp7",
  34: "mp9",
  35: "nova",
  36: "p250",
  38: "scar20",
  39: "sg556",
  40: "ssg08",
  41: "knifegg",
  42: "knife",
  43: "flashbang",
  44: "hegrenade",
  45: "smokegrenade",
  46: "molotov",
  47: "decoy",
  48: "incgrenade",
  49: "c4",
  57: "health",
  59: "knife_t",
  60: "m4a1_silencer",
  61: "usp_silencer",
  63: "cz75a",
  64: "revolver",
  500: "bayonet",
  503: "knife_css",
  505: "knife_flip",
  506: "knife_gut",
  507: "knife_karambit",
  508: "knife_m9_bayonet",
  509: "knife_tactical",
  512: "knife_falchion",
  514: "knife_survival_bowie",
  515: "knife_butterfly",
  516: "knife_push",
  517: "knife_cord",
  518: "knife_canis",
  519: "knife_ursus",
  520: "knife_gypsy_jackknife",
  521: "knife_outdoor",
  522: "knife_stiletto",
  523: "knife_widowmaker",
  525: "knife_skeleton",
  526: "knife_kukri"
};

const WORLD_MARKER_TYPE_TO_NAME = {
  1: "smoke",
  2: "inferno",
  3: "decoy",
  4: "explosive"
};

function weaponNameFromId(id) {
  const weaponId = Number(id || 0);
  return WEAPON_ID_TO_ICON[weaponId] || (weaponId >= 500 && weaponId <= 526 ? "knife" : "");
}

function compactVec3(value) {
  // Missing coordinates are unknown, not the world origin. In particular,
  // a planted bomb can have a valid timer while its position read is missing.
  if (!Array.isArray(value) || value.length < 3 ||
      !value.slice(0, 3).every(v => typeof v === "number" && Number.isFinite(v))) return null;
  return {
    x: value[0],
    y: value[1],
    z: value[2]
  };
}

function compactVec2(value) {
  const source = Array.isArray(value) ? value : [];
  return {
    x: Number(source[0] || 0),
    y: Number(source[1] || 0)
  };
}

function normalizePayloadV2(payload) {
  const seq = Number(payload.seq || 0);
  const ts = Number(payload.ts || Date.now());
  const localTeam = Number(payload.lt || 0);
  const players = Array.isArray(payload.p) ? payload.p : [];
  const worldMarkers = Array.isArray(payload.w) ? payload.w : [];
  const bombRow = Array.isArray(payload.b) ? payload.b : [];
  const bombFlags = Number(bombRow[0] || 0);
  const bombTimerLength = clamp(Number(bombRow[3] || 40), 5, 90);
  const bombDefuseLength = clamp(Number(bombRow[5] || 10), 1, 15);

  return {
    m_seq: seq,
    m_session: typeof payload.sid === "string" ? payload.sid : "",
    m_scene: Number.isSafeInteger(payload.scene) ? payload.scene : null,
    m_scene_state: payload.scene_state || "",
    m_source_state: payload.source_state || "live",
    m_ts: ts,
    m_server_time: ts,
    m_capture_time: ts,
    m_language: normalizeLanguageCode(payload.lang),
    m_map: String(payload.map || "unknown"),
    m_overview: payload.ov,
    m_local_team: localTeam,
    m_updated_at: Date.now(),
    m_players: players
      .filter(row => Array.isArray(row))
      .map(row => {
        const idx = Number(row[0] || 0);
        const team = Number(row[2] || 0);
        const flags = Number(row[3] || 0);
        const weaponId = Number(row[10] || 0);
        const steamId = idx === 0 ? "local" : "player:" + idx;
        const grenades = Array.isArray(row[12])
          ? row[12].map(weaponNameFromId).filter(Boolean)
          : [];

        return {
          m_idx: idx,
          m_identity: Number.isSafeInteger(payload.ids?.[idx]) ? payload.ids[idx] : 0,
          m_name: normalizeDisplayText(row[1], idx === 0 ? tr("Local player") : (tr("Player") + " " + idx)),
          m_team: team,
          m_color: idx % 6,
          m_is_dead: (flags & PLAYER_FLAGS_V2.dead) !== 0,
          m_eye_angle: Number(row[4] || 0),
          m_position: compactVec3(row[5]),
          m_health: Number(row[6] || 0),
          m_armor: Number(row[7] || 0),
          m_money: Number(row[8] || 0),
          m_ping: Number(row[9] || 0),
          m_scoped: (flags & PLAYER_FLAGS_V2.scoped) !== 0,
          m_flashed: (flags & PLAYER_FLAGS_V2.flashed) !== 0,
          m_defusing: (flags & PLAYER_FLAGS_V2.defusing) !== 0,
          m_has_defuser: (flags & PLAYER_FLAGS_V2.hasDefuser) !== 0,
          m_has_bomb: (flags & PLAYER_FLAGS_V2.hasBomb) !== 0,
          m_weapon_id: weaponId,
          m_weapon: weaponNameFromId(weaponId),
          m_ammo_clip: Number(row[11] ?? -1),
          m_grenades: grenades,
          m_velocity: compactVec2(row[13]),
          m_model_name: team === TEAM_CT ? "ctm_sas" : "tm_phoenix",
          m_seq: seq,
          m_ts: Number.isFinite(row[14]) && row[14] > 0 ? row[14] : ts,
          m_steam_id: steamId,
          steamid: steamId,
          m_is_local: (flags & PLAYER_FLAGS_V2.local) !== 0
        };
      }),
    m_bomb: {
      m_is_planted: (bombFlags & BOMB_FLAGS_V2.planted) !== 0,
      m_is_dropped: (bombFlags & BOMB_FLAGS_V2.dropped) !== 0,
      m_is_ticking: (bombFlags & BOMB_FLAGS_V2.ticking) !== 0,
      m_is_defusing: (bombFlags & BOMB_FLAGS_V2.defusing) !== 0,
      m_is_defused: (bombFlags & BOMB_FLAGS_V2.defused) !== 0,
      m_blow_time: Number(bombRow[2] || 0),
      m_timer_length: bombTimerLength,
      m_defuse_time: Number(bombRow[4] || 0),
      m_defuse_length: bombDefuseLength,
      m_seq: seq,
      m_ts: ts,
      m_position: compactVec3(bombRow[1])
    },
    m_world_grenades: worldMarkers
      .filter(row => Array.isArray(row) && WORLD_MARKER_TYPE_TO_NAME[Number(row[0] || 0)])
      .map(row => ({
        type: WORLD_MARKER_TYPE_TO_NAME[Number(row[0] || 0)],
        position: compactVec3(row[1]),
        life: Number(row[2] || 0)
      }))
  };
}

function sanitizePayload(payload) {
  if (!payload || typeof payload !== "object") return null;
  if (Number(payload.v || 0) === 2) {
    return normalizePayloadV2(payload);
  }
  payload.m_players = Array.isArray(payload.m_players) ? payload.m_players : [];
  payload.m_bomb = payload.m_bomb && typeof payload.m_bomb === "object" ? payload.m_bomb : null;
  payload.m_language = normalizeLanguageCode(payload.m_language);
  return payload;
}

function isSnapshotNewer(payload, previous) {
  if (!previous) return true;
  const nextSession = payload.m_session || "";
  const previousSession = previous.m_session || "";
  if (nextSession !== previousSession && (nextSession || previousSession)) return true;
  if (Number.isSafeInteger(payload.m_scene) && Number.isSafeInteger(previous.m_scene) &&
      payload.m_scene < previous.m_scene) return false;
  const nextSeq = Number(payload.m_seq || 0);
  const previousSeq = Number(previous.m_seq || 0);
  const nextTime = getSnapshotSampleTime(payload);
  const previousTime = getSnapshotSampleTime(previous);
  if (!Number.isFinite(nextTime) || nextTime <= 0) return false;
  if (previous.m_source_state && previous.m_source_state !== "live" &&
      payload.m_source_state === "live") return nextSeq > previousSeq;
  if (payload.m_source_state && payload.m_source_state !== "live" &&
      nextTime > previousTime) return true;
  if (!nextSession && !previousSession && nextTime > previousTime &&
      nextSeq + 32 < previousSeq) return true;
  return nextSeq > previousSeq && nextTime >= previousTime;
}

function ingestSnapshot(payload, arrivalNow) {
  const sampleTime = getSnapshotSampleTime(payload);
  if (!Number.isFinite(sampleTime) || sampleTime <= 0) return false;

  let snapshots = S.snapshots;
  let prev = snapshots.length ? snapshots[snapshots.length - 1] : null;
  if (prev && !isSnapshotNewer(payload, prev.payload)) return false;
  if (prev) {
    const prevSeq = Number(prev.payload?.m_seq || 0);
    const nextSeq = Number(payload.m_seq || 0);
    const timelineRestarted =
      payload.m_session !== prev.payload?.m_session ||
      (!payload.m_session && (sampleTime + 200 < prev.sampleTime ||
        (prevSeq > 0 && nextSeq > 0 && nextSeq + 32 < prevSeq)));
    if (timelineRestarted) {
      resetSnapshotTimeline();
      snapshots = S.snapshots;
      prev = null;
    }
  }

  if (prev && sampleTime <= prev.sampleTime) {
    if (Number(payload.m_seq || 0) <= Number(prev.payload?.m_seq || 0)) {
      return false;
    }
  }

  if (prev) {
    const serverGap = clamp(sampleTime - prev.sampleTime, 1, 100);
    const arrivalGap = clamp(arrivalNow - prev.arrivalTime, 1, 100);
    const jitterSample = Math.abs(arrivalGap - serverGap);
    S.arrivalJitterMs = S.arrivalJitterMs > 0
      ? (S.arrivalJitterMs * 0.82 + jitterSample * 0.18)
      : jitterSample;
  }

  const offsetSample = arrivalNow - sampleTime;
  if (Number.isFinite(offsetSample)) {
    S.minClockOffsetMs = Math.min(S.minClockOffsetMs, offsetSample);
    const baselineOffset = Number.isFinite(S.minClockOffsetMs) ? S.minClockOffsetMs : offsetSample;
    S.serverClockOffsetMs = Number.isFinite(S.serverClockOffsetMs)
      ? (S.serverClockOffsetMs * 0.9 + baselineOffset * 0.1)
      : baselineOffset;
  }

  snapshots.push({
    payload,
    sampleTime,
    arrivalTime: arrivalNow
  });
  if (snapshots.length > SNAPSHOT_BUFFER_LIMIT) {
    snapshots.splice(0, snapshots.length - SNAPSHOT_BUFFER_LIMIT);
  }

  updateFrameGap(payload);
  return true;
}

function resetSnapshotTimeline() {
  S.snapshots.length = 0;
  S.renderPayload = null;
  S.lastEntityPayloadAt = 0;
  S.serverClockOffsetMs = NaN;
  S.minClockOffsetMs = Number.POSITIVE_INFINITY;
  S.arrivalJitterMs = 0;
  S.lastFrameAt = 0;
  S.frameGapMs = 8;
  S.renderDelayMs = INITIAL_RENDER_DELAY_MS;
  S.renderClockMs = NaN;
  S.renderClockClientMs = NaN;
  S.lastKnownBombPosition = null;
  S.lastKnownBombPositionAt = 0;
  S.lastKnownBombMode = "";
  S.lastKnownBombMap = "";
  S.bombTimerSuppressUntil = 0;
  S.bombUi.active = false;
  S.bombUi.defusing = false;
  S.bombUi.bombLeft = 0;
  S.bombUi.bombTotal = 40;
  S.bombUi.defuseLeft = 0;
  S.bombUi.defuseTotal = 10;
  S.bombUi.lastUpdateAt = 0;
  if (S.bombMarker) {
    S.bombMarker.state.active = false;
  }
}

function hasSceneBoundary(payload, previous) {
  if (!previous) return false;
  return (payload.m_session || "") !== (previous.m_session || "") ||
    (Number.isSafeInteger(payload.m_scene) && Number.isSafeInteger(previous.m_scene) &&
      payload.m_scene !== previous.m_scene) ||
    (payload.m_map && payload.m_map !== "unknown" && previous.m_map &&
      previous.m_map !== "unknown" && payload.m_map !== previous.m_map);
}

function clearSceneVisuals() {
  S.followPlayer = "local";
  S.camera = S.cameraTarget = null;
  S.cameraTargetAt = 0;
  resetSnapshotTimeline();
  S.lastKnownPositions?.clear();
  if (S.markers) {
    for (const marker of S.markers.values()) {
      marker.state.active = false;
      marker.state.heldMissing = false;
    }
  }
}

function bridgePlayerReadGap(payload, previous) {
  if (!previous || payload.m_scene_state !== "active" ||
      previous.m_scene_state !== "active" || hasSceneBoundary(payload, previous) ||
      (payload.m_source_state && payload.m_source_state !== "live")) return;
  const sampleTime = getSnapshotSampleTime(payload);
  const present = new Set(payload.m_players.map(player => player.m_idx));
  for (const player of previous.m_players || []) {
    const age = sampleTime - Number(player.m_ts);
    if (!present.has(player.m_idx) && Number.isFinite(age) && age >= 0 && age <= 250) {
      payload.m_players.push(player);
    }
  }
}

function estimateServerNow(clientNow) {
  if (!Number.isFinite(S.serverClockOffsetMs)) return null;
  return clientNow - S.serverClockOffsetMs;
}

function scheduleUiRender() {
  if (S.uiRenderTimer) return;
  S.uiRenderTimer = window.setTimeout(() => {
    S.uiRenderTimer = 0;
    render();
  }, UI_RENDER_INTERVAL_MS);
}

function resolveModelName(player) {
  const candidate = String(player.m_model_name || "").trim().toLowerCase();
  if (KNOWN_MODELS.has(candidate)) return candidate;
  return Number(player.m_team) === TEAM_CT ? "ctm_sas" : "tm_phoenix";
}

function resolveIconName(name, fallback) {
  const raw = String(name || "").trim().toLowerCase().replace(/^weapon_/, "");
  const candidate = ICON_ALIASES[raw] || raw;
  if (KNOWN_ICONS.has(candidate)) return candidate;
  return fallback;
}

const WEAPON_LABELS = {
  ak47: "AK-47",
  aug: "AUG",
  awp: "AWP",
  bizon: "PP-Bizon",
  c4: "C4",
  cz75a: "CZ75-Auto",
  deagle: "Desert Eagle",
  decoy: "Decoy",
  elite: "Dual Berettas",
  famas: "FAMAS",
  fiveseven: "Five-SeveN",
  flashbang: "Flashbang",
  g3sg1: "G3SG1",
  galilar: "Galil AR",
  gauge: "Sawed-Off",
  glock: "Glock-18",
  health: "Healthshot",
  hegrenade: "HE Grenade",
  incgrenade: "Incendiary",
  knife: "Knife",
  knifegg: "Gold Knife",
  knife_t: "Knife",
  bayonet: "Bayonet",
  knife_css: "Classic Knife",
  knife_flip: "Flip Knife",
  knife_gut: "Gut Knife",
  knife_karambit: "Karambit",
  knife_m9_bayonet: "M9 Bayonet",
  knife_tactical: "Huntsman Knife",
  knife_falchion: "Falchion Knife",
  knife_survival_bowie: "Bowie Knife",
  knife_butterfly: "Butterfly Knife",
  knife_push: "Shadow Daggers",
  knife_cord: "Paracord Knife",
  knife_canis: "Survival Knife",
  knife_ursus: "Ursus Knife",
  knife_gypsy_jackknife: "Navaja Knife",
  knife_outdoor: "Nomad Knife",
  knife_stiletto: "Stiletto Knife",
  knife_widowmaker: "Talon Knife",
  knife_skeleton: "Skeleton Knife",
  knife_kukri: "Kukri Knife",
  m249: "M249",
  m4a1: "M4A4",
  m4a1_silencer: "M4A1-S",
  mac10: "MAC-10",
  mag7: "MAG-7",
  molotov: "Molotov",
  mp5sd: "MP5-SD",
  mp7: "MP7",
  mp9: "MP9",
  negev: "Negev",
  nova: "Nova",
  p2000: "P2000",
  p250: "P250",
  p90: "P90",
  revolver: "R8 Revolver",
  sawedoff: "Sawed-Off",
  scar20: "SCAR-20",
  sg556: "SG 553",
  smokegrenade: "Smoke",
  ssg08: "SSG 08",
  taser: "Zeus x27",
  tec9: "Tec-9",
  ump45: "UMP-45",
  usp_silencer: "USP-S",
  xm1014: "XM1014"
};

function formatWeaponName(name) {
  const candidate = resolveIconName(name, "");
  if (!candidate) return "";
  if (WEAPON_LABELS[candidate]) return WEAPON_LABELS[candidate];
  return candidate
    .replaceAll("_", " ")
    .split(" ")
    .filter(Boolean)
    .map(part => part.charAt(0).toUpperCase() + part.slice(1))
    .join(" ");
}

function normalizeDisplayText(value, fallback = "") {
  const text = String(value ?? "").replace(/\s+/g, " ").trim();
  return text || fallback;
}

function setMaskedIcon(element, iconName, color) {
  const raster = GRENADE_ICONS.has(iconName) || iconName === "c4";
  const path = "./assets/icons/" + iconName + (raster ? ".png" : ".svg");
  element.style.backgroundColor = color || "var(--radar-secondary)";
  const image = "url('" + path + "')";
  element.style.webkitMaskImage = image;
  element.style.maskImage = image;
}

function setWeaponIcon(element, iconName) {
  element.dataset.weapon = iconName;
  element.src = "./assets/icons/" + iconName + ".png";
}

function weaponUsesAmmo(weaponId, resolvedWeaponName) {
  const wid = Number(weaponId || 0);
  return Number.isInteger(wid) && !!WEAPON_ID_TO_ICON[wid] &&
    wid !== 41 && wid !== 42 && wid !== 49 && wid !== 57 && wid !== 59 && wid < 500 &&
    !GRENADE_ICONS.has(resolvedWeaponName) && resolvedWeaponName !== "knife" && resolvedWeaponName !== "c4";
}

function createPlayerCard(isRightSide) {
  const card = document.createElement("article");
  card.className = "player-card" + (isRightSide ? " is-right" : "");
  card.innerHTML = [
    '<span class="player-card__status"></span>',
    '<img class="player-card__model" alt="" />',
    '<div class="player-card__content">',
    '  <div class="player-card__top">',
    '    <div class="player-card__identity">',
    '      <span class="player-card__name"></span>',
    '    </div>',
    '    <span class="player-card__money"></span>',
    '  </div>',
    '  <div class="player-card__stats">',
    '    <span class="player-card__stat"><span class="player-card__stat-icon"></span><span class="player-card__stat-value player-card__health"></span></span>',
    '    <span class="player-card__stat"><span class="player-card__stat-icon"></span><span class="player-card__stat-value player-card__armor"></span></span>',
    '  </div>',
    '  <div class="player-card__weapon">',
    '    <img class="player-card__weapon-icon" alt="" />',
    '    <span class="player-card__weapon-name"></span>',
    '  </div>',
    '  <div class="player-card__equipment">',
    '    <div class="player-card__util"></div>',
    '    <span class="player-card__objective" hidden></span>',
    '    <span class="player-card__objective" hidden></span>',
    '  </div>',
    '</div>'
  ].join("");

  const statIcons = card.querySelectorAll(".player-card__stat-icon");
  const objectives = card.querySelectorAll(".player-card__objective");
  setMaskedIcon(statIcons[0], "health", "var(--radar-primary)");
  setMaskedIcon(statIcons[1], "kevlar", "var(--radar-secondary)");
  setMaskedIcon(objectives[0], "defuser", "var(--accent)");
  setMaskedIcon(objectives[1], "c4", "var(--accent)");
  return {
    root: card,
    status: card.querySelector(".player-card__status"),
    model: card.querySelector(".player-card__model"),
    name: card.querySelector(".player-card__name"),
    money: card.querySelector(".player-card__money"),
    kit: objectives[0],
    bomb: objectives[1],
    healthValue: card.querySelector(".player-card__health"),
    armorValue: card.querySelector(".player-card__armor"),
    weaponIcon: card.querySelector(".player-card__weapon-icon"),
    weaponName: card.querySelector(".player-card__weapon-name"),
    util: card.querySelector(".player-card__util"),
    modelKey: "",
    weaponKey: "",
    utilKey: ""
  };
}

function isRosterPlayerAlive(player) {
  return !player.m_is_dead && (player.m_health == null || Number(player.m_health) > 0);
}

function updatePlayerCard(card, player, localTeam) {
  if (card.team !== player.m_team) {
    card.team = player.m_team;
    card.root.style.setProperty("--card-accent", getRosterAccent(player));
  }
  const alive = isRosterPlayerAlive(player);
  card.root.classList.toggle("is-dead", !alive);

  const displayName = normalizeDisplayText(player.m_name, tr("Player"));
  if (card.name.textContent !== displayName) {
    card.name.textContent = displayName;
    card.name.title = displayName;
  }
  const money = "$" + Math.max(0, Number(player.m_money || 0));
  const health = String(Math.max(0, Number(player.m_health || 0)));
  const armor = String(Math.max(0, Number(player.m_armor || 0)));
  if (card.money.textContent !== money) card.money.textContent = money;
  if (card.healthValue.textContent !== health) card.healthValue.textContent = health;
  if (card.armorValue.textContent !== armor) card.armorValue.textContent = armor;

  const modelName = resolveModelName(player);
  if (card.modelKey !== modelName) {
    card.modelKey = modelName;
    card.model.src = "./assets/characters/" + modelName + ".webp";
    card.model.alt = modelName;
  }

  const weaponName = resolveIconName(player.m_weapon, weaponNameFromId(player.m_weapon_id));
  if (card.weaponIcon.hidden !== !weaponName) card.weaponIcon.hidden = !weaponName;
  if (card.weaponKey !== weaponName) {
    card.weaponKey = weaponName;
    if (weaponName) setWeaponIcon(card.weaponIcon, weaponName);
  }
  const ammo = Number(player.m_ammo_clip);
  const weaponLabel = weaponName ? formatWeaponName(weaponName) : "";
  const showAmmo = weaponUsesAmmo(player.m_weapon_id, weaponName);
  const caption = weaponLabel + (showAmmo && Number.isFinite(ammo) && ammo >= 0 ? " (" + ammo + ")" : "");
  if (card.weaponName.textContent !== caption) {
    card.weaponName.textContent = caption;
    card.weaponName.title = caption;
  }
  if (card.weaponIcon.title !== weaponLabel) card.weaponIcon.title = weaponLabel;

  // A kit or C4 must never displace one of the four grenade slots.
  const hideKit = !player.m_has_defuser || !alive;
  const hideBomb = !player.m_has_bomb || !alive;
  if (card.kit.hidden !== hideKit) card.kit.hidden = hideKit;
  if (card.bomb.hidden !== hideBomb) card.bomb.hidden = hideBomb;
  if (card.language !== S.language) {
    card.language = S.language;
    card.kit.title = tr("Defuse kit");
    card.bomb.title = formatWeaponName("c4");
  }

  const grenades = Array.isArray(player.m_grenades)
    ? player.m_grenades.map(name => resolveIconName(name, "")).filter(name => GRENADE_ICONS.has(name)).slice(0, 4)
    : [];
  const utilKey = (S.language || "en") + ":" + grenades.join(",");
  if (card.utilKey !== utilKey) {
    card.utilKey = utilKey;
    const fragment = document.createDocumentFragment();

    const nadeColor = "var(--radar-primary)";
    for (let i = 0; i < 4; i += 1) {
      if (i < grenades.length) {
        const resolvedNade = grenades[i];
        const icon = document.createElement("span");
        icon.className = "player-card__util-icon";
        setMaskedIcon(icon, resolvedNade, nadeColor);
        icon.title = formatWeaponName(resolvedNade);
        fragment.appendChild(icon);
      } else {
        const dot = document.createElement("span");
        dot.className = "player-card__util-dot";
        fragment.appendChild(dot);
      }
    }

    card.util.replaceChildren(fragment);
  }
}

function buildRosterSignature(players) {
  return JSON.stringify(players.map(player => [
    player.m_idx,
    Number(!!player.m_is_local),
    Number(!!player.m_is_dead),
    player.m_name,
    player.m_health,
    player.m_armor,
    player.m_money,
    player.m_weapon,
    player.m_weapon_id,
    player.m_ammo_clip,
    Array.isArray(player.m_grenades) ? player.m_grenades.join(",") : "",
    Number(!!player.m_has_defuser),
    Number(!!player.m_has_bomb),
    player.m_model_name
  ]));
}

function renderRoster(container, teamKey, players, localTeam, emptyText) {
  const signature = buildRosterSignature(players);
  if (S.rosterSignatures[teamKey] === signature) return;
  S.rosterSignatures[teamKey] = signature;

  if (!players.length) {
    const empty = document.createElement("div");
    empty.className = "team-panel__empty";
    empty.textContent = emptyText;
    container.replaceChildren(empty);
    return;
  }

  const cardCache = S.rosterCards[teamKey];
  const used = new Set();
  const sorted = [...players].sort((a, b) =>
    Number(isRosterPlayerAlive(b)) - Number(isRosterPlayerAlive(a)) ||
    Number(!!a.m_is_local) - Number(!!b.m_is_local) ||
    String(a.m_name || "").localeCompare(String(b.m_name || ""))
  );

  let nextChild = container.firstElementChild;
  for (const player of sorted) {
    const key = String(player.m_idx);
    let card = cardCache.get(key);
    if (!card) {
      card = createPlayerCard(teamKey === "ct");
      cardCache.set(key, card);
    }
    const playerSignature = S.language + ":" + buildRosterSignature([player]);
    if (card.playerSignature !== playerSignature) {
      updatePlayerCard(card, player, localTeam);
      card.playerSignature = playerSignature;
    }
    if (card.root !== nextChild) container.insertBefore(card.root, nextChild);
    nextChild = card.root.nextElementSibling;
    used.add(key);
  }

  for (const key of [...cardCache.keys()]) {
    if (!used.has(key)) {
      cardCache.delete(key);
    }
  }

  while (nextChild) {
    const unused = nextChild;
    nextChild = nextChild.nextElementSibling;
    unused.remove();
  }
}

function createMotionState() {
  return {
    targetX: 0,
    targetY: 0,
    renderX: null,
    renderY: null,
    targetRotation: 0,
    renderRotation: 0,
    targetOpacity: 1,
    renderOpacity: 1,
    active: false,
    velocityX: 0,
    velocityY: 0,
    lastUpdateTime: 0,
    heldMissing: false,
    missedSince: 0
  };
}

function ensureMarker(key) {
  if (!S.markers.has(key)) {
    S.markers.set(key, {
      key,
      state: createMotionState(),
      label: "",
      color: "#ffffff",
      isLocal: false,
      isDead: false,
      hasBomb: false,
      showLabel: false,
      showCone: false
    });
  }
  return S.markers.get(key);
}

function ensureBombMarker() {
  if (!S.bombMarker) {
    S.bombMarker = {
      state: createMotionState(),
      size: 12,
      color: "#d88a32",
      isDropped: false,
      isPlanted: false,
      isDefused: false
    };
  }
  return S.bombMarker;
}

function calculatePlayerRotation(player) {
  const playerViewAngle = 90 - Number(player.m_eye_angle || 0);
  const idx = String(player.m_idx);
  const previous = Number(S.rotations.get(idx) || playerViewAngle);
  const next = previous + shortestAngleDelta(previous, playerViewAngle);
  S.rotations.set(idx, next);
  return next;
}

function lerp(a, b, t) {
  return a + (b - a) * t;
}

function hasFiniteVec3(vec) {
  return !!vec &&
    Number.isFinite(vec.x) &&
    Number.isFinite(vec.y) &&
    Number.isFinite(vec.z);
}

function cloneVec3(vec) {
  return {
    x: Number(vec?.x || 0),
    y: Number(vec?.y || 0),
    z: Number(vec?.z || 0)
  };
}

function addVelocity(vec, velocity, dtSec) {
  return {
    x: vec.x + velocity.x * dtSec,
    y: vec.y + velocity.y * dtSec,
    z: vec.z + velocity.z * dtSec
  };
}

function deriveVelocity(fromVec, toVec, dtSec) {
  if (!hasFiniteVec3(fromVec) || !hasFiniteVec3(toVec) || !Number.isFinite(dtSec) || dtSec <= 0) {
    return { x: 0, y: 0, z: 0 };
  }
  return {
    x: (toVec.x - fromVec.x) / dtSec,
    y: (toVec.y - fromVec.y) / dtSec,
    z: (toVec.z - fromVec.z) / dtSec
  };
}

function getPlayerVelocity(player, fallbackFrom, fallbackTo, dtSec) {
  const velocity = player?.m_velocity;
  if (velocity && Number.isFinite(Number(velocity.x)) && Number.isFinite(Number(velocity.y))) {
    return {
      x: Number(velocity.x || 0),
      y: Number(velocity.y || 0),
      z: Number(velocity.z || 0)
    };
  }
  return deriveVelocity(fallbackFrom, fallbackTo, dtSec);
}

function hermiteInterpolateVec3(fromVec, toVec, fromVelocity, toVelocity, t, dtSec) {
  const tt = clamp(t, 0, 1);
  const t2 = tt * tt;
  const t3 = t2 * tt;
  const h00 = 2 * t3 - 3 * t2 + 1;
  const h10 = t3 - 2 * t2 + tt;
  const h01 = -2 * t3 + 3 * t2;
  const h11 = t3 - t2;
  const m0 = dtSec;
  const m1 = dtSec;

  return {
    x: h00 * fromVec.x + h10 * fromVelocity.x * m0 + h01 * toVec.x + h11 * toVelocity.x * m1,
    y: h00 * fromVec.y + h10 * fromVelocity.y * m0 + h01 * toVec.y + h11 * toVelocity.y * m1,
    z: h00 * fromVec.z + h10 * fromVelocity.z * m0 + h01 * toVec.z + h11 * toVelocity.z * m1
  };
}

function buildPlayerIndex(players) {
  const index = new Map();
  for (let i = 0; i < players.length; ++i) {
    const player = players[i];
    index.set(String(player.m_idx), player);
  }
  return index;
}

function samplePlayerState(prevPlayer, nextPlayer, alpha, dtMs, extrapolationMs) {
  if (!nextPlayer && alpha >= 1) return null;
  const latest = nextPlayer || prevPlayer;
  if (!latest) return null;
  if (prevPlayer && nextPlayer &&
      (prevPlayer.m_identity !== nextPlayer.m_identity ||
       prevPlayer.m_team !== nextPlayer.m_team ||
       !!prevPlayer.m_is_dead !== !!nextPlayer.m_is_dead)) {
    return hasFiniteVec3(nextPlayer.m_position) || nextPlayer.m_is_dead
      ? {...nextPlayer} : null;
  }

  const prevPos = hasFiniteVec3(prevPlayer?.m_position) ? cloneVec3(prevPlayer.m_position) : null;
  const nextPos = hasFiniteVec3(nextPlayer?.m_position) ? cloneVec3(nextPlayer.m_position) : (prevPos ? cloneVec3(prevPos) : null);
  if (!nextPos && !prevPos) return latest.m_is_dead ? {...latest, m_position: null} : null;

  const dtSec = Math.max(0.001, dtMs / 1000);
  const chosen = alpha >= 0.5 ? (nextPlayer || prevPlayer) : (prevPlayer || nextPlayer);
  let position = nextPos ? cloneVec3(nextPos) : cloneVec3(prevPos);
  let rotation = 90 - Number(latest.m_eye_angle || 0);

  if (prevPlayer && nextPlayer && prevPos && nextPos) {
    const fromVelocity = getPlayerVelocity(prevPlayer, prevPos, nextPos, dtSec);
    const toVelocity = getPlayerVelocity(nextPlayer, prevPos, nextPos, dtSec);
    position = hermiteInterpolateVec3(prevPos, nextPos, fromVelocity, toVelocity, alpha, dtSec);

    const prevRotation = 90 - Number(prevPlayer.m_eye_angle || 0);
    const nextRotation = 90 - Number(nextPlayer.m_eye_angle || 0);
    rotation = prevRotation + shortestAngleDelta(prevRotation, nextRotation) * alpha;

    if (extrapolationMs > 0 && !chosen?.m_is_dead) {
      const extrapolationSec = Math.min(extrapolationMs, 28) / 1000;
      position = addVelocity(position, toVelocity, extrapolationSec);
      rotation += (shortestAngleDelta(prevRotation, nextRotation) / dtSec) * extrapolationSec;
    }
  } else if (extrapolationMs > 0 && !chosen?.m_is_dead) {
    const extrapolationSec = Math.min(extrapolationMs, 24) / 1000;
    position = addVelocity(
      position,
      getPlayerVelocity(latest, prevPos || nextPos, nextPos || prevPos, dtSec),
      extrapolationSec
    );
  }

  return {
    ...chosen,
    m_position: position,
    m_eye_angle: 90 - rotation,
    _wrRotation: rotation
  };
}

function sampleBombState(prevBomb, nextBomb, alpha, dtMs, extrapolationMs) {
  const latest = nextBomb || prevBomb;
  if (!latest) return null;

  const chosen = alpha >= 0.5 ? (nextBomb || prevBomb) : (prevBomb || nextBomb);
  if (!chosen) return null;
  const elapsedSec = Math.max(0, Number(extrapolationMs || 0)) / 1000;
  const adjustTimer = value => Math.max(0, Number(value || 0) - elapsedSec);

  const prevPos = hasFiniteVec3(prevBomb?.m_position) ? cloneVec3(prevBomb.m_position) : null;
  const nextPos = hasFiniteVec3(nextBomb?.m_position) ? cloneVec3(nextBomb.m_position) : null;
  if (!prevBomb || !nextBomb || !prevPos || !nextPos) {
    return {
      ...chosen,
      m_blow_time: adjustTimer(chosen.m_blow_time),
      m_defuse_time: adjustTimer(chosen.m_defuse_time),
      m_timer_length: Number(chosen.m_timer_length || 40),
      m_defuse_length: Number(chosen.m_defuse_length || 10),
      // Let the bounded, mode/map-aware marker cache handle missing positions.
      m_position: hasFiniteVec3(chosen.m_position) ? cloneVec3(chosen.m_position) : null
    };
  }

  const sameMode =
    !!prevBomb.m_is_planted === !!nextBomb.m_is_planted &&
    !!prevBomb.m_is_dropped === !!nextBomb.m_is_dropped;
  if (!sameMode) {
    return {
      ...chosen,
      m_blow_time: adjustTimer(chosen.m_blow_time),
      m_defuse_time: adjustTimer(chosen.m_defuse_time),
      m_timer_length: Number(chosen.m_timer_length || 40),
      m_defuse_length: Number(chosen.m_defuse_length || 10),
      m_position: hasFiniteVec3(chosen.m_position) ? cloneVec3(chosen.m_position) : null
    };
  }

  const t = clamp(alpha, 0, 1);
  let position = {
    x: lerp(prevPos.x, nextPos.x, t),
    y: lerp(prevPos.y, nextPos.y, t),
    z: lerp(prevPos.z, nextPos.z, t)
  };

  if (extrapolationMs > 0 && nextBomb.m_is_dropped) {
    const dtSec = Math.max(0.001, dtMs / 1000);
    const extrapolationSec = Math.min(extrapolationMs, 24) / 1000;
    position = addVelocity(position, deriveVelocity(prevPos, nextPos, dtSec), extrapolationSec);
  }

  return {
    ...chosen,
    m_blow_time: adjustTimer(lerp(Number(prevBomb.m_blow_time || 0), Number(nextBomb.m_blow_time || 0), t)),
    m_defuse_time: adjustTimer(lerp(Number(prevBomb.m_defuse_time || 0), Number(nextBomb.m_defuse_time || 0), t)),
    m_timer_length: Number(nextBomb.m_timer_length || prevBomb.m_timer_length || 40),
    m_defuse_length: Number(nextBomb.m_defuse_length || prevBomb.m_defuse_length || 10),
    m_position: position
  };
}

function buildSampledPayload(prevPayload, nextPayload, alpha, renderTime, dtMs, extrapolationMs) {
  const latest = nextPayload || prevPayload;
  if (!latest) return null;

  if (!prevPayload || !nextPayload || hasSceneBoundary(nextPayload, prevPayload)) {
    return {
      ...latest,
      m_server_time: renderTime,
      m_capture_time: renderTime
    };
  }

  const prevIndex = buildPlayerIndex(prevPayload.m_players || []);
  const nextIndex = buildPlayerIndex(nextPayload.m_players || []);
  const keys = new Set([...prevIndex.keys(), ...nextIndex.keys()]);
  const sampledPlayers = [];
  for (const key of keys) {
    const sampled = samplePlayerState(prevIndex.get(key), nextIndex.get(key), alpha, dtMs, extrapolationMs);
    if (sampled) sampledPlayers.push(sampled);
  }
  sampledPlayers.sort((a, b) => Number(a.m_idx) - Number(b.m_idx));

  return {
    ...latest,
    m_players: sampledPlayers,
    m_bomb: sampleBombState(prevPayload.m_bomb, nextPayload.m_bomb, alpha, dtMs, extrapolationMs),
    m_server_time: renderTime,
    m_capture_time: renderTime
  };
}

function sampleRenderPayload(clientNow) {
  if (!S.snapshots.length) return S.payload;

  const estimatedServerNow = estimateServerNow(clientNow);
  if (!Number.isFinite(estimatedServerNow)) {
    return S.snapshots[S.snapshots.length - 1].payload;
  }

  const renderTime = advanceRenderClock(clientNow, estimatedServerNow - S.renderDelayMs);
  if (S.snapshots.length === 1) {
    const only = S.snapshots[0];
    const extrapolationMs = clamp(renderTime - only.sampleTime, 0, 1000);
    return buildSampledPayload(only.payload, only.payload, 1, renderTime, S.frameGapMs, extrapolationMs);
  }
  const snapshots = S.snapshots;

  if (renderTime <= snapshots[0].sampleTime) {
    return buildSampledPayload(snapshots[0].payload, snapshots[0].payload, 0, renderTime, S.frameGapMs, 0);
  }

  for (let i = 1; i < snapshots.length; ++i) {
    const older = snapshots[i - 1];
    const newer = snapshots[i];
    if (renderTime <= newer.sampleTime) {
      const dtMs = Math.max(1, newer.sampleTime - older.sampleTime);
      const alpha = clamp((renderTime - older.sampleTime) / dtMs, 0, 1);
      return buildSampledPayload(older.payload, newer.payload, alpha, renderTime, dtMs, 0);
    }
  }

  const older = snapshots[snapshots.length - 2];
  const newer = snapshots[snapshots.length - 1];
  const dtMs = Math.max(1, newer.sampleTime - older.sampleTime);
  const extrapolationMs = clamp(renderTime - newer.sampleTime, 0, 28);
  return buildSampledPayload(older.payload, newer.payload, 1, renderTime, dtMs, extrapolationMs);
}

function advanceRenderClock(clientNow, target) {
  if (!Number.isFinite(S.renderClockMs) || !Number.isFinite(S.renderClockClientMs)) {
    S.renderClockMs = target;
  } else {
    const dt = Math.max(0, clientNow - S.renderClockClientMs);
    S.renderClockMs = Math.max(S.renderClockMs, Math.min(target, S.renderClockMs + dt * 1.25));
  }
  S.renderClockClientMs = clientNow;
  return S.renderClockMs;
}

function layoutMapViewport() {
  if (!el.mapShell || !el.mapImage || !el.radarStage) return;

  const stageWidth = el.radarStage.clientWidth;
  const stageHeight = el.radarStage.clientHeight;
  if (!stageWidth || !stageHeight) return;

  const inset = IS_ONLY_RADAR ? 0 : 24;
  const size = Math.max(1, Math.floor(Math.min(stageWidth - inset * 2, stageHeight - inset * 2)));

  el.mapShell.style.width = size + "px";
  el.mapShell.style.height = size + "px";
  el.mapImage.style.width = size + "px";
  el.mapImage.style.height = size + "px";
}

function refreshOverlayMetrics() {
  if (S.layoutDirty) {
    layoutMapViewport();
    S.layoutDirty = false;
  }
  if (!el.radarOverlay || !el.mapImage.clientWidth || !el.mapImage.clientHeight) {
    S.cachedOverlay = null;
    return null;
  }
  if (!S.overlayContext) {
    S.overlayContext = el.radarOverlay.getContext("2d", { alpha: true });
  }

  const width = el.mapImage.clientWidth;
  const height = el.mapImage.clientHeight;
  const dpr = clamp(window.devicePixelRatio || 1, 1, OVERLAY_DPR_LIMIT);
  const pixelWidth = Math.max(1, Math.round(width * dpr));
  const pixelHeight = Math.max(1, Math.round(height * dpr));

  if (el.radarOverlay.width !== pixelWidth || el.radarOverlay.height !== pixelHeight) {
    el.radarOverlay.width = pixelWidth;
    el.radarOverlay.height = pixelHeight;
    el.radarOverlay.style.width = width + "px";
    el.radarOverlay.style.height = height + "px";
  }

  S.cachedOverlay = { ctx: S.overlayContext, width, height, dpr };
  return S.cachedOverlay;
}

function getOverlayMetrics() {
  if (S.cachedOverlay && !S.layoutDirty) return S.cachedOverlay;
  return refreshOverlayMetrics();
}

function clearOverlay() {
  const m = getOverlayMetrics();
  if (!m) return null;
  m.ctx.setTransform(m.dpr, 0, 0, m.dpr, 0, 0);
  m.ctx.clearRect(0, 0, m.width, m.height);
  return m;
}

function drawRoundedRect(ctx, x, y, width, height, radius) {
  const r = Math.min(radius, width * 0.5, height * 0.5);
  ctx.beginPath();
  ctx.moveTo(x + r, y);
  ctx.arcTo(x + width, y, x + width, y + height, r);
  ctx.arcTo(x + width, y + height, x, y + height, r);
  ctx.arcTo(x, y + height, x, y, r);
  ctx.arcTo(x, y, x + width, y, r);
  ctx.closePath();
}

function drawMarkerCone(ctx, entry, markerSize) {
  if (!entry.showCone || entry.isDead || entry.state.renderX === null || entry.state.renderY === null) return;

  const originX = entry.state.renderX + markerSize * 0.5;
  const originY = entry.state.renderY + markerSize * 0.48;
  const noseY = -markerSize * 0.38;
  const length = markerSize * 3.1;
  const spread = markerSize * 0.82;

  ctx.save();
  ctx.translate(originX, originY);
  ctx.rotate(entry.state.renderRotation * Math.PI / 180);
  ctx.globalAlpha = S.settings.viewConeOpacity * entry.state.renderOpacity;
  ctx.fillStyle = entry.color;
  ctx.beginPath();
  ctx.moveTo(0, noseY);
  ctx.lineTo(-spread, noseY - length);
  ctx.lineTo(spread, noseY - length);
  ctx.closePath();
  ctx.fill();
  ctx.restore();
}

function drawPlayerMarker(ctx, entry, markerSize, grenadeCaptions) {
  if (!entry.state.active || entry.state.renderX === null || entry.state.renderY === null) return;

  const centerX = entry.state.renderX + markerSize * 0.5;
  const centerY = entry.state.renderY + markerSize * 0.5;
  const bodySize = markerSize * 0.54;
  const half = bodySize * 0.5;
  const radius = bodySize * 0.5;

  ctx.save();
  ctx.translate(centerX, centerY);
  ctx.globalAlpha = entry.state.renderOpacity;

  if (entry.isDead) {
    const crossSize = markerSize * 0.18;
    if (grenadeCaptions?.some(rect => rect.centered &&
      centerX + crossSize > rect.x && centerX - crossSize < rect.x + rect.width &&
      centerY + crossSize > rect.y && centerY - crossSize < rect.y + rect.height)) {
      ctx.globalAlpha *= .25;
    }
    ctx.lineWidth = 1.5;
    ctx.lineCap = "round";
    ctx.strokeStyle = "rgba(255, 255, 255, 0.9)";
    ctx.beginPath();
    ctx.moveTo(-crossSize, -crossSize);
    ctx.lineTo(crossSize, crossSize);
    ctx.moveTo(crossSize, -crossSize);
    ctx.lineTo(-crossSize, crossSize);
    ctx.stroke();
    ctx.restore();
    return;
  }

  ctx.rotate((entry.state.renderRotation + 135) * Math.PI / 180);

  if (entry.hasBomb && !entry.isDead) {
    ctx.beginPath();
    ctx.setLineDash([3, 2]);
    ctx.lineWidth = 1.25;
    ctx.strokeStyle = "rgba(255, 176, 72, 0.95)";
    ctx.arc(0, 0, markerSize * 0.46, 0, Math.PI * 2);
    ctx.stroke();
    ctx.setLineDash([]);
  }

  ctx.beginPath();
  ctx.moveTo(-half + radius, -half);
  ctx.lineTo(half - radius, -half);
  ctx.quadraticCurveTo(half, -half, half, -half + radius);
  ctx.lineTo(half, half - radius);
  ctx.quadraticCurveTo(half, half, half - radius, half);
  ctx.lineTo(-half, half);
  ctx.lineTo(-half, -half + radius);
  ctx.quadraticCurveTo(-half, -half, -half + radius, -half);
  ctx.closePath();
  ctx.fillStyle = entry.color;
  ctx.fill();

  ctx.lineWidth = 1.05;
  ctx.strokeStyle = "rgba(7, 18, 29, 0.95)";
  ctx.stroke();

  ctx.restore();
}

function rectsOverlap(a, b, padding = 0) {
  return a.x < b.x + b.width + padding &&
    a.x + a.width > b.x - padding &&
    a.y < b.y + b.height + padding &&
    a.y + a.height > b.y - padding;
}

function colorWithAlpha(color, alpha) {
  const candidate = String(color || "").trim();
  const hex = candidate.startsWith("#") ? candidate.slice(1) : candidate;
  if (hex.length === 6) {
    const r = parseInt(hex.slice(0, 2), 16);
    const g = parseInt(hex.slice(2, 4), 16);
    const b = parseInt(hex.slice(4, 6), 16);
    if (Number.isFinite(r) && Number.isFinite(g) && Number.isFinite(b)) {
      return "rgba(" + r + ", " + g + ", " + b + ", " + alpha + ")";
    }
  }
  return color;
}

function measureLabelText(ctx, text) {
  const cache = S.labelMeasureCache;
  let textWidth = cache.get(text);
  if (textWidth === undefined) {
    textWidth = ctx.measureText(text).width;
    if (cache.size >= 512) cache.delete(cache.keys().next().value);
    cache.set(text, textWidth);
  }
  return textWidth;
}

function fitLabelTextSafe(ctx, rawText, maxWidth) {
  const text = normalizeDisplayText(rawText);
  if (!text) return "";
  if (measureLabelText(ctx, text) <= maxWidth) return text;

  const clipped = Array.from(text);
  while (clipped.length > 1) {
    const next = clipped.join("").trimEnd() + "...";
    if (measureLabelText(ctx, next) <= maxWidth) {
      return next;
    }
    clipped.pop();
  }
  return clipped[0];
}

function buildLabelLayout(ctx, markers, markerSize, overlayWidth, overlayHeight, grenadeCaptions) {
  const fontSize = clamp(markerSize * 0.58, 8, 11);
  const fontStr = "600 " + fontSize + "px TASAOrbiter, Segoe UI, sans-serif";
  if (S.cachedFontStr !== fontStr) {
    S.cachedFontStr = fontStr;
    S.labelMeasureCache.clear();
  }
  ctx.font = fontStr;

  const result = S._labelBuf || (S._labelBuf = []);
  result.length = 0;
  const placedRects = S._labelRectBuf || (S._labelRectBuf = []);
  placedRects.length = 0;
  if (grenadeCaptions) {
    for (const rect of grenadeCaptions) if (rect.centered) placedRects.push(rect);
  }

  const markerRects = [];
  for (let i = 0; i < markers.length; ++i) {
    const entry = markers[i];
    if (!entry.state.active || entry.state.renderX === null || entry.state.renderY === null) continue;
    markerRects.push({
      key: String(entry.key || i),
      x: entry.state.renderX - 2,
      y: entry.state.renderY - 2,
      width: markerSize + 4,
      height: markerSize + 4
    });
  }

  for (let i = 0; i < markers.length; ++i) {
    const entry = markers[i];
    if (!entry.showLabel || entry.isDead || entry.state.renderX === null || entry.state.renderY === null) continue;

    const centerX = entry.state.renderX + markerSize * 0.5;
    const centerY = entry.state.renderY + markerSize * 0.5;
    const maxTextWidth = clamp(overlayWidth * 0.18, 54, 122);
    const text = fitLabelTextSafe(ctx, entry.label, maxTextWidth);
    if (!text) continue;

    const textWidth = measureLabelText(ctx, text);
    const padX = Math.round(clamp(fontSize * 0.6, 5, 8));
    const boxHeight = Math.round(fontSize + 8);
    const boxWidth = Math.round(textWidth + padX * 2);
    const gap = Math.round(markerSize * 0.38 + 5);
    const key = String(entry.key || i);

    const candidates = [
      { x: centerX - boxWidth * 0.5, y: centerY - markerSize * 0.78 - boxHeight - 2 },
      { x: centerX + gap, y: centerY - boxHeight * 0.5 - 1 },
      { x: centerX - gap - boxWidth, y: centerY - boxHeight * 0.5 - 1 },
      { x: centerX - boxWidth * 0.5, y: centerY + markerSize * 0.42 + 4 },
      { x: centerX + gap * 0.7, y: centerY - markerSize * 0.68 - boxHeight },
      { x: centerX - gap * 0.7 - boxWidth, y: centerY - markerSize * 0.68 - boxHeight }
    ];

    let chosenRect = null;
    let fallbackRect = null;
    for (let c = 0; c < candidates.length; ++c) {
      const candidate = candidates[c];
      const rect = {
        x: clamp(candidate.x, 4, overlayWidth - boxWidth - 4),
        y: clamp(candidate.y, 4, overlayHeight - boxHeight - 4),
        width: boxWidth,
        height: boxHeight
      };
      if (!fallbackRect) fallbackRect = rect;

      let blocked = false;
      for (let m = 0; m < markerRects.length; ++m) {
        const markerRect = markerRects[m];
        if (markerRect.key === key) continue;
        if (rectsOverlap(rect, markerRect, 5)) {
          blocked = true;
          break;
        }
      }
      if (blocked) continue;

      for (let r = 0; r < placedRects.length; ++r) {
        if (rectsOverlap(rect, placedRects[r], 4)) {
          blocked = true;
          break;
        }
      }
      if (!blocked) {
        chosenRect = rect;
        break;
      }
    }

    const rect = chosenRect || fallbackRect;
    if (!rect) continue;
    placedRects.push(rect);

    result.push({
      text,
      textColor: entry.color === "#84c8ed" ? "rgba(238, 248, 255, 0.96)" : "rgba(255, 239, 239, 0.97)",
      fillColor: "rgba(6, 16, 24, 0.86)",
      strokeColor: colorWithAlpha(entry.color, 0.44),
      x: rect.x,
      y: rect.y,
      width: rect.width,
      height: rect.height,
      radius: Math.round(boxHeight * 0.46),
      textX: rect.x + rect.width * 0.5,
      textY: rect.y + rect.height * 0.54
    });
  }
  return result;
}

function drawLabels(ctx, labels) {
  if (!labels.length) return;

  ctx.save();
  ctx.font = S.cachedFontStr;
  ctx.textAlign = "center";
  ctx.textBaseline = "middle";

  for (let i = 0; i < labels.length; ++i) {
    const label = labels[i];
    drawRoundedRect(ctx, label.x, label.y, label.width, label.height, label.radius);
    ctx.fillStyle = label.fillColor;
    ctx.fill();
    ctx.lineWidth = 1;
    ctx.strokeStyle = label.strokeColor;
    ctx.stroke();

    ctx.shadowColor = "rgba(0, 0, 0, 0.35)";
    ctx.shadowBlur = 3;
    ctx.fillStyle = label.textColor;
    ctx.fillText(label.text, label.textX, label.textY);
    ctx.shadowBlur = 0;
  }

  ctx.restore();
}

function drawC4Icon(ctx, centerX, centerY, size) {
  const iconSize = Math.max(8, size);
  const x = centerX - iconSize * 0.5;
  const y = centerY - iconSize * 0.5;

  if (C4_ICON.complete && C4_ICON.naturalWidth > 0) {
    ctx.drawImage(C4_ICON, x, y, iconSize, iconSize);
    return;
  }

  ctx.save();
  ctx.translate(centerX, centerY);
  ctx.strokeStyle = "rgba(255, 242, 220, 0.95)";
  ctx.fillStyle = "rgba(255, 242, 220, 0.95)";
  ctx.lineWidth = Math.max(1, iconSize * 0.08);
  const bodyW = iconSize * 0.46;
  const bodyH = iconSize * 0.56;
  drawRoundedRect(ctx, -bodyW * 0.5, -bodyH * 0.25, bodyW, bodyH, iconSize * 0.08);
  ctx.stroke();
  ctx.fillRect(-bodyW * 0.22, -bodyH * 0.45, bodyW * 0.44, iconSize * 0.07);
  ctx.beginPath();
  ctx.moveTo(bodyW * 0.16, -bodyH * 0.44);
  ctx.lineTo(bodyW * 0.48, -bodyH * 0.68);
  ctx.lineTo(bodyW * 0.62, -bodyH * 0.62);
  ctx.stroke();
  const cell = bodyW * 0.16;
  for (let row = 0; row < 3; row += 1) {
    for (let col = 0; col < 3; col += 1) {
      ctx.fillRect(
        -cell * 1.45 + col * cell * 1.45,
        -cell * 0.45 + row * cell * 1.35,
        cell,
        cell);
    }
  }
  ctx.restore();
}

function drawBombMarker(ctx, bombMarker) {
  if (!bombMarker || !bombMarker.state.active || bombMarker.state.renderX === null || bombMarker.state.renderY === null) return;

  const size = bombMarker.size;
  const x = bombMarker.state.renderX;
  const y = bombMarker.state.renderY;
  const centerX = x + size * 0.5;
  const centerY = y + size * 0.5;

  ctx.save();
  ctx.globalAlpha = bombMarker.state.renderOpacity;

  if (bombMarker.isDropped) {
    const glowRadius = size * 1.08;
    const ringRadius = size * 0.86;
    const coreRadius = size * 0.66;

    ctx.beginPath();
    ctx.fillStyle = "rgba(255, 167, 70, 0.16)";
    ctx.arc(centerX, centerY, glowRadius, 0, Math.PI * 2);
    ctx.fill();

    ctx.beginPath();
    ctx.arc(centerX, centerY, coreRadius, 0, Math.PI * 2);
    ctx.fillStyle = "rgba(8, 16, 24, 0.96)";
    ctx.fill();

    ctx.beginPath();
    ctx.arc(centerX, centerY, ringRadius, 0, Math.PI * 2);
    ctx.lineWidth = Math.max(1.6, size * 0.12);
    ctx.strokeStyle = "rgba(255, 176, 82, 0.96)";
    ctx.stroke();

    ctx.beginPath();
    ctx.arc(centerX, centerY, coreRadius, 0, Math.PI * 2);
    ctx.lineWidth = 1;
    ctx.strokeStyle = "rgba(255, 189, 102, 0.22)";
    ctx.stroke();

    drawC4Icon(ctx, centerX, centerY, Math.max(10, size * 0.92));
  } else {
    ctx.beginPath();
    ctx.strokeStyle = bombMarker.isDefused ? "rgba(97, 215, 132, 0.65)" : "rgba(239, 115, 115, 0.55)";
    ctx.lineWidth = 2;
    ctx.arc(centerX, centerY, size * 0.92, 0, Math.PI * 2);
    ctx.stroke();

    ctx.beginPath();
    ctx.fillStyle = bombMarker.isDefused ? "rgba(97, 215, 132, 0.92)" : "rgba(239, 115, 115, 0.96)";
    ctx.arc(centerX, centerY, size * 0.62, 0, Math.PI * 2);
    ctx.fill();
    drawC4Icon(ctx, centerX, centerY, Math.max(10, size * 0.86));
  }
  ctx.restore();
}

const GRENADE_STYLES = {
  smoke:     { fill: "rgba(140, 180, 220, 0.55)", stroke: "rgba(180, 210, 240, 0.85)", centerTimer: true, opacity: .5, radius: .028, min: 12 },
  inferno:   { fill: "rgba(255, 120, 40, 0.45)",  stroke: "rgba(255, 160, 60, 0.85)",  label: "Fire", opacity: .55, radius: .022, min: 10 },
  decoy:     { fill: "rgba(200, 200, 80, 0.45)",  stroke: "rgba(220, 220, 100, 0.85)", label: WEAPON_LABELS.decoy },
  explosive: { fill: "rgba(255, 80, 80, 0.45)",   stroke: "rgba(255, 120, 100, 0.85)", label: WEAPON_LABELS.hegrenade },
};

function createMarkerImage() {
  if (typeof OffscreenCanvas === "function") return new OffscreenCanvas(1, 1);
  return document.createElement("canvas");
}

function grenadeCaption(index, style, tenths, dpr, compact = false) {
  const cached = S.grenadeCaptions[index];
  if (cached && cached.style === style && cached.tenths === tenths && cached.dpr === dpr &&
      cached.compact === compact) return cached.image;
  const image = cached?.image || createMarkerImage();
  const ctx = image.getContext("2d", { willReadFrequently: true });
  const font = style.centerTimer ? '700 12px "Segoe UI", sans-serif' : '600 11px "Segoe UI", sans-serif';
  const time = (tenths / 10).toFixed(1);
  const text = style.centerTimer ? time + (compact ? "" : "s") : style.label + " " + time + "s";
  ctx.font = font;
  const w = Math.ceil((ctx.measureText(text).width + 6) * dpr);
  const h = Math.ceil((style.centerTimer ? 18 : 16) * dpr);
  if (image.width !== w) image.width = w;
  if (image.height !== h) image.height = h;
  ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
  ctx.clearRect(0, 0, w / dpr, h / dpr);
  ctx.font = font;
  ctx.textAlign = "center";
  ctx.textBaseline = "middle";
  const cx = w / dpr / 2;
  let cy = h / dpr / 2;
  if (style.centerTimer) {
    ctx.shadowColor = "transparent";
    // Center the visible digits, independent of the font's line height.
    const metrics = ctx.measureText(text);
    if (Number.isFinite(metrics.actualBoundingBoxAscent + metrics.actualBoundingBoxDescent)) {
      cy += (metrics.actualBoundingBoxAscent - metrics.actualBoundingBoxDescent) / 2;
    }
  } else {
    ctx.shadowColor = "#000";
    ctx.shadowBlur = 2 * dpr;
    ctx.shadowOffsetY = dpr;
  }
  ctx.fillStyle = "#f8f9fc";
  ctx.fillText(text, cx, cy);
  S.grenadeCaptions[index] = { image, style, tenths, dpr, compact };
  return image;
}

function placeGrenadeCaption(x, y, radius, width, height, viewWidth, viewHeight, placed) {
  if (width + 4 > viewWidth || height + 4 > viewHeight) return null;
  const rect = { x: clamp(x - width / 2, 2, viewWidth - width - 2), y: 0, width, height };
  for (let side = 1; side >= -1; side -= 2) {
    rect.y = side > 0 ? y + radius + 1 : y - radius - height - 1;
    while (rect.y >= 2 && rect.y + height <= viewHeight - 2) {
      const hit = placed.find(other => rectsOverlap(rect, other, 2));
      if (!hit) return rect;
      rect.y = side > 0 ? hit.y + hit.height + 3 : hit.y - height - 3;
    }
  }
  return null;
}

function drawWorldGrenades(ctx, payload, mapData, overlayWidth, overlayHeight, dpr = 1) {
  const grenades = payload?.m_world_grenades;
  if (!Array.isArray(grenades) || !grenades.length) {
    S.grenadeCaptions.length = 0;
    return;
  }
  const captions = [];
  ctx.save();
  for (const g of grenades) {
    if (!g || !Object.hasOwn(GRENADE_STYLES, g.type)) continue;
    const style = GRENADE_STYLES[g.type];
    const pos = getRadarPosition(mapData, g.position);
    if (pos.invalid || pos.x < -.05 || pos.x > 1.05 || pos.y < -.05 || pos.y > 1.05) continue;
    const { x, y } = projectRadarPoint(overlayWidth * pos.x, overlayHeight * pos.y, overlayWidth, overlayHeight);
    const radius = style.radius ? Math.max(style.min, overlayWidth * style.radius) : Math.max(5, overlayWidth * .008);
    if (x < -radius || y < -radius || x > overlayWidth + radius || y > overlayHeight + radius) continue;

    ctx.beginPath();
    if (style.radius) {
      ctx.arc(x, y, radius, 0, Math.PI * 2);
    } else {
      ctx.moveTo(x, y - radius);
      ctx.lineTo(x + radius, y);
      ctx.lineTo(x, y + radius);
      ctx.lineTo(x - radius, y);
      ctx.closePath();
    }
    ctx.globalAlpha = style.opacity ?? .85;
    ctx.fillStyle = style.fill;
    ctx.fill();
    ctx.strokeStyle = style.stroke;
    ctx.lineWidth = style.radius ? 1.5 : 1.2;
    ctx.stroke();

    const life = Number(g.life);
    if (!Number.isFinite(life) || life <= .1 || x < 0 || y < 0 || x > overlayWidth || y > overlayHeight) continue;
    const image = grenadeCaption(captions.length, style, Math.round(life * 10), dpr, !!style.centerTimer && radius < 18);
    if (style.centerTimer) {
      // Use the circle's projected center even when the camera is rotated.
      const scale = Math.min(1 / dpr, 2 * radius / image.width);
      const width = image.width * scale, height = image.height * scale;
      captions.push({ image, x: x - width / 2, y: y - height / 2, width, height, centered: true });
      continue;
    }
    const rect = placeGrenadeCaption(x, y, radius, image.width / dpr, image.height / dpr,
      overlayWidth, overlayHeight, captions);
    if (rect) {
      rect.image = image;
      captions.push(rect);
    }
  }
  S.grenadeCaptions.length = captions.length;
  ctx.globalAlpha = 1;
  for (const rect of captions) {
    if (rect.centered) continue;
    ctx.drawImage(rect.image, Math.round(rect.x * dpr) / dpr, Math.round(rect.y * dpr) / dpr, rect.width, rect.height);
  }
  ctx.restore();
  return captions;
}

function drawSmokeTimers(ctx, captions) {
  if (!captions) return;
  for (const rect of captions) {
    if (rect.centered) ctx.drawImage(rect.image, rect.x, rect.y, rect.width, rect.height);
  }
}

function drawOverlayCanvas() {
  const payload = S.renderPayload || S.payload;
  const mapData = payload && S.mapDataCache.get(payload.m_map);
  if (!payload || !mapData || !el.mapImage.complete) {
    S.grenadeCaptions.length = 0;
    return;
  }

  const metrics = clearOverlay();
  if (!metrics) return;

  const ctx = metrics.ctx;
  const overlayWidth = metrics.width;
  const overlayHeight = metrics.height;
  const markerSize = getMarkerSize(overlayWidth);

  updateRadarCamera(payload, mapData, overlayWidth, overlayHeight, performance.now());

  
  const visibleMarkers = S._visibleBuf || (S._visibleBuf = []);
  visibleMarkers.length = 0;
  for (const entry of S.markers.values()) {
    if (entry.state.active && entry.state.renderX !== null) {
      const projected = projectRadarMarker(entry, markerSize, overlayWidth, overlayHeight);
      const x = projected.state.renderX, y = projected.state.renderY;
      if (x >= -markerSize && y >= -markerSize && x <= overlayWidth && y <= overlayHeight)
        visibleMarkers.push(projected);
    }
  }

  
  const grenadeCaptions = drawWorldGrenades(ctx, payload, mapData, overlayWidth, overlayHeight, metrics.dpr);

  if (S.bombMarker && S.bombMarker.state.active && S.bombMarker.isDropped) {
    drawBombMarker(ctx, projectRadarMarker(S.bombMarker, S.bombMarker.size, overlayWidth, overlayHeight));
  }

  for (let i = 0; i < visibleMarkers.length; ++i) {
    drawMarkerCone(ctx, visibleMarkers[i], markerSize);
  }

  for (let i = 0; i < visibleMarkers.length; ++i) {
    drawPlayerMarker(ctx, visibleMarkers[i], markerSize, grenadeCaptions);
  }

  // A death marker inside the smoke must not cover the digits.
  drawSmokeTimers(ctx, grenadeCaptions);
  drawLabels(ctx, buildLabelLayout(ctx, visibleMarkers, markerSize, overlayWidth, overlayHeight, grenadeCaptions));

  if (S.bombMarker && S.bombMarker.state.active && !S.bombMarker.isDropped) {
    drawBombMarker(ctx, projectRadarMarker(S.bombMarker, S.bombMarker.size, overlayWidth, overlayHeight));
  }
}

function smoothMarkerState(state, x, y, rotation, opacity, markerSize, isDead) {
  const now = performance.now();
  const hasRender =
    state.active &&
    Number.isFinite(state.renderX) &&
    Number.isFinite(state.renderY) &&
    Number.isFinite(state.renderRotation);
  const dtMs = hasRender && state.lastUpdateTime > 0 ? clamp(now - state.lastUpdateTime, 1, 80) : 16;
  const distance = hasRender ? Math.hypot(x - state.renderX, y - state.renderY) : Infinity;
  const snapDistance = Math.max(markerSize * 1.9, 42);

  if (!hasRender || isDead || distance > snapDistance) {
    state.renderX = x;
    state.renderY = y;
    state.renderRotation = rotation;
    state.renderOpacity = opacity;
    return;
  }

  const smoothingMs = IS_MOBILE_CLIENT ? 84 : (IS_PRIVATE_OR_LOCAL_HOST ? 46 : 76);
  const alpha = 1 - Math.exp(-dtMs / smoothingMs);
  state.renderX = lerp(state.renderX, x, alpha);
  state.renderY = lerp(state.renderY, y, alpha);
  state.renderRotation += shortestAngleDelta(state.renderRotation, rotation) * (1 - Math.exp(-dtMs * 1.15 / smoothingMs));
  state.renderOpacity = lerp(Number.isFinite(state.renderOpacity) ? state.renderOpacity : opacity, opacity, 1 - Math.exp(-dtMs * 1.3 / smoothingMs));
}

function updateMarker(entry, player, mapData, localTeam, markerSize, overlayWidth, overlayHeight) {
  if (entry.identity !== player.m_identity || entry.team !== player.m_team ||
      (entry.isDead && !player.m_is_dead)) {
    entry.state.active = false;
    S.lastKnownPositions.delete(player.m_idx);
  }
  entry.identity = player.m_identity;
  entry.team = player.m_team;
  const currentPosition = getRadarPosition(mapData, player.m_position);
  const inBounds = !currentPosition.invalid &&
    currentPosition.x >= -0.05 && currentPosition.x <= 1.05 &&
    currentPosition.y >= -0.05 && currentPosition.y <= 1.05;

  if (inBounds) {
    S.lastKnownPositions.set(player.m_idx, {
      x: clamp(currentPosition.x, 0, 1),
      y: clamp(currentPosition.y, 0, 1)
    });
  }

  const effectivePosition = player.m_is_dead
    ? (S.lastKnownPositions.get(player.m_idx) || currentPosition)
    : currentPosition;

  if (!effectivePosition || effectivePosition.invalid) {
    entry.state.active = false;
    return;
  }

  const x = overlayWidth * clamp(effectivePosition.x, 0, 1) - markerSize * 0.5;
  const y = overlayHeight * clamp(effectivePosition.y, 0, 1) - markerSize * 0.5;
  const color = getPlayerColor(player, localTeam);
  const rotation = Number.isFinite(player?._wrRotation)
    ? Number(player._wrRotation)
    : (90 - Number(player.m_eye_angle || 0));
  const label = normalizeDisplayText(player.m_name);

  entry.label = label;
  entry.color = color;
  entry.isLocal = !!player.m_is_local;
  entry.isDead = !!player.m_is_dead;
  entry.hasBomb = !!player.m_has_bomb && !player.m_is_dead;
  entry.showLabel = !player.m_is_local && !!label && shouldShowName(player, localTeam);
  entry.showCone = S.settings.showViewCones && !player.m_is_dead;

  entry.state.targetX = x;
  entry.state.targetY = y;
  entry.state.targetRotation = rotation;
  entry.state.targetOpacity = player.m_is_dead ? 0.84 : 1;
  smoothMarkerState(entry.state, x, y, rotation, entry.state.targetOpacity, markerSize, !!player.m_is_dead);
  entry.state.active = true;
  entry.state.lastUpdateTime = performance.now();
  entry.state.velocityX = 0;
  entry.state.velocityY = 0;
  entry.state.heldMissing = false;
  entry.state.missedSince = 0;
}

function shouldHoldMissingMarker(entry, payload, now) {
  if (payload?.m_scene_state === "idle" || payload?.m_scene_state === "stale" ||
      (payload?.m_source_state && payload.m_source_state !== "live")) return false;
  if (!entry || !entry.state.active || entry.state.lastUpdateTime <= 0) return false;
  if (!Number.isFinite(now) || (now - entry.state.lastUpdateTime) > MARKER_VISUAL_HOLD_MS) return false;

  const mapName = String(payload?.m_map || S.currentMap || "");
  if (!mapName || mapName === "unknown") return false;

  return payloadHasLiveEntities(payload) || shouldRetainVisualsOnInvalidFrame();
}

function hideUnusedMarkers(usedKeys, payload = S.renderPayload || S.payload) {
  const now = performance.now();
  for (const [key, entry] of S.markers.entries()) {
    if (usedKeys.has(key)) {
      entry.state.heldMissing = false;
      entry.state.missedSince = 0;
      continue;
    }
    if (shouldHoldMissingMarker(entry, payload, now)) {
      entry.state.heldMissing = true;
      if (entry.state.missedSince <= 0) {
        entry.state.missedSince = now;
      }
      entry.state.targetOpacity = MARKER_VISUAL_HOLD_OPACITY;
      entry.state.renderOpacity = Math.min(entry.state.renderOpacity || 1, MARKER_VISUAL_HOLD_OPACITY);
      continue;
    }
    entry.state.active = false;
    entry.state.heldMissing = false;
    entry.state.missedSince = 0;
  }
}

function updateBombMarker(bomb, mapData, overlayWidth, overlayHeight, mapName) {
  const marker = ensureBombMarker();
  const isActive = !!bomb && (!!bomb.m_is_planted || !!bomb.m_is_dropped);
  const position = bomb ? getRadarPosition(mapData, bomb.m_position) : { invalid: true };
  const validPosition = !position.invalid &&
    position.x >= -0.05 && position.x <= 1.05 &&
    position.y >= -0.05 && position.y <= 1.05;
  const isDropped = !!bomb?.m_is_dropped && !bomb?.m_is_planted;
  const modeKey = isDropped ? "dropped" : (!!bomb?.m_is_planted ? "planted" : "inactive");
  const nowMs = performance.now();

  if (isActive && validPosition) {
    S.lastKnownBombPosition = {
      x: clamp(position.x, 0, 1),
      y: clamp(position.y, 0, 1)
    };
    S.lastKnownBombPositionAt = nowMs;
    S.lastKnownBombMode = modeKey;
    S.lastKnownBombMap = String(mapName || "");
  }

  const fallbackTtlMs = isDropped ? 180 : 650;
  const canReuseLastKnown =
    !validPosition &&
    !!S.lastKnownBombPosition &&
    S.lastKnownBombMode === modeKey &&
    S.lastKnownBombMap === String(mapName || "") &&
    S.lastKnownBombPositionAt > 0 &&
    (nowMs - S.lastKnownBombPositionAt) <= fallbackTtlMs;
  const effectivePosition = validPosition ? position : (canReuseLastKnown ? S.lastKnownBombPosition : null);
  if (!isActive || !effectivePosition) {
    marker.state.active = false;
    if (!isActive) {
      S.lastKnownBombPosition = null;
      S.lastKnownBombPositionAt = 0;
      S.lastKnownBombMode = "";
      S.lastKnownBombMap = String(mapName || "");
    }
    return;
  }

  const size = getBombMarkerSize(overlayWidth, isDropped);
  marker.size = size;
  marker.color = bomb.m_is_defused ? "#61d784" : (bomb.m_is_planted ? "#ef7373" : "#d88a32");
  marker.isDropped = isDropped;
  marker.isPlanted = !!bomb.m_is_planted;
  marker.isDefused = !!bomb.m_is_defused;
  marker.state.active = true;
  marker.state.targetX = overlayWidth * clamp(effectivePosition.x, 0, 1) - size * 0.5;
  marker.state.targetY = overlayHeight * clamp(effectivePosition.y, 0, 1) - size * 0.5;
  marker.state.targetOpacity = isDropped ? 0.82 : 0.96;
  marker.state.renderX = marker.state.targetX;
  marker.state.renderY = marker.state.targetY;
  marker.state.renderOpacity = marker.state.targetOpacity;
}

function updateBombStatus(bomb) {
  const isLiveTimer = !!bomb && !!bomb.m_is_planted && (!!bomb.m_is_ticking || !!bomb.m_is_defusing) && !bomb.m_is_defused;
  if (!isLiveTimer && !S.bombUi.active && el.bombStatus.classList.contains("hidden")) return;
  const now = performance.now();
  const timerLength = clamp(Number(bomb?.m_timer_length || 40), 5, 90);
  const defuseLength = clamp(Number(bomb?.m_defuse_length || 10), 1, 15);
  const rawBlow = Number(bomb?.m_blow_time || 0);
  const rawDefuse = Number(bomb?.m_defuse_time || 0);
  const blowValid = Number.isFinite(rawBlow) && rawBlow > 0.05 && rawBlow <= timerLength + 2.0;
  const defuseValid = Number.isFinite(rawDefuse) && rawDefuse > 0.05 && rawDefuse <= defuseLength + 2.0;
  const dt = S.bombUi.lastUpdateAt > 0 ? clamp((now - S.bombUi.lastUpdateAt) / 1000, 0, 0.25) : 0;

  if (isLiveTimer && blowValid && rawBlow > 5.0) {
    S.bombTimerSuppressUntil = 0;
  }

  if (isLiveTimer && now >= S.bombTimerSuppressUntil) {
    S.bombUi.bombTotal = timerLength;
    if (!S.bombUi.active || S.bombUi.bombLeft <= 0) {
      S.bombUi.bombLeft = blowValid ? rawBlow : timerLength;
    } else {
      S.bombUi.bombLeft = Math.max(0, S.bombUi.bombLeft - dt);
      if (blowValid && Math.abs(rawBlow - S.bombUi.bombLeft) > 0.5) {
        S.bombUi.bombLeft = rawBlow;
      }
    }

    if (bomb.m_is_defusing) {
      S.bombUi.defuseTotal = defuseLength;
      if (!S.bombUi.defusing || S.bombUi.defuseLeft <= 0) {
        S.bombUi.defuseLeft = defuseValid ? rawDefuse : defuseLength;
      } else {
        S.bombUi.defuseLeft = Math.max(0, S.bombUi.defuseLeft - dt);
        if (defuseValid && Math.abs(rawDefuse - S.bombUi.defuseLeft) > 0.4) {
          S.bombUi.defuseLeft = rawDefuse;
        }
      }
      S.bombUi.defusing = true;
    } else {
      S.bombUi.defusing = false;
      S.bombUi.defuseLeft = 0;
    }

    S.bombUi.active = true;
    S.bombUi.lastUpdateAt = now;
  } else if (!isLiveTimer) {
    S.bombUi.active = false;
    S.bombUi.defusing = false;
    S.bombUi.bombLeft = 0;
    S.bombUi.defuseLeft = 0;
    S.bombUi.lastUpdateAt = now;
  }

  const blow = S.bombUi.active ? S.bombUi.bombLeft : 0;
  const showTimer = isLiveTimer && blow > 0.05 && now >= S.bombTimerSuppressUntil;

  if (isLiveTimer && S.bombUi.active && blow <= 0.05) {
    S.bombTimerSuppressUntil = now + 1750;
  }

  if (!showTimer) {
    el.bombStatus.classList.add("hidden");
    return;
  }

  if (el.bombStatus.classList.contains("hidden")) el.bombStatus.classList.remove("hidden");

  const defuse = S.bombUi.defusing ? S.bombUi.defuseLeft : 0;
  const bombFrac = clamp(blow / timerLength, 0, 1);
  const showDefuse = !!bomb?.m_is_defusing && defuse > 0.05;
  const defuseFrac = showDefuse ? clamp(defuse / defuseLength, 0, 1) : 0;
  const defuseCanFinish = showDefuse && defuse <= blow;

  el.bombStatus.classList.toggle("is-critical", blow <= 10);
  el.bombStatus.classList.toggle("is-defuse-safe", !!defuseCanFinish);
  el.bombStatus.classList.toggle("is-defuse-late", showDefuse && !defuseCanFinish);
  const timer = blow.toFixed(1) + "s";
  if (el.bombTimeLeft.textContent !== timer) el.bombTimeLeft.textContent = timer;
  el.bombTimeProgress.style.transform = "scaleX(" + bombFrac.toFixed(4) + ")";
  el.defuseTimerRow.classList.toggle("hidden", !showDefuse);
  if (showDefuse) {
    const remaining = defuse.toFixed(1) + "s";
    if (el.defuseTimeLeft.textContent !== remaining) el.defuseTimeLeft.textContent = remaining;
    el.defuseTimeProgress.style.transform = "scaleX(" + defuseFrac.toFixed(4) + ")";
  }
}

function renderOverlay(payload = S.renderPayload || S.payload) {
  const mapData = payload && S.mapDataCache.get(payload.m_map);
  const players = payload && Array.isArray(payload.m_players) ? payload.m_players : [];

  if (!payload || !mapData || !el.mapImage.complete) {
    if (!shouldRetainVisualsOnInvalidFrame()) {
      hideUnusedMarkers(new Set());
      if (S.bombMarker) {
        S.bombMarker.state.active = false;
      }
    }
    return;
  }

  const metrics = getOverlayMetrics();
  if (!metrics) return;

  const overlayWidth = metrics.width;
  const overlayHeight = metrics.height;
  const markerSize = getMarkerSize(overlayWidth);
  const used = S._usedKeys || (S._usedKeys = new Set());
  used.clear();

  for (const player of players) {
    if (!shouldShowOnRadar(player, payload.m_local_team)) continue;
    const key = String(player.m_idx);
    const marker = ensureMarker(key);
    updateMarker(marker, player, mapData, payload.m_local_team, markerSize, overlayWidth, overlayHeight);
    used.add(key);
  }

  hideUnusedMarkers(used, payload);
  updateBombMarker(payload.m_bomb, mapData, overlayWidth, overlayHeight, payload.m_map);
  
}

function render() {
  const payload = S.renderPayload || S.payload;
  const players = payload && Array.isArray(payload.m_players) ? payload.m_players : [];
  const localTeam = payload ? Number(payload.m_local_team || 0) : 0;

  syncFollowPlayers(players);

  if (!IS_ONLY_RADAR) {
    const tPlayers = [], ctPlayers = [];
    let aliveT = 0, aliveCt = 0;
    // Count from the latest roster even if positional interpolation omitted a player.
    for (const player of S.payload?.m_players ?? players) {
      const team = Number(player.m_team);
      if (team === TEAM_T) {
        tPlayers.push(player);
        if (isRosterPlayerAlive(player)) ++aliveT;
      } else if (team === TEAM_CT) {
        ctPlayers.push(player);
        if (isRosterPlayerAlive(player)) ++aliveCt;
      }
    }
    const tCount = String(aliveT), ctCount = String(aliveCt);
    if (el.terroristCount.textContent !== tCount) el.terroristCount.textContent = tCount;
    if (el.counterTerroristCount.textContent !== ctCount) el.counterTerroristCount.textContent = ctCount;
    renderRoster(el.terroristList, "t", tPlayers, localTeam, tr("No terrorists"));
    renderRoster(el.counterTerroristList, "ct", ctPlayers, localTeam, tr("No counter-terrorists"));
  }

  const hasVisiblePlayer = players.some(player => shouldShowOnRadar(player, localTeam));
  if (!hasVisiblePlayer) {
    const message = tr(players.length ? "Filters hide every entity" : "Waiting for live entities");
    if (el.radarMessage.textContent !== message) el.radarMessage.textContent = message;
  }
  el.radarMessage.classList.toggle("hidden", hasVisiblePlayer);
}

function animateScene(timestamp) {
  if (document.hidden) {
    S.animationHandle = window.requestAnimationFrame(animateScene);
    return;
  }
  if (!S.animationClock) {
    S.animationClock = timestamp;
  }
  S.animationClock = timestamp;
  S.renderPayload = sampleRenderPayload(performance.now()) || S.payload;
  updateBombStatus(S.renderPayload ? S.renderPayload.m_bomb : null);
  renderOverlay(S.renderPayload);
  drawOverlayCanvas();
  S.animationHandle = window.requestAnimationFrame(animateScene);
}

function payloadHasLiveEntities(payload) {
  return !!payload && (
    (Array.isArray(payload.m_players) && payload.m_players.length > 0) ||
    !!(payload.m_bomb && (payload.m_bomb.m_is_planted || payload.m_bomb.m_is_dropped)) ||
    (Array.isArray(payload.m_world_grenades) && payload.m_world_grenades.length > 0)
  );
}

function lastStableMapName() {
  const currentMap = String(S.currentMap || "");
  if (currentMap && currentMap !== "unknown") return currentMap;
  const payloadMap = String(S.payload?.m_map || "");
  if (payloadMap && payloadMap !== "unknown") return payloadMap;
  return "";
}

function shouldRetainVisualsOnInvalidFrame() {
  const now = performance.now();
  return !!(
    S.currentMap &&
    S.currentMap !== "unknown" &&
    S.lastEntityPayloadAt > 0 &&
    Number.isFinite(now) &&
    (now - S.lastEntityPayloadAt) <= 5000
  );
}

function flushPendingPayload() {
  S.renderHandle = 0;
  const payload = sanitizePayload(S.pendingPayload);
  const arrivalNow = S.pendingPayloadAt > 0 ? S.pendingPayloadAt : performance.now();
  S.pendingPayload = null;
  S.pendingPayloadAt = 0;
  if (!payload || !payload.m_map || payload.m_map === "invalid") {
    return;
  }
  if (!isSnapshotNewer(payload, S.payload)) return;
  requestLanguage(payload.m_language);

  const sourceHasEntities = payloadHasLiveEntities(payload);
  const boundary = hasSceneBoundary(payload, S.payload);
  const inactive = payload.m_scene_state === "idle" || payload.m_scene_state === "stale" ||
    (payload.m_source_state && payload.m_source_state !== "live");
  if (boundary || inactive) clearSceneVisuals();
  applyPendingFollowSelection(payload);
  if (inactive) {
    payload.m_players = [];
    payload.m_bomb = null;
    payload.m_world_grenades = [];
  }
  if (!boundary && !inactive) bridgePlayerReadGap(payload, S.payload);
  const hasLiveEntities = payloadHasLiveEntities(payload);
  if (!boundary && !inactive && (hasLiveEntities || payload.m_scene_state === "active") &&
      (!payload.m_map || payload.m_map === "unknown")) {
    const stableMap = lastStableMapName();
    if (stableMap) {
      payload.m_map = stableMap;
    }
  }
  // Continuity is resolved per player at the source and per visual marker.
  // Do not discard an entire frame, including bomb/round changes, on a roster gap.

  const overview = payload.m_overview;
  if (overview && [overview.x, overview.y, overview.scale].every(Number.isFinite) &&
      overview.scale > 0.01 && overview.scale < 100 &&
      (payload.m_map === "aim_botz" || payload.m_map === "aim_custom" || payload.m_map.startsWith("dynamic_"))) {
    const previous = S.mapDataCache.get(payload.m_map);
    if (previous && (previous.x !== overview.x || previous.y !== overview.y || previous.scale !== overview.scale)) {
      clearSceneVisuals();
    }
    S.mapDataCache.set(payload.m_map, {x: overview.x, y: overview.y, scale: overview.scale, name: payload.m_map});
  }
  const hasMapData = S.mapDataCache.has(payload.m_map);
  S.lastPayloadAt = arrivalNow;
  updateMapAssets(payload.m_map);
  if (!inactive && (hasLiveEntities || payload.m_scene_state === "active")) {
    if (!ingestSnapshot(payload, arrivalNow)) return;
    if (sourceHasEntities) S.lastEntityPayloadAt = arrivalNow;
  } else if (!inactive && !boundary) {
    clearSceneVisuals();
  }

  
  if (payload.m_map !== "unknown" && !hasMapData) {
    ensureMapData(payload.m_map).then(() => {
      render();
    });
  }

  S.payload = payload;
  if (!S.renderPayload) {
    S.renderPayload = payload;
  }
  scheduleUiRender();
}

function schedulePayloadRender() {
  if (S.renderHandle) return;
  S.renderHandle = window.requestAnimationFrame(() => {
    flushPendingPayload();
  });
}

function queuePayload(payload) {
  const pending = S.pendingPayload;
  if (pending && payload && pending.v === 2 && payload.v === 2 &&
      (pending.sid || "") === (payload.sid || "") &&
      Number.isSafeInteger(pending.seq) && Number.isSafeInteger(payload.seq)) {
    const stateChanged = (payload.source_state || "live") !== (pending.source_state || "live");
    if (!stateChanged && (payload.seq <= pending.seq || payload.ts < pending.ts)) return;
  }
  S.pendingPayload = payload;
  S.pendingPayloadAt = performance.now();
  schedulePayloadRender();
}

async function primeStatus() {
  if (S.statusPrimed) return;
  try {
    const response = await fetch(apiUrl("./api/status", { t: Date.now() }), { cache: "no-store" });
    if (!response.ok) return;
    const status = await response.json();
    requestLanguage(status.language);
    const mapName = String(status.active_map || "");
    if (mapName && mapName !== "invalid") {
      updateMapAssets(mapName);
      await ensureMapData(mapName);
      S.statusPrimed = true;
      render();
    }
  } catch {
  }
}

function stopPolling() {
  S.pollGeneration = (S.pollGeneration || 0) + 1;
  if (S.pollAbort) {
    S.pollAbort.abort();
    S.pollAbort = null;
  }
  if (S.pollingTimer) {
    window.clearTimeout(S.pollingTimer);
    S.pollingTimer = 0;
  }
}

function stopEventStream() {
  if (!S.eventSource) return;
  try {
    S.eventSource.close();
  } catch {
  }
  S.eventSource = null;
}

function startEventStream() {
  stopPolling();
  stopEventStream();

  if (!("EventSource" in window)) {
    startPolling();
    return;
  }

  scheduleWebSocketRetry();
  S.currentTransport = "sse";

  let stream;
  try {
    stream = new EventSource(apiUrl("./api/stream", { pv: 2, t: Date.now() }));
  } catch {
    startPolling();
    return;
  }
  S.eventSource = stream;

  stream.addEventListener("snapshot", event => {
    if (S.eventSource !== stream) return;
    try {
      queuePayload(JSON.parse(event.data));
    } catch (e) {
      console.error("[WR] SSE parse error", e);
    }
  });

  stream.onerror = () => {
    if (S.eventSource !== stream) return;
    stopEventStream();
    S.pollingTimer = window.setTimeout(startPolling, 900);
  };
}

function scheduleWebSocketRetry() {
  if (S.wsRetryTimer || S.socket || !("WebSocket" in window)) return;
  const delay = Math.max(1000, S.reconnectDelay);
  S.wsRetryTimer = window.setTimeout(() => {
    S.wsRetryTimer = 0;
    connectWebSocket(true);
  }, delay);
}

function connectWebSocket(keepFallback = false) {
  if (!("WebSocket" in window)) {
    startEventStream();
    return;
  }

  if (S.socket) return;
  if (!keepFallback) {
    stopPolling();
    stopEventStream();
  }

  const socketUrl = new URL(apiUrl("./api/ws", { pv: 2, t: Date.now() }), window.location.href);
  socketUrl.protocol = window.location.protocol === "https:" ? "wss:" : "ws:";
  let socket;
  try {
    socket = new WebSocket(socketUrl.toString());
  } catch {
    if (keepFallback) scheduleWebSocketRetry();
    else startEventStream();
    return;
  }
  S.socket = socket;
  let confirmed = false;
  const timeout = window.setTimeout(() => {
    if (S.socket === socket && !confirmed) socket.close();
  }, 5000);

  socket.onmessage = event => {
    if (S.socket !== socket) return;
    try {
      const frame = JSON.parse(event.data);
      if (!frame || !(frame.v === 2 && Array.isArray(frame.p)) &&
          typeof frame.m_map !== "string") return;
      if (!confirmed) {
        confirmed = true;
        window.clearTimeout(timeout);
        stopPolling();
        stopEventStream();
        S.currentTransport = "websocket";
      }
      queuePayload(frame);
      S.reconnectDelay = 400;
    } catch (e) {
      console.error("[WR] WebSocket parse error", e);
    }
  };

  socket.onerror = () => {
  };

  socket.onclose = () => {
    window.clearTimeout(timeout);
    if (S.socket !== socket) return;
    S.socket = null;
    const delay = S.reconnectDelay;
    S.reconnectDelay = clamp(Math.round(delay * 1.5), 400, 5000);
    if (keepFallback && !confirmed) {
      scheduleWebSocketRetry();
      return;
    }
    S.pollingTimer = window.setTimeout(startEventStream, delay);
  };
}

function startPolling() {
  stopPolling();
  stopEventStream();
  S.currentTransport = "poll";
  const generation = S.pollGeneration;
  scheduleWebSocketRetry();
  const loop = async () => {
    let nextDelay = POLLING_FALLBACK_INTERVAL_MS;
    const controller = new AbortController();
    S.pollAbort = controller;
    const timeout = window.setTimeout(() => controller.abort(), 2500);
    try {
      const response = await fetch(apiUrl("./api/live", { pv: 2, t: Date.now() }), {
        cache: "no-store", signal: controller.signal
      });
      if (!response.ok) throw new Error("bad response");
      const frame = await response.json();
      if (generation !== S.pollGeneration) return;
      queuePayload(frame);
    } catch {
      if (generation !== S.pollGeneration) return;
      nextDelay = 1000;
    } finally {
      window.clearTimeout(timeout);
      if (S.pollAbort === controller) S.pollAbort = null;
    }
    S.pollingTimer = window.setTimeout(loop, nextDelay);
  };
  loop();
}

loadLanguageCatalog("zh-CN").catch(() => {});
bindUi();
render();
primeStatus();
connectWebSocket();
pingLoop();
S.animationHandle = window.requestAnimationFrame(animateScene);

document.addEventListener("visibilitychange", () => {
  if (!document.hidden) {
    resetSnapshotTimeline();
    S.renderPayload = S.payload;
    scheduleUiRender();
  }
});

window.addEventListener("beforeunload", () => {
  stopPolling();
  stopEventStream();
  if (S.wsRetryTimer) window.clearTimeout(S.wsRetryTimer);
  if (S.socket) {
    try {
      S.socket.onopen = null;
      S.socket.onmessage = null;
      S.socket.onerror = null;
      S.socket.onclose = null;
      S.socket.close();
    } catch {
    }
    S.socket = null;
  }
  if (S.uiRenderTimer) {
    window.clearTimeout(S.uiRenderTimer);
  }
  if (S.renderHandle) {
    window.cancelAnimationFrame(S.renderHandle);
  }
  if (S.animationHandle) {
    window.cancelAnimationFrame(S.animationHandle);
  }
});
