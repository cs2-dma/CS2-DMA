(() => {
  "use strict";

  const popover = document.getElementById("settings-popover");
  const toggle = document.getElementById("settings-toggle");
  if (!popover || !toggle || document.body.classList.contains("only-radar")) return;
  const radar = popover.querySelector(".settings-popover__rows");

  const icons = {
    sliders: "M3 6h4m4 0h10M3 12h10m4 0h4M3 18h3m4 0h11M9 4v4m6 2v4m-7 2v4",
    globe: "M21 12a9 9 0 1 1-18 0 9 9 0 1 1 18 0M3 12h18M12 3c-5 5-5 13 0 18 5-5 5-13 0-18Z",
    user: "M6 20v-2c0-5 12-5 12 0v2M16 8a4 4 0 1 1-8 0 4 4 0 0 1 8 0",
    menu: "M4 5h16a1 1 0 0 1 1 1v12a1 1 0 0 1-1 1H4a1 1 0 0 1-1-1V6a1 1 0 0 1 1-1ZM9 5v14",
    expand: "m8 9 4-4 4 4m-8 6 4 4 4-4",
    close: "M5 5l14 14M19 5 5 19",
    gear: "M9 4l1-2h4l1 2 2 1 2-1 2 4-2 2v4l2 2-2 4-2-1-2 1-1 2h-4l-1-2-2-1-2 1-2-4 2-2v-4L3 8l2-4 2 1z M15 12a3 3 0 1 1-6 0 3 3 0 1 1 6 0",
    eye: "M2 12Q12-3 22 12 12 27 2 12ZM15 12a3 3 0 1 1-6 0 3 3 0 1 1 6 0",
    layers: "M2 7l10-5 10 5-10 5zM2 12l10 5 10-5M2 17l10 5 10-5",
    target: "M20 12a8 8 0 1 1-16 0 8 8 0 1 1 16 0M12 1v6m0 10v6M1 12h6m10 0h6",
    radar: "M21 12a9 9 0 1 1-9-9M17 12a5 5 0 1 1-5-5M12 12l8-8",
    screen: "M3 4h18v13H3zM12 17v4m-4 0h8",
    box: "M3 7l9-5 9 5v10l-9 5-9-5zM3 7l9 5 9-5m-9 5v10",
    heart: "M3 13C-3 2 8 0 12 7c4-7 15-5 9 6l-9 8zM5 12h4l2-3 3 6 1-3h4",
    shield: "M12 2l8 3v7q0 7-8 10-8-3-8-10V5z",
    flag: "M5 22V3q4-2 7 0t7 0v10q-4 2-7 0t-7 0",
    clock: "M20 14a8 8 0 1 1-16 0 8 8 0 1 1 16 0M9 2h6m-3 0v4m0 8 3-4",
    bone: "M12 6a2 2 0 1 1 0-4 2 2 0 1 1 0 4M4 7l8 3 8-3M12 10v4l-5 8m10 0-5-8",
    line: "M3 7l4-4 14 14-4 4ZM7 11l2-2m2 6 2-2",
    corners: "M3 8V3h5m8 0h5v5m0 8v5h-5m-8 0H3v-5",
    tool: "M20 9a6 6 0 0 1-7 6l-7 7-4-4 7-7a6 6 0 0 1 7-8l-4 4 4 4 4-4z",
    search: "M16 10a6 6 0 1 1-12 0 6 6 0 0 1 12 0m-2 5 6 6",
    chevron: "m6 9 6 6 6-6"
  };
  const icon = name => `<svg aria-hidden="true" viewBox="0 0 24 24"><path d="${icons[name]}"/></svg>`;
  const t = label => `<span data-caption>${label}</span>`;
  const line = (name, control) => `<label class="wm-row">${t(name)}${control}</label>`;
  const check = (name, key) => line(name, `<input type="checkbox" role="switch" data-value="${key}">`);
  const range = (name, key, min, max, scale = 10, unit = "%") => line(name, `<span class="wm-slider">
    <input type="range" min="${min}" max="${max}" data-value="${key}" data-scale="${scale}" data-unit="${unit}"><output></output></span>`);
  const read = (name, id) => `<div class="wm-row">${t(name)}<span class="wm-value" id="wm-${id}"></span></div>`;
  function keyName(key) {
    if (key >= 112 && key <= 135) return "F" + (key - 111);
    if ((key >= 48 && key <= 57) || (key >= 65 && key <= 90)) return String.fromCharCode(key);
    return ({1:"Mouse 1",2:"Mouse 2",4:"Mouse 3",5:"Mouse 4",6:"Mouse 5",8:"Backspace",9:"Tab",
      13:"Enter",16:"Shift",17:"Ctrl",18:"Alt",19:"Pause",20:"Caps Lock",27:"Esc",32:"Space",33:"PgUp",
      34:"PgDn",35:"End",36:"Home",37:"Left",38:"Up",39:"Right",40:"Down",45:"Insert",46:"Delete"})[key] || "VK " + key;
  }
  const shortcuts = [[65,90],[48,57],[112,123]].flatMap(([start,end]) =>
    Array.from({length:end-start+1},(_,i)=>i+start));
  const shortcut = (label,key,defaultKey,resetLabel) => `<div class="wm-shortcut">
    <label class="wm-row">${t(label)}<select data-value="${key}" data-shortcut>
      ${shortcuts.map(n=>`<option value="${n}">${keyName(n)}</option>`).join("")}
    </select></label>
    <button type="button" data-reset-key="${key}" value="${defaultKey}" aria-label="${resetLabel}" title="${resetLabel}">↺</button>
    </div>`;

  const pages = {
    general:["General","sliders"], profiles:["Profiles","user"],
    esp:["ESP","corners"], radar:["Radar","radar"], world:["World","globe"],
    webradar:["WEBRadar","layers"], target:["Target","target"], input:["Input Device","tool"]
  };
  const pageButton = key => `<button type="button" data-page="${key}">${icon(pages[key][1])}${t(pages[key][0])}</button>`;
  const group = (label, image, keys) => `<div class="wm-group">
    <button type="button" aria-expanded="true">${icon(image)}${t(label)}${icon("chevron")}</button>
    <div class="wm-children">${keys.map(pageButton).join("")}</div>
  </div>`;
  const rgb = (label, key) => line(label, `<input data-value="${key}" type="color">`);
  const choice = (label,key,options) => line(label, `<select data-value="${key}">${options.map((name,i)=>
    `<option value="${i}" data-caption>${name}</option>`).join("")}</select>`);
  const px = (label, key, min = 0, max = 24, scale = 1) => range(label, key, min, max, scale, " px");
  const weight = key => px("Thickness", key, 5, 40, 10);
  const bar = key => choice("Color Mode",key+"Mode",["Dynamic","Solid","Gradient"]) +
    rgb("Accent Color",key+"Color") + rgb("Low Color",key+"Low") +
    choice("Position",key+"Side",["Left","Right","Top","Bottom"]) +
    px("Bar width",key+"Width",10,80,10) +
    choice("Values",key+"Values",["Always","When not full","Off"]) +
    (key === "health" ? check("Damage trail","healthTrail") : choice("Display","armorStyle",["Bar","Shield + value"]));
  const flags = [["Name","name"], ["Distance","distance"], ["Blind","blind"], ["Scoped","scoped"],
    ["Defusing","defuse"], ["Kit","kit"], ["Money","money"]];
  const panels = {
    esp:[
      ["esp","Enable ESP","radar"], ["preview","ESP Preview","screen"],
      ["box","ESP Box","box",rgb("Color","boxColor")+choice("Box Style","boxStyle",["Corners","Full","Dashed"])+
        range("Corner Length","cornerLength",10,45,1)+weight("boxWidth")],
      ["bones","Skeleton","bone",rgb("Color","boneColor")+check("Show Dots","showDots")+
        check("Head circle","headCircle")+range("Head circle scale","headScale",5,20,10,"×")+weight("boneWidth")],
      ["health","Health Bar","heart",bar("health")],
      ["team","Show Teammates","user",t("Uses the same ESP options as enemies.")],
      ["armor","Armor Bar","shield",bar("armor")],
      ["flags","Player Flags","flag",`<div>${flags.map(([label,key]) =>
        `<div class="wm-flag">${rgb(label,key+"Color")}${px("Text Size",key+"Size")}</div>`).join("")}</div>
        <div>${check("Compact money","compactMoney")}${choice("Status display","flagsStyle",["Text","Icons","Icons + text"])}
        ${choice("Status position","flagsSide",["Left","Right"])}
        ${choice("Name position","nameSide",["Top","Bottom","Left","Right"])}
        ${px("Name max width","nameMaxWidth",50,300)}${range("Status limit","flagsLimit",1,7,1,"")}</div>`],
      ["visibility","Visibility Colors","eye",rgb("Visible","visibleColor")+rgb("Occluded","hiddenColor")+rgb("Unknown","unknownColor")],
      ["weapon","Weapon Label","target",rgb("Label Text","textColor")+px("Text Size","textSize")+
        rgb("Icon Weapon","iconColor")+px("Icon Size","iconSize",10,30)+rgb("Weapon Ammo","ammoColor")+px("Ammo Size","ammoSize")],
      ["bomb","Bomb ESP","clock",rgb("Color","bombColor")+px("Text Size","bombSize")],
      ["lines","Snap Lines","line",rgb("Color","lineColor")+weight("lineWidth")],
      ["arrows","Screen Arrows","corners",rgb("Color","arrowColor")+px("Arrow Size","arrowSize",6,36)]
    ],
    world:[
      ["world","World ESP","globe",rgb("Color","worldColor")+rgb("Smoke Timer","smokeColor")+rgb("Molotov Timer","fireColor")],
      ["items","Dropped Items","screen",rgb("Color","itemColor")],
      ["helper","Grenade Helper","target",rgb("Circle Color","helperColor")+rgb("Text Color","helperText")]
    ],
    target:[
      ["target","Enable Target","target"], ["ring","FOV circle","radar",rgb("Color","ringColor")],
      ["aim","Aim assistance","target"], ["trigger","Triggerbot","clock"]
    ]
  };
  function featureRow([id,label,image,content]) {
    const caption = icon(image) + t(label);
    const gear = `type="button" data-gear="${id}" aria-label="${label}" aria-haspopup="dialog"`;
    return `<div class="wm-feature">
      <label>${caption}<input type="checkbox" role="switch" data-value="${id}"></label>
      ${content ? `<button ${gear}>${icon("gear")}</button>` : ""}
    </div>`;
  }
  const featurePage = key => `<section class="wm-card wm-features" id="wm-${key}" hidden>
    <div class="wm-grid">${panels[key].map(featureRow).join("")}</div>
    </section>`;
  const settingsPanels = Object.values(panels).flat().filter(row=>row[3]).map(([id,label,,content]) =>
    `<section data-panel="${id}" hidden><h3>${t(label)}</h3><div>${content}</div></section>`).join("");
  const launch = document.createElement("button");
  launch.type = "button";
  launch.className = "topbar-button wm-launch";
  launch.setAttribute("aria-label", "WebMenu");
  launch.setAttribute("aria-haspopup", "dialog");
  launch.innerHTML = icon("menu") + "<span>WebMenu</span>";
  toggle.before(launch);
  const dialog = document.createElement("dialog");
  dialog.className = "wm";
  dialog.setAttribute("aria-label", "KevqDMA WebMenu");
  dialog.innerHTML = `
    <div class="wm-layout">
      <aside class="wm-rail">
        <button class="wm-brand" type="button" aria-expanded="true" aria-label="KevqDMA">
          <span class="wm-logo">&gt;_</span><strong>KevqDMA</strong><small id="wm-version"></small>${icon("expand")}
        </button>
        <nav>
          ${pageButton("general")}${pageButton("profiles")}
          ${group("Visuals","eye",["esp","radar","world"])}
          ${group("Features","layers",["webradar","target"])}
          ${pageButton("input")}
        </nav>
        <button type="button" class="wm-profile" hidden aria-label="Active Profile" data-i18n-aria-label="Active Profile">
          <span>${icon("user")}</span><div><strong id="wm-profile"></strong>${t("Active Profile")}</div>${icon("gear")}
        </button>
      </aside>
      <section class="wm-main">
        <header>
          <h2 id="wm-title" data-i18n="General">General</h2>
          <div id="wm-feedback">
            <span role="status" id="wm-status"></span>
            <button type="button" id="wm-reapply" hidden>${t("Retry")}</button>
            <button type="button" id="wm-keep" hidden>${t("Keep desktop")}</button>
          </div>
          <button type="button" id="wm-search" aria-expanded="false" aria-controls="wm-searchbox" data-i18n-aria-label="Search pages" aria-label="Search pages">${icon("search")}</button>
          <button type="button" id="wm-close" data-i18n-aria-label="Back to radar" aria-label="Back to radar">${icon("close")}</button>
        </header>
        <div class="wm-searchbox" id="wm-searchbox" hidden>
          <input type="search" aria-label="Search pages" data-i18n-aria-label="Search pages" autocomplete="off">
          <div></div>
        </div>
        <div class="wm-content">
          <form class="wm-access" hidden>
            <h3>WebMenu</h3><p></p>
            <label hidden>${t("WebMenu code")}</label>
            <button type="submit" hidden disabled>${t("Connect")}</button>
            <button type="button" id="wm-pair">${t("Request access")}</button>
            <button type="button" id="wm-retry" aria-label="Retry" data-i18n-aria-label="Retry">↻</button>
          </form>
          <div class="wm-columns" id="wm-general" hidden>
            <div>
              <section class="wm-card">
                <h3>${t("Window & Display")}</h3>
                ${read("Current Overlay Size", "size")}
                <label class="wm-label">${t("Overlay Monitor")}<select id="wm-monitor"></select></label>
                ${check("VSync", "vsync")}
                ${range("FPS Limit", "fps", 0, 500)}
                <details>
                  <summary>${t("Screen mapping")}${icon("chevron")}</summary>
                  ${check("Auto aspect (camera)", "automatic")}
                  <div class="wm-label">${t("Game resolution (default 1920 x 1080)")}</div>
                  <div class="wm-resolution">
                    <input aria-label="Width" data-i18n-aria-label="Width" type="number" min="320" max="16384" data-value="width">
                    <input aria-label="Height" data-i18n-aria-label="Height" type="number" min="240" max="16384" data-value="height">
                  </div>
                  <label class="wm-label">${t("Game image scaling")}
                    <select data-value="scaling"><option value="0" data-i18n="Stretch">Stretch</option>
                    <option value="1" data-i18n="Keep aspect (black bars)">Keep aspect (black bars)</option>
                    <option value="2" data-i18n="Custom image area">Custom image area</option></select>
                  </label>
                  <div id="wm-custom">
                    ${range("Image left", "left", 0, 950)}
                    ${range("Image top", "top", 0, 950)}
                    ${range("Image width", "areaWidth", 50, 1000)}
                    ${range("Image height", "areaHeight", 50, 1000)}
                  </div>
                  <button type="button" id="wm-reset">${t("Reset Screen Mapping")}</button>
                </details>
              </section>
              <section class="wm-card">
                <h3>${t("Interface")}</h3>
                <label class="wm-label">${t("Interface Language")}
                  <select data-value="language"><option value="0">English</option><option value="1">简体中文</option></select>
                </label>
                ${check("Menu animations", "motion")}
              </section>
            </div>
            <div>
              <section class="wm-card wm-keys">
                <h3>${t("Keybinds")}</h3>
                ${shortcut("Menu Toggle Key","menuKey",80,"Reset to P")}
                ${shortcut("Overlay Toggle Key","overlayKey",113,"Reset to F2")}
              </section>
              <section class="wm-card">
                <h3>${t("System")}</h3>
                <button type="button" id="wm-debug">${t("Open Debug / Telemetry")}</button>
                <button type="button" data-command="checkUpdates">${t("Check releases")}</button>
                <p id="wm-update" class="wm-note"></p>
                <a id="wm-release" target="_blank" rel="noopener noreferrer" hidden>${t("Open release")}</a>
                ${read("Current version", "build")}
                ${read("Active Profile", "active")}
              </section>
            </div>
          </div>
          <section class="wm-card" id="wm-profiles" hidden>
            <h3>${t("Profiles")}</h3>
            ${read("Active Profile","selected")}
            <label class="wm-label">${t("Profile Name")}<input id="wm-profile-name" maxlength="64" autocomplete="off"></label>
            <label class="wm-label">${t("Saved Profiles")}<select id="wm-saved-profiles"></select></label>
            <div class="wm-buttons"><button type="button" data-command="saveProfile">${t("Save Profile")}</button>
              <button type="button" data-command="loadProfile">${t("Load Profile")}</button></div>
          </section>
          ${featurePage("esp")}
          <div class="wm-columns" id="wm-radar" hidden>
            <section class="wm-card"><h3>${t("Display")}</h3>
              ${check("Enable Radar","radar")}
              ${px("Dot Size","dotSize",20,80,10)}
            </section>
            <section class="wm-card"><h3>${t("Colors")}</h3>
              ${rgb("Enemy Dot","dotColor")}${rgb("Direction","angleColor")}${rgb("Bomb","radarBomb")}
              ${rgb("Background","bgColor")}${rgb("Border","borderColor")}
            </section>
          </div>
          ${featurePage("world")}
          <section class="wm-card" id="wm-webradar" hidden></section>
          ${featurePage("target")}
          <section class="wm-card" id="wm-input" hidden>
            <h3>${t("Input Device")}</h3>
            <label class="wm-label">${t("Mouse Controller")}<select data-device="kind">
              <option value="1">MAKCU</option><option value="2">KMBox Serial</option>
              <option value="3">KMBox Network</option><option value="4">Ferrum One</option>
            </select></label>
            <p class="wm-note" id="wm-transport"></p>
            <label class="wm-label" id="wm-baud-row">${t("COM baud rate (0 = Auto)")}
              <input data-device="baud" type="number" min="0" max="4000000" step="1"></label>
            <div id="wm-network">
              <div class="wm-resolution">
                <label class="wm-label">${t("Device IP Address")}<input data-device="host" maxlength="64" autocomplete="off" spellcheck="false"></label>
                <label class="wm-label">${t("Device Port")}<input data-device="port" type="number" min="0" max="65535"></label>
              </div>
              <label class="wm-label">${t("Device UUID")}<input data-device="key" maxlength="32" autocomplete="off" spellcheck="false"></label>
            </div>
            ${read("Status","device-state")}${read("Network Endpoint","endpoint")}${read("System Error","device-error")}
            <div class="wm-buttons">
              <button type="button" data-command="connect">${t("Connect")}</button>
              <button type="button" data-command="disconnect" hidden>${t("Disconnect Device")}</button>
              <button type="button" data-command="testMovement" hidden>${t("Test Movement")}</button>
            </div>
          </section>
        </div>
      </section>
    </div>
    <dialog class="wm-settings">
      <button type="button" aria-label="Close" data-i18n-aria-label="Close" id="wm-dismiss">${icon("close")}</button>
      ${settingsPanels}
    </dialog>
    <dialog class="wm-debug">
      <div class="wm-debug-toolbar"><strong>${t("Debug Statistics")}</strong><span id="wm-debug-status" role="status"></span>
        <button type="button" id="wm-copy-debug">${t("Copy Diagnostics")}</button>
        <button type="button" data-command="refreshCache">${t("Refresh Cache Data")}</button>
        <button type="button" id="wm-close-debug" aria-label="Close" data-i18n-aria-label="Close">${icon("close")}</button>
      </div>
      <iframe title="Debug Statistics"></iframe>
    </dialog>`;
  for (const label of dialog.querySelectorAll("[data-caption]")) label.setAttribute("data-i18n", label.textContent);
  document.body.append(dialog);
  const $ = selector => dialog.querySelector(selector);
  const all = selector => [...dialog.querySelectorAll(selector)];
  const auth = $(".wm-access");
  const view = $("#wm-webradar");
  const settings = $(".wm-settings");
  const retry = $("#wm-reapply");
  const keep = $("#wm-keep");
  const feedback = $("#wm-feedback");
  const search = $(".wm-searchbox");
  const searchButton = $("#wm-search");
  const field = search.querySelector("input");
  const inputs = all("[data-value]");
  const inputByKey = new Map(inputs.map(input => [input.dataset.value, input]));
  const resetKeys = all("[data-reset-key]");
  for (const button of resetKeys) button.dataset.i18nAriaLabel = button.title;
  const deviceInputs = all("[data-device]");
  const dirtyDevice = new Set();
  const commandButtons = all("[data-command]");
  const debugDialog = $(".wm-debug");
  const debugFrame = debugDialog.querySelector("iframe");
  let debugPaused = false, debugOpening = null;
  let commandQueue = Promise.resolve(), commandBusy = 0, commandMessage = "", debugTimer = 0, debugAbort = null, lastDebug = null;
  for (const node of all("[data-gear]"))
    node.dataset.i18nAriaLabel = node.getAttribute("aria-label");
  const status = $("#wm-status");
  const pageButtons = all("[data-page]");
  const codeLabel = auth.querySelector("label");
  const connect = auth.querySelector("[type=submit]");
  let page = "general", code = "", model = null, request = null, timer = 0;
  let awaiting = null, failures = 0, editing = null, polls = 0, refresh = false;
  let pairing = false, browser = "", accessError = "", profileWarning = false;
  const pending = new Map();
  const conflicts = new Map();
  function meter(input) {
    if (input.type !== "range") return;
    const n = input.valueAsNumber;
    input.nextElementSibling.value = input.dataset.value === "fps"
      ? n === 0 ? tr("Unlimited") : String(n)
      : (n / Number(input.dataset.scale)).toFixed(input.dataset.scale === "1" ? 0 : 1) + input.dataset.unit;
  }

  const browserKey = "KevqDMA.WebMenu.browser";
  function identify() {
    if (browser) return browser;
    try { browser = localStorage.getItem(browserKey) || ""; } catch {}
    if (!/^[0-9A-F]{64}$/.test(browser)) {
      browser = Array.from(crypto.getRandomValues(new Uint8Array(32)), byte =>
        byte.toString(16).padStart(2,"0")).join("").toUpperCase();
      try { localStorage.setItem(browserKey, browser); } catch {}
    }
    return browser;
  }

  const colors = new Set(inputs.filter(input=>input.type==="color").map(input=>input.dataset.value));
  const colorHex = n => "#" + n.toString(16).padStart(6,"0");
  const describe = (key,n) => {
    if (colors.has(key)) return colorHex(Number(n));
    const input = inputByKey.get(key);
    if (input?.type === "checkbox") return tr(n ? "On" : "Off");
    if (input?.options) return Array.from(input.options).find(option=>option.value === String(n))?.textContent ?? String(n);
    return String(n);
  };
  const mapping = ["automatic","width","height","scaling","left","top","areaWidth","areaHeight"];
  function baseOf(values, key) {
    if (key === "reset") return values.defaultMapping ? 1 : mapping.map(k=>Number(values[k])).join("/");
    return Number(values[key]);
  }

  function updateStatus() {
    const conflict = conflicts.values().next().value;
    retry.hidden = keep.hidden = !model || !conflict || !!failures;
    if (failures) status.textContent = tr("Desktop unavailable");
    else if (conflict && model) {
      const key = conflict.key;
      const name = inputByKey.get(key)?.closest("label")?.querySelector("[data-caption]")?.textContent || key;
      status.textContent = key === "reset" ? tr("Screen mapping") + " · " + tr("Settings changed on desktop. Try again.") :
        name + ": " + describe(key, model[key]) + " → " + describe(key, conflict.value);
    } else status.textContent = !model && !accessError ? tr("Connecting") :
      pending.size || awaiting || commandBusy ? tr("Saving…") : commandMessage || (profileWarning ? tr("Profile changed") : "");
    $("#wm-debug-status").textContent = status.textContent;
  }

  function fillOptions(select, values, selected) {
    const entries = values.map((text,i)=>[String(i),text]);
    if (select.id === "wm-saved-profiles") for (const entry of entries) entry[0] = entry[1];
    if (JSON.stringify([...select.options].map(o=>[o.value,o.text])) !== JSON.stringify(entries)) {
      const old = select.value;
      select.replaceChildren(...entries.map(([value,text])=>new Option(text,value)));
      select.value = entries.some(([value])=>value===old) ? old : String(selected);
    }
    if (document.activeElement !== select) select.value = String(selected);
  }

  function updateActions() {
    if (!model) return;
    fillOptions($("#wm-monitor"),model.monitors || [],model.monitor-1);
    fillOptions($("#wm-saved-profiles"),model.profiles || [model.profile],model.profile);
    const profileName = $("#wm-profile-name");
    if (!profileName.dataset.edited && document.activeElement !== profileName) profileName.value = model.profile;
    for (const input of deviceInputs) if (!dirtyDevice.has(input.dataset.device) && document.activeElement !== input)
      input.value = String(model.input?.[input.dataset.device] ?? "");
    const kind = Number(deviceInputs.find(input=>input.dataset.device==="kind").value);
    $("#wm-baud-row").hidden = kind !== 1;
    $("#wm-network").hidden = kind < 3;
    $("#wm-transport").textContent = tr(kind >= 3 ? "Network Endpoint" : "USB serial | Automatic port detection");
    const info = model.input || {}, state = Number(info.state || 0);
    const updates = model.updates || {};
    $("#wm-update").textContent = updates.checking ? tr("Checking releases...") :
      updates.latest ? updates.latest + (updates.available ? " · " + tr("Update available") : "") : "";
    $("#wm-release").hidden = !updates.available || !/^https:\/\/github\.com\//.test(updates.url || "");
    if (!$("#wm-release").hidden) $("#wm-release").href = updates.url;
    const errors = ["Connection failed","Input device was not found","Serial port is unavailable","Serial port setup failed",
      "Device handshake failed","Device communication failed","Device disconnected","Invalid network settings",
      "Network device did not respond","Backend is not available yet"];
    $("#wm-device-state").textContent = tr(state === 4 ? errors[info.error] || errors[0] :
      ["Not connected","Connecting...","Testing movement...","Connected"][state] || "Not connected");
    $("#wm-endpoint").textContent = info.endpoint || "—";
    $("#wm-device-error").textContent = info.systemError ? String(info.systemError) : "—";
    for (const button of commandButtons) {
      const action = button.dataset.command;
      button.disabled = commandBusy > 0;
      if (action === "checkUpdates") button.disabled ||= updates.checking || !updates.canCheck;
      if (action === "connect") { button.hidden = state === 3; button.disabled ||= state === 1 || state === 2; }
      if (action === "disconnect" || action === "testMovement") button.hidden = state !== 3;
    }
  }

  let commandRunning = false;
  const pause = ms => new Promise(resolve=>setTimeout(resolve,ms));
  async function menuFetch(action, signal) {
    const headers = {"X-WebMenu":action};
    if (code) headers["X-WebMenu-Code"] = code;
    if (browser) headers["X-WebMenu-Browser"] = browser;
    return fetch("/api/webmenu",{method:"POST",mode:"same-origin",credentials:"omit",redirect:"error",cache:"no-store",headers,signal});
  }
  async function executeCommand(name, argument) {
    const deadline = performance.now() + 15000;
    while ((request || awaiting || pending.size || refresh) && model && performance.now() < deadline) {
      sync();
      await pause(20);
    }
    if (!model || request || awaiting || pending.size || refresh) throw Error(tr("Desktop unavailable"));
    commandRunning = true;
    clearTimeout(timer);
    try {
      let snapshot;
      for (let attempt=0;attempt<3;++attempt) {
        const read = await menuFetch("read",AbortSignal.timeout(5000));
        if (read.status === 403) { accessScreen((await read.json()).error); throw Error(tr("WebMenu access unavailable.")); }
        if (read.status !== 200) { await pause(40); continue; }
        snapshot = await read.json();
        accept(snapshot);
        break;
      }
      if (!snapshot) throw Error(tr("Desktop unavailable"));
      const value = typeof argument === "function" ? argument() : argument;
      const id = Array.from(crypto.getRandomValues(new Uint8Array(16)),n=>n.toString(16).padStart(2,"0")).join("").toUpperCase();
      const command = {id,revision:snapshot.revision,action:name,argument:value ?? null};
      const wire = JSON.stringify(command).replace(/[\u007f-\uffff]/g,c=>"\\u"+c.charCodeAt(0).toString(16).padStart(4,"0"));
      let reply;
      for (let attempt=0;attempt<2;++attempt) {
        try { reply = await menuFetch(wire,AbortSignal.timeout(5000)); break; }
        catch (error) { if (attempt) throw error; }
      }
      if (reply.status === 409) throw Error(tr("Settings changed on desktop. Try again."));
      if (reply.status === 400) throw Error(tr("Invalid settings."));
      while (reply.status === 202 && performance.now() < deadline) {
        await pause(30);
        reply = await menuFetch("result:"+id,AbortSignal.timeout(5000));
      }
      if (reply.status !== 200) throw Error(tr("Desktop unavailable"));
      const result = await reply.json();
      if (!result.ok) throw Error(tr(result.message));
      if (name === "deviceConfig") for (const input of deviceInputs)
        if (String(value[input.dataset.device]) === input.value) dirtyDevice.delete(input.dataset.device);
      if (name === "loadProfile" || name === "saveProfile") delete $("#wm-profile-name").dataset.edited;
      commandMessage = tr(result.message);
      return true;
    } finally {
      commandRunning = false;
      sync();
    }
  }
  function runCommand(name, argument = null) {
    ++commandBusy;
    commandMessage = "";
    updateActions();
    updateStatus();
    const job = commandQueue.then(()=>executeCommand(name,argument)).catch(error=>{
      commandMessage = error.message || tr("Operation failed.");
      return false;
    }).finally(()=>{
      --commandBusy;
      updateActions();
      updateStatus();
    });
    commandQueue = job;
    return job;
  }
  function deviceConfig() {
    const result = {...model.input};
    for (const input of deviceInputs) if (dirtyDevice.has(input.dataset.device)) {
      if (!input.validity.valid) throw Error(tr("Invalid settings."));
      result[input.dataset.device] = input.type === "number" || input.tagName === "SELECT" ? Number(input.value) : input.value;
    }
    return Object.fromEntries(["kind","baud","host","port","key"].map(key=>[key,result[key]]));
  }
  for (const input of deviceInputs) {
    input.addEventListener("input",()=>dirtyDevice.add(input.dataset.device));
    input.addEventListener("change",()=>{
      dirtyDevice.add(input.dataset.device);
      updateActions();
      runCommand("deviceConfig",deviceConfig);
    });
  }
  $("#wm-profile-name").oninput = () => { $("#wm-profile-name").dataset.edited = "true"; };
  $("#wm-saved-profiles").onchange = () => {
    $("#wm-profile-name").value = $("#wm-saved-profiles").value;
    runCommand("loadProfile",$("#wm-saved-profiles").value);
  };
  $("#wm-monitor").onchange = () => runCommand("monitor",Number($("#wm-monitor").value));
  for (const button of commandButtons) button.onclick = async () => {
    const name = button.dataset.command;
    if (name === "connect" && !await runCommand("deviceConfig",deviceConfig)) return;
    runCommand(name,name === "saveProfile" || name === "loadProfile" ? $("#wm-profile-name").value.trim() : null);
  };
  async function pollDebug() {
    clearTimeout(debugTimer);
    if (!debugDialog.open || document.hidden || debugPaused || debugAbort) return;
    const controller = debugAbort = new AbortController();
    const timeout = setTimeout(()=>controller.abort(),5000);
    try {
      const response = await menuFetch("diagnostics",controller.signal);
      if (response.status === 403) {
        const body = await response.json();
        if (!controller.signal.aborted) accessScreen(body.error,body.challenge);
        return;
      }
      if (!response.ok) throw Error("diagnostics");
      const value = await response.json();
      if (controller.signal.aborted || !debugDialog.open || debugPaused) return;
      lastDebug = value;
      debugFrame.contentWindow.postMessage({type:"kevq-debug-data",value:lastDebug},"*");
    } catch {
      if (debugDialog.open && !document.hidden && !debugPaused)
        debugFrame.contentWindow?.postMessage({type:"kevq-debug-offline"},"*");
    }
    finally {
      clearTimeout(timeout);
      debugAbort = null;
      if (debugDialog.open && !document.hidden && !debugPaused) debugTimer = setTimeout(pollDebug,300);
    }
  }
  const copyDebug = async () => {
    if (!lastDebug) return;
    const text = JSON.stringify(lastDebug,null,2);
    try {
      if (!navigator.clipboard) throw Error("clipboard");
      await navigator.clipboard.writeText(text);
    } catch {
      const area = document.createElement("textarea");
      area.value = text;
      area.style.cssText = "position:fixed;left:-10000px;top:0";
      debugDialog.append(area);
      area.select();
      document.execCommand("copy");
      area.remove();
    }
  };
  $("#wm-debug").onclick = async () => {
    if (!model || debugOpening || debugDialog.open) return;
    const controller = debugOpening = new AbortController();
    const timeout = setTimeout(()=>controller.abort(),5000);
    try {
      const response = await menuFetch("dashboard",controller.signal);
      if (!response.ok) throw Error(tr("WebMenu access unavailable."));
      const html = await response.text();
      if (controller.signal.aborted || !dialog.open || !model) return;
      debugPaused = false;
      debugFrame.srcdoc = html;
      debugDialog.showModal();
    } catch (error) {
      if (dialog.open && model) { commandMessage = error.message; updateStatus(); }
    } finally {
      clearTimeout(timeout);
      debugOpening = null;
    }
  };
  $("#wm-copy-debug").onclick = copyDebug;
  $("#wm-close-debug").onclick = () => debugDialog.close();
  debugDialog.addEventListener("close",()=>{
    clearTimeout(debugTimer);
    debugPaused = false;
    debugAbort?.abort();
    debugFrame.removeAttribute("srcdoc");
    lastDebug = null;
    if (dialog.open && model) sync();
  });
  window.addEventListener("message",event=>{
    if (event.source !== debugFrame.contentWindow || !debugDialog.open) return;
    if (event.data?.type === "kevq-debug-ready") pollDebug();
    if (event.data?.type === "kevq-debug-pause") {
      debugPaused = event.data.paused === true;
      if (debugPaused) {
        clearTimeout(debugTimer);
        debugAbort?.abort();
      } else pollDebug();
    }
    if (event.data?.type === "kevq-debug-copy") copyDebug();
  });

  function displayPage() {
    for (const key of Object.keys(pages))
      $("#wm-" + key).hidden = page !== key || (!model && key !== "webradar");
    auth.hidden = !!model || !accessError || page === "webradar";
    $(".wm-profile").hidden = !model;
  }

  function setCodePrompt(enabled) {
    codeLabel.hidden = connect.hidden = connect.disabled = !enabled;
    if (!enabled) {
      codeLabel.querySelector("input")?.remove();
      return;
    }
    if (!codeLabel.control) {
      const input = document.createElement("input");
      input.type = "password";
      input.autocomplete = "one-time-code";
      input.minLength = input.maxLength = 12;
      input.pattern = "[a-fA-F0-9]{12}";
      input.required = true;
      input.spellcheck = false;
      codeLabel.append(input);
    }
    codeLabel.control.value = "";
  }

  function accessScreen(reason, token) {
    if (settings.open) settings.close();
    if (debugDialog.open) debugDialog.close();
    pending.clear();
    conflicts.clear();
    model = awaiting = editing = null;
    refresh = pairing = false;
    code = "";
    accessError = reason || "offline";
    polls = failures = 0;
    for (const id of ["version","profile","active","selected","build"]) $("#wm-" + id).textContent = "";
    const needsCode = reason === "code";
    setCodePrompt(needsCode);
    $("#wm-pair").hidden = reason !== "approval";
    $("#wm-retry").hidden = needsCode || reason === "approval" || reason === "waiting";
    const messages = {
      code:"Enter the code shown in Settings LocalWebRadar.",
      locked:"Enable WebMenu on trusted LAN in Settings LocalWebRadar.",
      approval:"Approve this browser on the desktop to edit settings.",
      waiting:"Compare with the browser",
      limit:"Revoke a trusted browser on the desktop first.",
      busy:"Another browser is waiting for approval.",
      disabled:"WebMenu access unavailable."
    };
    $("form p").textContent = tr(messages[reason] || "Desktop unavailable") + (token ? " · " + token : "");
    displayPage();
    updateStatus();
    if (needsCode && !auth.hidden) codeLabel.control.focus();
  }

  function updateDependentControls() {
    const show = (key, parent, visible) => {
      const label = inputByKey.get(key).closest("label");
      label.dataset.parent = parent;
      label.hidden = !visible;
    };
    show("fps","vsync", !inputByKey.get("vsync").checked);
    show("cornerLength","boxStyle", inputByKey.get("boxStyle").value === "0");
    show("headScale","headCircle", inputByKey.get("headCircle").checked);
    for (const bar of ["health","armor"]) {
      const mode = inputByKey.get(bar+"Mode").value;
      show(bar+"Color",bar+"Mode", mode !== "0");
      show(bar+"Low",bar+"Mode", mode === "2");
    }
    for (const button of resetKeys) {
      const key = button.dataset.resetKey;
      const input = inputByKey.get(key);
      const other = inputByKey.get(key === "menuKey" ? "overlayKey" : "menuKey");
      for (const option of input.options) option.disabled = option.hasAttribute("data-current") || option.value === other.value;
      button.disabled = button.value === other.value || button.value === input.value;
    }
    $("#wm-custom").hidden = inputByKey.get("scaling").value !== "2";
  }

  function render(values) {
    const language = values.language ? "zh-CN" : "en";
    if (S.language !== language) requestLanguage(language);
    model = values;
    if (accessError === "code") setCodePrompt(false);
    accessError = "";
    dialog.classList.toggle("wm-still", !values.motion);
    displayPage();
    $("#wm-version").textContent = $("#wm-build").textContent = values.version;
    $("#wm-profile").textContent = $("#wm-active").textContent = $("#wm-selected").textContent = values.profile;
    $("#wm-size").textContent = values.size;
    updateActions();
    inputByKey.get("areaWidth").max = String(1000 - values.left);
    inputByKey.get("areaHeight").max = String(1000 - values.top);
    for (const input of inputs) {
      const key = input.dataset.value;
      if (input === editing?.input || pending.has(key) || awaiting?.key === key) continue;
      if (input.hasAttribute("data-shortcut")) {
        input.querySelector("[data-current]")?.remove();
        if (!shortcuts.includes(values[key])) {
          const current = new Option(keyName(values[key]),String(values[key]));
          current.dataset.current = "";
          input.add(current);
        }
      }
      if (input.type === "checkbox") input.checked = values[key];
      else if (input.type === "color") input.value = colorHex(values[key]);
      else input.value = String(values[key]);
      meter(input);
    }
    updateDependentControls();
    updateStatus();
  }

  function active() {
    return (dialog.open && !document.hidden && !debugDialog.open) || !!awaiting || pending.size > 0 || commandBusy > 0;
  }

  function schedule(delay) {
    clearTimeout(timer);
    if (delay >= 0 && active()) timer = setTimeout(sync, delay);
  }

  function nextEdit() {
    if (!model || awaiting || refresh) return null;
    for (const [key, change] of pending) {
      pending.delete(key);
      if (model.profile !== change.profile) {
        profileWarning = true;
        continue;
      }
      const current = baseOf(model, key);
      if (current === change.value) continue;
      if (current !== change.base || change.attempts >= 3) {
        conflicts.set(key, change);
        continue;
      }
      ++change.attempts;
      return change;
    }
    return null;
  }

  function rebaseMapping(item, values) {
    if (item.key === "reset") {
      for (const key of mapping) {
        const queued = pending.get(key);
        if (queued) queued.base = baseOf(values, key);
      }
      return;
    }
    if (!mapping.includes(item.key)) return;
    const expected = {...model, [item.key]:item.value, defaultMapping:false};
    if (item.key === "left") expected.areaWidth = Math.min(model.areaWidth, 1000 - item.value);
    if (item.key === "top") expected.areaHeight = Math.min(model.areaHeight, 1000 - item.value);
    const reset = pending.get("reset");
    if (reset && reset.base === baseOf(model,"reset")) reset.base = baseOf(expected,"reset");
    for (const key of ["areaWidth","areaHeight"]) {
      const queued = pending.get(key);
      if (queued && expected[key] !== model[key] && queued.base === baseOf(model,key)) {
        queued.base = baseOf(expected,key);
      }
    }
  }

  function accept(values) {
    if (awaiting) {
      const item = awaiting;
      const next = pending.get(item.key);
      const actual = baseOf(values, item.key);
      if (item.profile === values.profile) {
        if (actual === item.value) {
          if (next) next.base = actual;
          rebaseMapping(item, values);
          if (editing?.input.dataset.value === item.key) editing.base = actual;
        } else if (!next && !(pending.has("reset") && mapping.includes(item.key))) {
          if (item.retry && actual === item.base && item.attempts < 3) pending.set(item.key, item);
          else conflicts.set(item.key, item);
        }
      }
      awaiting = null;
    }
    for (const [key,item] of conflicts) {
      if (item.profile !== values.profile || baseOf(values,key) === item.value) conflicts.delete(key);
    }
    if (model && model.profile !== values.profile) {
      profileWarning = true;
      conflicts.clear();
      pending.clear();
      editing = null;
    }
    refresh = false;
    render(values);
  }

  async function sync() {
    if (commandRunning || request || !active()) return;
    clearTimeout(timer);
    const change = nextEdit();
    const controller = request = new AbortController();
    const timeout = setTimeout(() => controller.abort(), 2500);
    let delay = 160;
    if (change) awaiting = change;
    try {
      const read = !model || awaiting || refresh ? "read" : "read:" + model.revision;
      const action = change ? [model.revision, change.key, change.value].join(":") : pairing ? "pair" : read;
      pairing = false;
      const headers = {"X-WebMenu":action};
      if (code) headers["X-WebMenu-Code"] = code;
      if (browser) headers["X-WebMenu-Browser"] = browser;
      const reply = await fetch("/api/webmenu", {method:"POST", mode:"same-origin", credentials:"omit",
        redirect:"error", cache:"no-store", headers, signal:controller.signal});
      const body = await reply.json();
      if (request !== controller) return;
      if (reply.status === 403) {
        accessScreen(body.error,body.challenge);
        delay = body.error === "waiting" ? 750 : -1;
      } else if (reply.status === 409 || reply.status === 400) {
        if (awaiting) awaiting.retry = reply.status === 409;
        refresh = true;
        delay = 10;
      } else if (reply.status === 202) {
        if (++polls > 36) throw Error("Desktop timeout");
        delay = polls < 3 ? 8 : Math.min(100, polls * 6);
      } else if (reply.ok && (Number.isSafeInteger(body.revision) || (body.unchanged && model && !awaiting))) {
        polls = failures = 0;
        if (!body.unchanged) accept(body);
        else updateStatus();
        if (pending.size || refresh) delay = 0;
      } else throw Error("Sync");
    } catch {
      if (request !== controller) return;
      ++failures;
      polls = 0;
      refresh = true;
      updateStatus();
      delay = Math.min(4000, 250 * 2 ** Math.min(failures - 1, 4));
      if (failures >= 3) {
        if (awaiting && !pending.has(awaiting.key)) pending.set(awaiting.key, awaiting);
        awaiting = null;
        for (const [key,item] of pending) conflicts.set(key,item);
        pending.clear();
      }
    } finally {
      clearTimeout(timeout);
      if (request === controller) {
        request = null;
        schedule(delay);
      }
    }
  }

  function edit(key, value, base) {
    if (!model) return;
    profileWarning = false;
    conflicts.delete(key);
    pending.set(key, {key, value, profile:model.profile, base:base ?? baseOf(model, key), attempts:0});
    updateStatus();
    sync();
  }
  retry.onclick = () => {
    const item = conflicts.values().next().value;
    if (item && item.profile === model?.profile) edit(item.key, item.value);
  };
  keep.onclick = () => {
    conflicts.delete(conflicts.keys().next().value);
    if (model) render(model);
  };
  for (const input of inputs) {
    input.addEventListener("input", () => {
      if (model && editing?.input !== input)
        editing = {input, base:baseOf(model,input.dataset.value)};
      meter(input);
    });
    input.addEventListener("change", () => {
      const base = editing?.input === input ? editing.base : undefined;
      editing = null;
      const n = input.type === "checkbox" ? Number(input.checked) :
        input.type === "color" ? parseInt(input.value.slice(1),16) : Number(input.value);
      if (input.value === "" || !input.validity.valid || !Number.isInteger(n)) {
        if (model) render(model);
        return;
      }
      edit(input.dataset.value, n, base);
      updateDependentControls();
    });
    input.addEventListener("blur", () => {
      if (editing?.input !== input) return;
      editing = null;
      if (model) render(model);
    });
  }
  for (const button of resetKeys) button.onclick = () => {
    const input = inputByKey.get(button.dataset.resetKey);
    input.value = button.value;
    input.dispatchEvent(new Event("change"));
  };
  $("#wm-reset").onclick = () => {
    for (const key of mapping) {
      pending.delete(key);
      conflicts.delete(key);
    }
    edit("reset", 1);
  };
  $("#wm-retry").onclick = () => sync();
  $("#wm-pair").onclick = () => {
    identify();
    pairing = true;
    sync();
  };
  auth.onsubmit = event => {
    event.preventDefault();
    if (accessError !== "code" || !codeLabel.control) return;
    code = codeLabel.control.value.toUpperCase();
    codeLabel.control.value = "";
    sync();
  };

  const groups = all(".wm-group");
  function compact() {
    return dialog.classList.contains("wm-compact") || window.matchMedia("(max-width:700px)").matches;
  }
  function updateRail() {
    for (const group of groups) {
      const button = group.querySelector("button");
      const children = group.querySelector(".wm-children");
      const current = children.querySelector("[aria-current]");
      group.classList.toggle("wm-active",!!current);
      children.hidden = !compact() && button.getAttribute("aria-expanded") !== "true";
      if (current && !children.hidden && !compact()) {
        children.style.setProperty("--wm-branch", (current.offsetTop + current.offsetHeight / 2 + 8) + "px");
      }
    }
  }
  function openPage(next) {
    page = next;
    showSearch(false);
    if (settings.open) settings.close();
    for (const button of pageButtons) {
      if (button.dataset.page === page) {
        button.setAttribute("aria-current", "page");
        button.closest(".wm-group")?.querySelector("button").setAttribute("aria-expanded","true");
      } else button.removeAttribute("aria-current");
    }
    const key = pages[page][0];
    $("#wm-title").setAttribute("data-i18n", key);
    $("#wm-title").textContent = tr(key);
    displayPage();
    updateRail();
    $(".wm-content").scrollTop = 0;
    updateStatus();
  }

  for (const button of pageButtons) {
    const label = pages[button.dataset.page][0];
    button.title = tr(label);
    button.setAttribute("aria-label",tr(label));
    button.dataset.i18nAriaLabel = label;
    button.onclick = () => openPage(button.dataset.page);
  }
  for (const group of groups) {
    const button = group.querySelector("button");
    button.onclick = () => {
      button.setAttribute("aria-expanded", String(button.getAttribute("aria-expanded") !== "true"));
      updateRail();
    };
  }
  $(".wm-profile").onclick = () => openPage("profiles");
  $(".wm-brand").onclick = () => {
    const collapsed = dialog.classList.toggle("wm-compact");
    $(".wm-brand").setAttribute("aria-expanded", String(!collapsed));
    updateRail();
  };
  window.addEventListener("resize", () => { if (dialog.open) updateRail(); });
  const gearPanels = new Map(all("[data-panel]").map(node => [node.dataset.panel, node]));
  function openGear(key) {
    if (!model) return;
    for (const [id,section] of gearPanels) section.hidden = id !== key;
    settings.setAttribute("aria-label",gearPanels.get(key).querySelector("h3").textContent);
    settings.append(feedback);
    settings.showModal();
    settings.scrollTop = 0;
  }
  for (const button of all("[data-gear]")) button.onclick = () => openGear(button.dataset.gear);
  $("#wm-dismiss").onclick = () => settings.close();
  settings.addEventListener("close", () => {
    if (!settings.open) searchButton.before(feedback);
  });
  settings.addEventListener("click", e => {
    if (e.target !== settings) return;
    const r = settings.getBoundingClientRect();
    if (e.clientX < r.left || e.clientX > r.right || e.clientY < r.top || e.clientY > r.bottom) settings.close();
  });
  function results() {
    const list = search.querySelector("div");
    list.replaceChildren();
    const query = field.value.trim().toLowerCase();
    const matches = node => node.textContent.toLowerCase().includes(query) ||
      node.dataset.i18n?.toLowerCase().includes(query);
    for (const pageButton of pageButtons) {
      const key = pageButton.dataset.page;
      const caption = pageButton.querySelector("span");
      const name = caption.textContent;
      const area = $("#wm-" + key);
      const add = (label,node,gear) => {
        const button = document.createElement("button");
        button.type = "button";
        button.textContent = label;
        button.onclick = () => {
          openPage(key);
          if (!node || area.hidden) return pageButton.focus();
          pageButton.focus();
          if (gear) openGear(gear);
          const group = node.closest("details");
          if (group) group.open = true;
          const owner = node.closest("label,button,a,summary");
          let target = owner?.matches("label") ? owner.control : owner;
          if (node.closest("#wm-custom[hidden]")) target = inputByKey.get("scaling");
          if (owner?.hidden && owner.dataset.parent) target = inputByKey.get(owner.dataset.parent);
          (target || node).scrollIntoView({block:"center"});
          target?.focus({preventScroll:true});
        };
        list.append(button);
      };
      if (matches(caption)) add(name);
      if (!query) continue;
      for (const feature of panels[key] || []) {
        const [id,label,,content] = feature;
        if (!content) continue;
        const section = gearPanels.get(id);
        const entry = [...section.querySelectorAll("[data-i18n]")].find(matches);
        if (entry) add(name + " / " + tr(label),entry,id);
      }
      if (!panels[key]) {
        for (const entry of area.querySelectorAll("[data-i18n]:not(option)")) {
          if (matches(entry) && entry.textContent !== name) add(name + " / " + entry.textContent, entry);
        }
      }
    }
    if (!list.childElementCount) list.textContent = tr("No matches");
  }
  function showSearch(open) {
    if (search.hidden === !open) return;
    search.hidden = !open;
    searchButton.setAttribute("aria-expanded",String(open));
    if (open) {
      field.value = "";
      results();
      field.focus();
    }
  }
  searchButton.onclick = () => showSearch(search.hidden);
  field.oninput = results;
  search.addEventListener("keydown", e => {
    if (e.isComposing) return;
    if (e.key === "Enter" && e.target === field) search.querySelector("button")?.click();
    if (e.key !== "ArrowUp" && e.key !== "ArrowDown") return;
    e.preventDefault();
    const buttons = [...search.querySelectorAll("button")];
    const index = buttons.indexOf(e.target);
    if (e.key === "ArrowDown") (buttons[index+1] || field).focus();
    else (index === -1 ? buttons.at(-1) : buttons[index-1] || field)?.focus();
  });
  document.addEventListener("viewer-language-changed", () => {
    for (const button of pageButtons) button.title = tr(pages[button.dataset.page][0]);
    for (const button of resetKeys) button.title = tr(button.dataset.i18nAriaLabel);
    if (!dialog.open) return;
    if (!search.hidden) results();
    if (model) {
      for (const input of inputs) meter(input);
      updateStatus();
    }
  });
  dialog.addEventListener("cancel", e => {
    if (!search.hidden) {
      e.preventDefault();
      showSearch(false);
      searchButton.focus();
    }
  });
  dialog.addEventListener("click", e => {
    if (e.target === dialog) dialog.close();
    if (!search.hidden && !search.contains(e.target) && !searchButton.contains(e.target)) showSearch(false);
  });
  $("#wm-close").onclick = () => dialog.close();
  launch.onclick = () => {
    try {
      const saved = localStorage.getItem(browserKey);
      if (/^[0-9A-F]{64}$/.test(saved)) browser = saved;
    } catch {}
    if (!awaiting && !pending.size && !commandBusy) model = null;
    accessError = "";
    setViewerSettingsOpen(false);
    view.append(radar);
    applyStaticTranslations();
    dialog.showModal();
    openPage("general");
    sync();
  };
  dialog.addEventListener("close", () => {
    debugOpening?.abort();
    if (dialog.open) return;
    if (debugDialog.open) debugDialog.close();
    clearTimeout(timer);
    if (!awaiting && !pending.size && !commandBusy) {
      request?.abort();
      request = model = null;
      polls = 0;
    } else sync();
    editing = null;
    pairing = profileWarning = false;
    setCodePrompt(false);
    status.textContent = "";
    popover.append(radar);
    launch.focus();
  });
  document.addEventListener("visibilitychange", () => {
    if (!active()) clearTimeout(timer);
    else sync();
    if (document.hidden) debugAbort?.abort();
    else if (debugDialog.open) pollDebug();
  });
})();
