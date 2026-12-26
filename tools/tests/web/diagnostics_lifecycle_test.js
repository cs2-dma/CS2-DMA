"use strict";

const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const vm = require("node:vm");
const source = fs.readFileSync(path.join(__dirname,"../../../src/Features/WebRadar/Runtime/diagnostics_endpoint.cpp"),"utf8");
const script = source.match(/<script>([\s\S]*?)<\/script>/)[1];

function dashboard(embedded) {
  let clock = 0;
  const messages = [], connections = [], listeners = {}, nodes = new Map();
  const context = new Proxy({}, {get:()=>()=>{}});
  const get = id => {
    if (!nodes.has(id)) nodes.set(id,{getContext:()=>context, width:1200, height:130});
    return nodes.get(id);
  };
  const listen = (key,fn)=>{listeners[key]=fn;};
  const window = {addEventListener:listen};
  window.parent = embedded ? {postMessage:value=>messages.push(value)} : window;
  const document = {getElementById:get,hidden:false,addEventListener:listen,querySelector:()=>null};
  const requests = [];
  class EventSource {
    constructor(){connections.push(this);}
    close(){this.closed=true;}
    addEventListener(name,fn){this[name]=fn;}
  }
  const scope=vm.createContext({document,window,EventSource,performance:{now:()=>clock},
    setTimeout,clearTimeout,AbortController,
    fetch:(_,opts)=>new Promise((resolve,reject)=>{
      requests.push(opts.signal);
      opts.signal.addEventListener("abort",()=>reject(Error("cancelled")));
    })});
  vm.runInContext(script,scope);
  const click=()=>get("btnPause").onclick();
  const hide=value=>{document.hidden=value;listeners.visibilitychange();};
  const submit=(time,scene=1,extra={})=>{
    clock=time;
    listeners.message({source:window.parent,data:{type:"kevq-debug-data",value:{
      uptime_ms:time,scene,pipeline:{samples:51,effective_hz:250,data_hz:250,fresh:true,...extra}
    }}});
  };
  return {get,click,hide,connections,messages,requests,submit,count:()=>vm.runInContext("hist.length",scope),
    latest:()=>vm.runInContext("hist.at(-1)",scope)};
}

const standalone=dashboard(false);
assert.equal(standalone.connections.length,1);
standalone.connections[0].diagnostics({data:'{'});
assert.equal(standalone.get("connTxt").textContent,"Invalid snapshot");
assert.equal(standalone.count(),0);
standalone.connections[0].diagnostics({data:'{"uptime_ms":10,"pipeline":{"fresh":true,"samples":3}}'});
assert.equal(standalone.get("connTxt").textContent,"Live SSE");
assert.equal(standalone.count(),1);
standalone.click();
assert.ok(standalone.connections[0].closed);
standalone.click();
assert.equal(standalone.connections.length,2);
standalone.hide(true);
assert.ok(standalone.connections[1].closed);
standalone.hide(false);
standalone.connections[2].onerror();
assert.equal(standalone.requests.length,1);
standalone.click();
assert.ok(standalone.requests[0].aborted);
standalone.click();
assert.equal(standalone.connections.length,4);
standalone.hide(true);

const embedded=dashboard(true);
assert.equal(embedded.connections.length,0);
assert.equal(embedded.messages[0].type,"kevq-debug-ready");
embedded.submit(0);
embedded.submit(200);
assert.equal(embedded.count(),2);
assert.equal(embedded.get("pHz").textContent,"250 / 250 Hz");
assert.equal(embedded.get("dQual").textContent,"1s --");
embedded.click();
assert.equal(embedded.messages.at(-1).paused,true);
embedded.submit(5000);
assert.equal(embedded.count(),2);
embedded.click();
assert.equal(embedded.messages.at(-1).paused,false);
embedded.submit(61000);
assert.equal(embedded.count(),1);
embedded.submit(61500);
embedded.submit(62000,2);
assert.equal(embedded.count(),1);
assert.equal(embedded.latest().p95,null);
embedded.submit(62200,2,{p95_us:2500});
assert.equal(embedded.latest().p95,2500);
embedded.submit(62200,2,{p95_us:2700});
assert.equal(embedded.count(),2);
assert.equal(embedded.latest().p95,2700);
embedded.submit(62400,2,{fresh:false,p95_us:2700});
assert.equal(embedded.latest().p95,null);
assert.equal(embedded.get("pKpi").textContent,"--");
embedded.submit(62600,2,{p95_us:0,p99_us:-1});
assert.equal(embedded.latest().p95,0);
assert.equal(embedded.latest().p99,null);
embedded.submit(10,2,{p95_us:1234});
assert.equal(embedded.count(),1);
assert.equal(embedded.latest().p95,1234);
console.log("Diagnostics: pause/resume, visibility, fallback cancellation, timed history and scene change passed.");
