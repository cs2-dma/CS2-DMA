async page => {
  const read = async predicate => page.waitForFunction(async code=>{
    const response = await fetch("/api/webmenu",{method:"POST",headers:{"X-WebMenu":"read"},cache:"no-store"});
    if (response.status !== 200) return false;
    const value = await response.json();
    if (code.kind !== undefined && value.input.kind !== code.kind) return false;
    if (code.state !== undefined && value.input.state !== code.state) return false;
    if (code.profile !== undefined && value.profile !== code.profile) return false;
    if (code.monitor !== undefined && value.monitor !== code.monitor) return false;
    return true;
  },predicate);
  await page.getByRole("button",{name:"WebMenu",exact:true}).click();
  await page.waitForFunction(()=>document.querySelector("#wm-build").textContent.length > 0);
  await page.getByRole("button",{name:"Input Device",exact:true}).click();
  const result = {devices:[]};
  for (const kind of [1,2,3,4]) {
    await page.getByRole("combobox",{name:"Mouse Controller",exact:true}).selectOption(String(kind));
    await read({kind});
    if (kind >= 3) {
      await page.getByLabel("Device IP Address",{exact:true}).fill("192.0.2.7");
      await page.getByLabel("Device IP Address",{exact:true}).press("Tab");
      await page.getByLabel("Device Port",{exact:true}).fill("5251");
      await page.getByLabel("Device Port",{exact:true}).press("Tab");
      await page.getByLabel("Device UUID",{exact:true}).fill("A1B2C3D4");
      await page.getByLabel("Device UUID",{exact:true}).press("Tab");
    }
    await page.getByRole("button",{name:"Connect",exact:true}).click();
    await read({kind,state:3});
    await page.getByRole("button",{name:"Test Movement",exact:true}).click();
    await page.waitForFunction(()=>document.querySelector("#wm-status").textContent === "Movement test started.");
    await page.getByRole("button",{name:"Disconnect Device",exact:true}).click();
    await read({kind,state:0});
    result.devices.push({kind,connect:true,test:true,disconnect:true});
  }
  await page.getByRole("button",{name:"Profiles",exact:true}).click();
  await page.getByLabel("Profile Name",{exact:true}).fill("Browser Actions");
  await page.getByRole("button",{name:"Save Profile",exact:true}).click();
  await read({profile:"Browser Actions"});
  await page.getByRole("combobox",{name:"Saved Profiles",exact:true}).selectOption("KevqDefault");
  await read({profile:"KevqDefault"});
  result.profiles = {save:true,load:true};
  await page.getByRole("button",{name:"General",exact:true}).click();
  await page.getByRole("combobox",{name:"Overlay Monitor",exact:true}).selectOption("1");
  await read({monitor:2});
  result.monitor = true;
  await page.getByRole("button",{name:"Open Debug / Telemetry",exact:true}).click();
  await page.waitForFunction(()=>{
    const doc = document.querySelector(".wm-debug iframe").contentDocument;
    try { return !!JSON.parse(doc.getElementById("raw").textContent).version; }
    catch { return false; }
  });
  const frame = page.frameLocator(".wm-debug iframe");
  await frame.getByRole("button",{name:"Pause",exact:true}).click();
  await frame.getByRole("button",{name:"Resume",exact:true}).click();
  await page.getByRole("button",{name:"Refresh Cache Data",exact:true}).click();
  await page.waitForFunction(()=>document.querySelector("#wm-debug-status").textContent === "Cache refresh requested.");
  await page.getByRole("button",{name:"Copy Diagnostics",exact:true}).click();
  await page.locator("#wm-close-debug").click();
  result.debug = {liveJson:true,chart:true,pauseResume:true,refresh:true,copyButton:true};
  await page.reload();
  await page.getByRole("button",{name:"WebMenu",exact:true}).click();
  await page.waitForFunction(()=>document.querySelector("#wm-build").textContent.length > 0);
  await page.getByRole("button",{name:"Input Device",exact:true}).click();
  await read({kind:4,state:0});
  if (await page.getByRole("combobox",{name:"Mouse Controller",exact:true}).inputValue() !== "4")
    throw Error("selected device lost after reload");
  result.reloadPreserved = true;
  await page.getByRole("button",{name:"Connect",exact:true}).click();
  await page.locator("#wm-close").click();
  await read({kind:4,state:3});
  await page.getByRole("button",{name:"WebMenu",exact:true}).click();
  await page.getByRole("button",{name:"Input Device",exact:true}).click();
  await page.getByRole("button",{name:"Disconnect Device",exact:true}).click();
  await read({kind:4,state:0});
  result.closeDuringCommand = true;
  return result;
}
