"use strict";

const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const vm = require("node:vm");
const source = fs.readFileSync(path.resolve(__dirname, "../../../src/Features/WebRadar/Assets/webmenu.js"), "utf8");
const native = fs.readFileSync(path.resolve(__dirname, "../../../src/Features/WebRadar/Runtime/web_menu.cpp"), "utf8");

function verifyControls() {
  const stop = source.indexOf("  for (const label of dialog.querySelectorAll");
  assert.ok(stop > 0, "WebMenu template");
  const element = {before(){}, setAttribute(){}, querySelector(){}};
  const dialog = {...element};
  const document = {
    getElementById:()=>element,
    body:{classList:{contains:()=>false}},
    createElement:tag=>tag === "dialog" ? dialog : {...element}
  };
  vm.runInNewContext(source.slice(0,stop) + "})();",{document},{filename:"webmenu-template.js"});
  const markup = dialog.innerHTML;
  assert.match(markup, /id="wm-profile-name" maxlength="64"/);
  assert.doesNotMatch(markup, /<input\b[^>]*\btype="password"/i, "default menu must not create a password field");
  assert.match(markup, /id="wm-pair"/, "request access from the desktop");
  assert.doesNotMatch(markup, /Locked settings|<path d="undefined"|data-indicator=|class="wm-state"/);
  const names = attribute => [...markup.matchAll(new RegExp(attribute + '="([^"]+)"',"g"))].map(m=>m[1]);
  for (const attr of ["id","data-page","data-value","data-panel","data-gear"]) {
    const values = names(attr);
    assert.ok(values.length && new Set(values).size === values.length, "missing or duplicate " + attr);
  }
  assert.deepEqual(names("data-panel").sort(),names("data-gear").sort(),"gear without a matching panel");
  const captions = new Set([...markup.matchAll(/<span data-caption>([^<]+)<\/span>/g)].map(m=>m[1]));
  for (const locale of ["en","zh-CN"]) {
    const file = path.resolve(__dirname,"../../../src/assets/locales",locale+".json");
    const catalog = JSON.parse(fs.readFileSync(file,"utf8")).translations;
    assert.deepEqual([...captions].filter(key=>!Object.hasOwn(catalog,key)),[],locale+" missing captions");
  }
  const allowed = new Map();
  const registry = native.slice(native.indexOf("const Style styles[]"),native.indexOf("struct View"));
  const switches = [...registry.matchAll(/\{"(\w+)",\s*g::[\w.]+\}/g)].map(m=>m[1]);
  assert.ok(switches.includes("preview"));
  for (const key of switches) allowed.set(key,[0,1]);
  const requiredSwitches = ["esp","bones","team","flags","visibility","weapon","bomb",
    "radar","world","items","helper","target","aim","trigger"];
  for (const key of requiredSwitches) assert.ok(switches.includes(key),key + " must accept changes");
  assert.doesNotMatch(native,/struct Indicator\b|body\["indicators"\]/);
  assert.doesNotMatch(markup, /<input\b[^>]*(?:data-indicator|disabled)[^>]*>/i);
  for (const [,key,min,max] of native.matchAll(/\{\s*"(\w+)"\s*,\s*(\d+)\s*,\s*(0x[\da-f]+|\d+)\s*,/gi)) {
    assert.ok(!allowed.has(key),"duplicate native field " + key);
    allowed.set(key,[Number(min),Number(max)]);
  }
  assert.deepEqual(allowed.get("reset"),[1,1]);
  allowed.delete("reset");
  assert.deepEqual(names("data-value").sort(),[...allowed.keys()].sort(),"browser and native field sets");
  for (const [control] of markup.matchAll(/<input\b[^>]*>|<select\b[^>]*>[\s\S]*?<\/select>/g)) {
    const attr = name=>new RegExp('\\b'+name+'="([^"]*)"').exec(control)?.[1];
    const key = attr("data-value");
    if (!key) continue;
    if (switches.includes(key)) assert.equal(attr("type"),"checkbox",key);
    const bounds = allowed.get(key);
    if (control.startsWith("<select")) {
      const options = [...control.matchAll(/<option value="(\d+)"/g)].map(m=>Number(m[1]));
      if (control.includes("data-shortcut")) {
        assert.deepEqual(bounds,[48,123]);
        assert.deepEqual(options.sort((a,b)=>a-b),Array.from({length:76},(_,i)=>48+i)
          .filter(n=>n<=57 || (n>=65 && n<=90) || n>=112),key);
      } else {
        assert.deepEqual(options,Array.from({length:bounds[1]-bounds[0]+1},(_,i)=>bounds[0]+i),key);
      }
    } else {
      const range = attr("type") === "checkbox" ? [0,1] : attr("type") === "color" ? [0,0xffffff] :
        [Number(attr("min")),Number(attr("max"))];
      assert.deepEqual(range,bounds,key);
    }
  }
  console.log("WebMenu contract: %d pages, %d panels, %d field ranges.",names("data-page").length,
    names("data-panel").length,allowed.size);
}
verifyControls();

function verifyAccess() {
  const elements = new Map();
  const $ = key => {
    if (!elements.has(key)) elements.set(key,{});
    return elements.get(key);
  };
  const codeLabel = {
    control:null,
    querySelector(){ return this.control; },
    append(input){ this.control = input; }
  };
  const ui = vm.createContext({
    $, codeLabel, connect:{}, auth:{}, settings:{}, debugDialog:{}, page:"general", pages:{general:1,webradar:1},
    pending:new Map(), conflicts:new Map(), tr:key=>key, updateStatus(){},
    document:{createElement:()=>({focus(){}, remove(){codeLabel.control = null;}})}
  });
  const start = source.indexOf("  function displayPage(");
  const end = source.indexOf("  function updateDependentControls(");
  assert.ok(start > 0 && end > start);
  vm.runInContext(source.slice(start,end),ui);
  ui.accessScreen("approval");
  assert.ok(!ui.auth.hidden && !$("#wm-pair").hidden && ui.connect.disabled);
  assert.equal(codeLabel.control,null);
  ui.accessScreen("waiting","5321");
  assert.ok($("#wm-pair").hidden && $("form p").textContent.includes("5321"));
  assert.equal(codeLabel.control,null);
  ui.accessScreen("code");
  assert.equal(codeLabel.control.type,"password");
  assert.ok(!ui.connect.disabled && !codeLabel.hidden);
  ui.accessScreen("approval");
  assert.equal(codeLabel.control,null);
  ui.model = {};
  ui.displayPage();
  assert.ok(ui.auth.hidden && !$("#wm-general").hidden);
  console.log("WebMenu access passed: approval, waiting, opt-in code, approval restored, menu visible.");
}
verifyAccess();

function verifyDependencies() {
  const inputByKey = new Map();
  for (const key of ["fps","vsync","cornerLength","boxStyle","headScale","headCircle","healthMode",
    "healthColor","healthLow","armorMode","armorColor","armorLow","scaling","menuKey","overlayKey"]) {
    const row = {dataset:{}};
    inputByKey.set(key,{closest:()=>row,options:["80","113"].map(value=>({value,hasAttribute:()=>false}))});
  }
  const resetKeys = [{dataset:{resetKey:"menuKey"},value:"80"},{dataset:{resetKey:"overlayKey"},value:"113"}];
  const ui = vm.createContext({inputByKey,resetKeys,$:()=>({})});
  const start = source.indexOf("  function updateDependentControls(");
  vm.runInContext(source.slice(start,source.indexOf("  function render(",start)),ui);
  const get = key=>inputByKey.get(key);
  const visible = key=>!get(key).closest().hidden;
  get("boxStyle").value = "0";
  get("healthMode").value = "0";
  get("armorMode").value = "2";
  get("menuKey").value = "80";
  get("overlayKey").value = "113";
  ui.updateDependentControls();
  assert.ok(visible("cornerLength") && !visible("headScale"));
  assert.ok(!visible("healthColor") && !visible("healthLow"));
  assert.ok(visible("armorColor") && visible("armorLow"));
  assert.ok(get("menuKey").options[1].disabled && get("overlayKey").options[0].disabled);
  assert.ok(resetKeys.every(button=>button.disabled));
  get("menuKey").value = "77";
  get("healthMode").value = "1";
  get("boxStyle").value = "2";
  get("headCircle").checked = true;
  ui.updateDependentControls();
  assert.ok(!resetKeys[0].disabled && !get("overlayKey").options[0].disabled);
  assert.ok(!visible("cornerLength") && visible("headScale"));
  assert.ok(visible("healthColor") && !visible("healthLow"));
}
verifyDependencies();

const client = vm.createContext({
  pending:new Map(), conflicts:new Map(), dialog:{open:false}, document:{hidden:true}, commandBusy:0,
  debugDialog:{open:false},
  awaiting:null, refresh:false, editing:null, profileWarning:false, status:{}, tr:x=>x,
  model:{profile:"A", revision:1, fps:90, motion:true, language:0, width:1280, defaultMapping:false},
  render:values=>{ client.model = values; }, updateStatus:()=>{}, sync:()=>{}
});
for (const name of ["baseOf","active","nextEdit","rebaseMapping","accept","edit"]) {
  const start = source.indexOf("  function " + name + "(");
  const end = source.indexOf("\n  }",start);
  assert.ok(start >= 0 && end > start,name);
  vm.runInContext(source.slice(start,end+4),client,{filename:"webmenu.js:"+name});
}
vm.runInContext(source.match(/const mapping = \[[^\]]+\];/)[0],client);
function dispatch(key) {
  const change = client.nextEdit();
  assert.equal(change?.key,key);
  client.awaiting = change;
}
function confirm(values) {
  client.accept({...client.model,revision:client.model.revision+1,...values});
}
client.dialog.open = true;
client.document.hidden = false;
assert.ok(client.active());
client.debugDialog.open = true;
assert.ok(!client.active(),"an open dashboard must not poll hidden settings");
client.dialog.open = client.debugDialog.open = false;
client.document.hidden = true;
client.commandBusy = 1;
assert.ok(client.active(),"closing the menu must not cancel an accepted command");
client.commandBusy = 0;
confirm({preview:false});
client.edit("preview",1);
dispatch("preview");
client.edit("preview",0);
confirm({preview:true});
dispatch("preview");
assert.equal(client.awaiting.value,0,"the last click wins while the browser awaits confirmation");
confirm({preview:false});
assert.equal(client.conflicts.size,0);
assert.equal(client.nextEdit(),null);
client.edit("fps",240);
client.edit("motion",0);
dispatch("fps");
assert.ok(client.active(),"closing the view must not discard an in-flight edit");
client.awaiting.retry = true;
confirm({fps:144});
assert.equal(client.conflicts.get("fps").value,240);
dispatch("motion");
confirm({motion:false});
assert.equal(client.model.fps,144);
assert.ok(!client.active());
client.edit("fps",240);
dispatch("fps");
client.awaiting.retry = true;
confirm({language:1});
dispatch("fps");
assert.equal(client.awaiting.attempts,2);
confirm({fps:240});
assert.equal(client.conflicts.size,0);
client.edit("fps",60);
dispatch("fps");
client.edit("fps",120);
client.edit("fps",180);
confirm({fps:60});
dispatch("fps");
assert.equal(client.awaiting.value,180);
confirm({fps:180});
client.edit("reset",1);
dispatch("reset");
confirm({width:1600});
assert.ok(client.conflicts.has("reset"),"a rejected reset must not look successful");
client.edit("reset",1);
dispatch("reset");
confirm({width:1920, defaultMapping:true});
assert.equal(client.conflicts.size,0);
const defaults = {width:1920,height:1080,automatic:false,scaling:0,left:0,top:0,areaWidth:1000,areaHeight:1000,defaultMapping:true};
confirm(defaults);
client.edit("width",1280);
dispatch("width");
client.edit("reset",1);
confirm({width:1280,defaultMapping:false});
dispatch("reset");
client.edit("width",1600);
confirm(defaults);
dispatch("width");
confirm({width:1600,defaultMapping:false});
client.edit("left",200);
dispatch("left");
client.edit("areaWidth",700);
confirm({left:200,areaWidth:800});
dispatch("areaWidth");
confirm({areaWidth:700});
assert.equal(client.conflicts.size,0);
client.edit("width",1024);
dispatch("width");
client.edit("reset",1);
confirm({width:1024,height:900});
assert.equal(client.nextEdit(),null);
assert.ok(client.conflicts.has("reset"),"external height change must not be erased by a queued reset");
client.conflicts.clear();
client.edit("height",720,1080);
assert.equal(client.nextEdit(),null);
assert.ok(client.conflicts.has("height"),"preserve the initial value if the desktop changed during input");
client.conflicts.clear();
client.edit("fps",120);
dispatch("fps");
client.edit("motion",1);
confirm({profile:"B"});
assert.equal(client.pending.size,0);
assert.equal(client.conflicts.size,0);
assert.ok(client.profileWarning);
console.log("WebMenu sync passed: close, conflict isolation, retry, coalescing, reset, profile change.");
