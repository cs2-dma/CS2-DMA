async page => {
  const groups = [
    ["ESP", [
      ["esp","Enable ESP"], ["bones","Skeleton"], ["team","Show Teammates"],
      ["flags","Player Flags"], ["visibility","Visibility Colors"],
      ["weapon","Weapon Label"], ["bomb","Bomb ESP"]
    ]],
    ["Radar", [["radar","Enable Radar"]]],
    ["World", [["world","World ESP"], ["items","Dropped Items"], ["helper","Grenade Helper"]]],
    ["Target", [["target","Enable Target"], ["aim","Aim assistance"], ["trigger","Triggerbot"]]]
  ];
  const results = [];
  const peer = await page.context().newPage();
  const openMenu = async view => {
    await view.bringToFront();
    await view.getByRole("button",{name:"WebMenu",exact:true}).click();
    await view.locator('[data-value="motion"]').waitFor({state:"visible"});
    await view.waitForFunction(() => document.querySelector('#wm-build').textContent.length > 0);
  };
  const confirmed = async (view,key,value) => {
    await view.waitForFunction(async ({key,value}) => {
      const response = await fetch("/api/webmenu",{
        method:"POST",headers:{"X-WebMenu":"read"},cache:"no-store"
      });
      return response.status === 200 && (await response.json())[key] === value;
    },{key,value});
  };
  const visibleState = async (view,key,value) => {
    await view.waitForFunction(({key,value}) => {
      const control = document.querySelector('[data-value="' + key + '"]');
      return control && !control.disabled && control.checked === value;
    },{key,value});
  };
  try {
    await peer.goto(page.url());
    await openMenu(peer);
    await openMenu(page);
    for (const [section,toggles] of groups) {
      for (const view of [page,peer]) {
        await view.bringToFront();
        await view.getByRole("button",{name:section,exact:true}).click();
      }
      for (const [key,label] of toggles) {
        await page.bringToFront();
        const control = page.getByRole("switch",{name:label,exact:true});
        if (await control.count() !== 1 || !await control.isEnabled())
          throw Error(key + " is not a unique editable switch");
        const initial = await control.isChecked();
        await control.setChecked(!initial);
        await confirmed(page,key,!initial);
        await peer.bringToFront();
        await visibleState(peer,key,!initial);
        const remote = peer.getByRole("switch",{name:label,exact:true});
        await remote.setChecked(initial);
        await confirmed(peer,key,initial);
        await page.bringToFront();
        await visibleState(page,key,initial);
        results.push({key,enabled:true,browserToServer:true,peerUpdated:true,reverseSync:true});
      }
    }
    await page.getByRole("button",{name:"ESP",exact:true}).click();
    const esp = page.getByRole("switch",{name:"Enable ESP",exact:true});
    const initial = await esp.isChecked();
    await esp.setChecked(!initial);
    await esp.setChecked(initial);
    await esp.setChecked(!initial);
    await confirmed(page,"esp",!initial);
    await page.reload();
    await openMenu(page);
    await page.getByRole("button",{name:"ESP",exact:true}).click();
    await visibleState(page,"esp",!initial);
    await page.getByRole("switch",{name:"Enable ESP",exact:true}).setChecked(initial);
    await confirmed(page,"esp",initial);
    const indicators = await page.locator("[data-indicator],.wm-state").count();
    if (indicators) throw Error("read-only toggle placeholders remain");
    return {switches:results,rapidClicks:true,reloadPreserved:true,readOnlyPlaceholders:indicators};
  } finally {
    await peer.close();
    await page.bringToFront();
  }
}
