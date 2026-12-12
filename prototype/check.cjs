const assert = require("node:assert/strict");
const { pathToFileURL } = require("node:url");
const path = require("node:path");
const { chromium } = require("playwright-core");

(async () => {
  const browser = await chromium.launch({ executablePath: process.env.CHROMIUM });
  try {
    const errors = [];
    const p = await browser.newPage({
      viewport: { width: 1344, height: 920 },
      reducedMotion: "reduce",
    });
    p.on("pageerror", (e) => {
      errors.push(e.message);
      console.error(e.message);
    });
    p.on("request", (req) => {
      if (/^https?:/.test(req.url())) errors.push("Network: " + req.url());
    });
    p.setDefaultTimeout(2500);
    const loc = (selector) => p.locator(selector),
      click = (a) =>
        loc('[data-do="' + a + '"]:visible')
          .first()
          .click();
    const changeHome = async (target) => {
      await click("customize");
      await loc(`[data-change="${target}"]`).click();
      await click("close");
    };
    const sidebarItem = async (target) => {
      const group = target.startsWith("project:") || target === "newProject" ? "projects" : "more";
      await loc('[popovertarget="' + group + '"]').click();
      await loc("#" + group + ' [data-do="' + target + '"]').click();
    };
    const submit = (id) =>
      loc("#" + id + " button:not([type=button])")
        .first()
        .click();
    const shot = async (n) => {
      if (process.env.SHOTS)
        await p.screenshot({ path: path.join(process.env.SHOTS, "is-pr-" + n + ".png") });
    };
    const check = async (name) => {
      const problems = await p.evaluate(() => {
        const bad = [];
        const visible = (e) => e.getClientRects().length;
        for (const el of document.querySelectorAll("button,input,textarea,select")) {
          if (!visible(el)) continue;
          if (!(el.getAttribute("aria-label") || el.innerText?.trim() || el.labels?.length))
            bad.push(el.outerHTML.slice(0, 100));
        }
        for (const el of document.querySelectorAll(
          "html,body,aside,main,header,.panel,dialog[open],section,.composer,form,.card",
        )) {
          if (visible(el) && el.scrollWidth > el.clientWidth + 1)
            bad.push([el.tagName, el.className, el.scrollWidth, el.clientWidth]);
        }
        return bad;
      });
      assert.deepEqual(problems, [], name + ": " + JSON.stringify(problems));
      assert.deepEqual(errors, []);
    };
    const heading = async (t) => assert.equal(await loc("main h1").innerText(), t);
    const start = () => p.goto(pathToFileURL(path.resolve(__dirname, "index.html")).href);
    await start();
    await check("home");
    assert(await loc("aside").isHidden());
    assert.equal(await loc("main .card,main .task").count(), 0);
    assert.equal(await loc(".fav").count(), 0);
    await shot("home");
    await click("toggle");
    await p.mouse.move(450, 200);
    await shot("sidebar");
    assert.equal(await loc("aside button:visible").count(), 8);
    assert.equal((await loc("aside").boundingBox()).width, 48);
    const firstTab = loc('aside [data-do="tab:0"]');
    await firstTab.hover();
    assert.match(await loc("#railHint").innerText(), /Design system/);
    await p.mouse.move(450, 200);
    await loc('aside [data-do="tab:1"]').focus();
    await p.keyboard.press("Shift+Tab");
    assert.match(await loc("#railHint").innerText(), /Design system/);
    await p.keyboard.press("Escape");
    assert((await loc("#railHint").count()) === 0);
    await click("collapse");
    await check("expanded sidebar");
    assert(await loc("aside footer .space").isVisible());
    await shot("expanded");
    await click("collapse");
    await click("toggle");
    await loc("#composer input").focus();
    assert(await loc(".send").isHidden());
    await loc("#composer input").fill("   ");
    assert(await loc(".send").isHidden());
    await loc("#composer input").fill("Understanding browser tabs");
    await shot("typed");
    await p.keyboard.press("Tab");
    assert(await loc(".send").evaluate((el) => el === document.activeElement));
    await p.keyboard.press("Shift+Tab");
    assert(await loc("#composer input").evaluate((el) => el === document.activeElement));
    await p.keyboard.press("Shift+Tab");
    assert(await loc(".mode select").evaluate((el) => el === document.activeElement));
    await p.keyboard.press("Tab");
    await changeHome("dark");
    await loc("#composer input").fill("");
    await shot("dark");
    await loc(".mode select").selectOption("1");
    await shot("ask");
    await loc(".mode select").selectOption("0");
    await changeHome("dark");
    assert.equal(await loc(".scene").count(), 0);
    await click("customize");
    await loc('[data-change="effects"]').check();
    await loc('[data-change="section:1"]').uncheck();
    await loc('[data-change="section:2"]').uncheck();
    await click("close");
    assert(await loc(".scene").isVisible());
    assert.equal(await loc("main .card,main .task").count(), 0);
    await check("optional landscape");
    await click("customize");
    await loc('[data-change="effects"]').uncheck();
    await loc('[data-change="section:1"]').check();
    await loc('[data-change="section:2"]').check();
    await click("close");
    await click("toggle");
    await click("collapse");
    await check("sidebar");
    assert.equal(await loc("aside [popover]:visible").count(), 0);
    await loc('[popovertarget="projects"]').focus();
    await p.keyboard.press("Enter");
    await p.keyboard.press("Tab");
    assert.equal(await p.evaluate(() => document.activeElement.dataset.do), "project:0");
    await p.keyboard.press("Escape");
    assert(await loc("#projects").isHidden());
    await click("collapse");
    await check("rail");
    await loc('[popovertarget="more"]').click();
    await check("rail menu");
    await shot("rail-menu");
    assert(await loc('#more [data-do="Tasks"] span').isVisible());
    await p.keyboard.press("Escape");
    await click("toggle");
    await check("hidden");
    await click("toggle");
    await loc("#composer input").fill("Review landing page");
    await p.keyboard.press("Enter");
    await heading("Review landing page");
    await click("move:7");
    await click("assign:7:0");
    await heading("Island redesign");
    await shot("project");
    await click("tab:7");
    await click("use:7");
    await loc("#ask textarea").fill("Which patterns work?");
    await submit("ask");
    await check("panel");
    await shot("panel");
    await click("Models");
    await click("model:1");
    assert.equal(await loc(".panel [data-do=Models]").innerText(), "ACP agent");
    await click("Agent");
    await heading("Agent");
    await click("Research");
    await heading("Research");
    assert.equal(await loc("#research input").inputValue(), "Which patterns work?");
    await loc("#research textarea").fill("Review onboarding");
    await click("sources");
    await loc('[data-change="source:1"]').check();
    await click("doneSources");
    await check("plan");
    await shot("plan");
    await submit("research");
    await heading("Which patterns work?");
    assert.equal(await loc('main [data-do^="tab:"]').count(), 2);
    await loc("#edit textarea").fill("Saved report text");
    await click("theme");
    assert.equal(await loc("#edit textarea").inputValue(), "Saved report text");
    await submit("edit");
    await shot("report");
    await click("theme");
    await sidebarItem("Library");
    await shot("library");
    await click("report:6");
    assert.equal(await loc("#edit textarea").inputValue(), "Saved report text");
    await loc("#edit textarea").fill("Current draft");
    await click("versions:6");
    await click("restore:6:0");
    assert.match(await loc("#edit textarea").inputValue(), /Summary/);
    await loc("#edit textarea").fill("Earlier draft");
    await click("versions:6");
    await click("restore:6:1");
    assert.equal(await loc("#edit textarea").inputValue(), "Current draft");
    await click("versions:6");
    await click("restore:6:0");
    assert.equal(await loc("#edit textarea").inputValue(), "Earlier draft");
    await click("New tab");
    await click("task:0");
    await loc('[data-change="taskModel:0"]').selectOption("Provider API");
    await loc('[data-change="permission:0"]').check();
    await shot("task");
    await click("stop:0");
    await sidebarItem("Tasks");
    assert.match(await loc("main").innerText(), /Stopped/);
    assert.match(await loc("main").innerText(), /36%/);
    await click("task:1");
    assert.equal(await loc('[data-change="taskModel:1"]').inputValue(), "ACP agent");
    assert(!(await loc('[data-change="permission:1"]').isChecked()));
    await sidebarItem("Tasks");
    await click("task:0");
    assert.equal(await loc('[data-change="taskModel:0"]').inputValue(), "Provider API");
    assert(await loc('[data-change="permission:0"]').isChecked());
    await click("stop:0");
    assert.match(await loc("main").innerText(), /68%/);
    await sidebarItem("Settings");
    await click("Memory");
    await submit("remember");
    await click("forget:0");
    await click("remove:0");
    assert.match(await loc("main").innerText(), /Removed/);
    await sidebarItem("Automations");
    await loc("#automation [name=title]").fill("Morning summary");
    await submit("automation");
    await loc('[data-change="auto:0"]').uncheck();
    assert.match(await loc("main").innerText(), /Paused/);
    await sidebarItem("Settings");
    await sidebarItem("Welcome");
    await heading("Welcome to Island");
    await loc("aside footer .space").click();
    await click("addSpace");
    await loc("#spaceForm input").fill("Work");
    await submit("spaceForm");
    await click("collapse");
    assert.equal(await loc("aside .space").innerText(), "Work");
    await sidebarItem("newProject");
    await loc("#projectForm input").fill("Site");
    await submit("projectForm");
    await heading("Site");
    await click("New tab");
    await click("customize");
    await loc("[data-change=accent]").selectOption("forest");
    await loc('[data-change="section:0"]').uncheck();
    await click("close");
    assert.equal(await loc(".fav").count(), 0);
    await click("spaces");
    await click("space:0");
    await loc("#composer input").fill("Explore");
    await loc(".mode select").selectOption("2");
    assert.equal(await loc("#composer input").inputValue(), "Explore");
    await loc("#composer input").fill("Explore navigation");
    await submit("composer");
    await heading("Research");
    await sidebarItem("project:1");
    await click("panel");
    assert.equal(await loc(".panel [data-do=sources]").innerText(), "Choose sources");
    assert.equal(await loc(".panel [data-do=Models]").innerText(), "Local model");
    await sidebarItem("project:0");
    await click("panel");
    assert.match(await loc(".panel [data-do=sources]").innerText(), /Review landing page/);
    await click("sources");
    await loc('[data-change="source:7"]').uncheck();
    await p.keyboard.press("Escape");
    assert.match(await loc(".panel [data-do=sources]").innerText(), /Review landing page/);
    await click("panel");
    await click("command");
    await loc("#command input").fill("Question from the command bar");
    await loc("#command [name=ask]").click();
    assert.match(await loc("main .bubble").innerText(), /command bar/);
    await click("New tab");
    await loc(".mode select").selectOption("1");
    await loc("#composer input").pressSequentially("@");
    assert(await loc("dialog").isVisible());
    await click("doneSources");
    await sidebarItem("Library");
    await click("newArtifact");
    await click("example:1");
    await loc("#edit textarea").fill("Item | Priority");
    const download = p.waitForEvent("download");
    await click("export:7");
    const exported = await download;
    assert.equal(require("node:fs").readFileSync(await exported.path(), "utf8"), "Item | Priority");
    await click("New tab");
    await click("customize");
    await loc('[data-change="section:0"]').uncheck();
    await click("close");
    await check("hidden favorites");
    await click("New tab");
    await p.evaluate(() => (document.documentElement.style.zoom = "2"));
    await check("200% CSS zoom");
    await p.evaluate(() => (document.documentElement.style.zoom = "1"));
    await p.setViewportSize({ width: 320, height: 760 });
    await p.waitForSelector("body.hidden");
    await check("narrow resize");
    await click("toggle");
    await p.keyboard.press("Escape");
    assert(await loc("aside").isHidden());
    await p.setViewportSize({ width: 1344, height: 920 });
    await p.waitForSelector("body.hidden");
    await click("toggle");
    await click("collapse");
    for (const palette of ["paper", "graphite", "pine", "violet", "ocean", "forest"]) {
      await click("customize");
      await loc("[data-change=accent]").selectOption(palette);
      await click("close");
      for (const theme of ["light", "dark"]) {
        if (theme === "dark") await changeHome("dark");
        assert(await loc("body." + palette).count());
        await p.mouse.move(0, 0);
        if (["paper", "graphite", "pine"].includes(palette)) await shot(palette + "-" + theme);
        const ratios = await p.evaluate(() => {
          const ctx = document.createElement("canvas").getContext("2d");
          function luminance(c) {
            ctx.fillStyle = c;
            ctx.fillRect(0, 0, 1, 1);
            return Array.from(ctx.getImageData(0, 0, 1, 1).data)
              .slice(0, 3)
              .reduce((sum, n, i) => {
                const v = n / 255;
                return (
                  sum +
                  (0.2126 * (i === 0) + 0.7152 * (i === 1) + 0.0722 * (i === 2)) *
                    (v <= 0.04045 ? v / 12.92 : ((v + 0.055) / 1.055) ** 2.4)
                );
              }, 0.05);
          }
          function measure(sel, pseudo) {
            let el = document.querySelector(sel);
            const fg = luminance(getComputedStyle(el, pseudo).color);
            while (getComputedStyle(el).backgroundColor === "rgba(0, 0, 0, 0)")
              el = el.parentElement;
            const bg = luminance(getComputedStyle(el).backgroundColor);
            return Math.max(fg / bg, bg / fg);
          }
          return [
            measure("#composer input", "::placeholder"),
            measure(".mode"),
            measure("aside footer > .row"),
            measure(".card small"),
            measure(".task small"),
          ];
        });
        console.log(
          palette,
          theme,
          ratios.map((x) => x.toFixed(2)),
        );
        assert(ratios.every((x) => x >= 4.5 && x <= 21));
      }
      await changeHome("dark");
    }
    await start();
    await click("toggle");
    await changeHome("section:0");
    for (let i = 0; i < 2; i++) {
      await click("fav:0");
      await click("New tab");
    }
    for (const [tabId, number] of [
      [7, 4],
      [8, 5],
    ]) {
      const tab = loc(`aside [data-do="tab:${tabId}"]`);
      await tab.hover();
      assert.equal(await loc("#railHint").innerText(), number + " · Figma");
      assert.equal(await tab.getAttribute("aria-label"), number + " · Figma");
    }
    await start();
    await click("toggle");
    const navOrder = async () =>
      loc("aside nav button:visible").evaluateAll((buttons) => buttons.map((b) => b.dataset.do));
    assert.deepEqual(await navOrder(), ["tab:0", "tab:1", "tab:2", "New tab"]);
    await sidebarItem("groups");
    await click("editGroup");
    await loc("#groupForm input[name=title]").fill("Studio tabs");
    await submit("groupForm");
    assert(await loc("dialog").isVisible());
    const chooseTab = (i) => loc('#groupForm input[value="' + i + '"]').check();
    await chooseTab(0);
    await chooseTab(2);
    await submit("groupForm");
    assert.deepEqual(await navOrder(), ["fold:0", "tab:0", "tab:2", "tab:1", "New tab"]);
    await click("fold:0");
    assert.deepEqual(await navOrder(), ["fold:0", "tab:1", "New tab"]);
    await p.keyboard.press("Enter");
    await click("collapse");
    await p.mouse.move(350, 200);
    await p.mouse.move(800, 500);
    await shot("groups");
    await loc('aside [data-do="tab:0"]').focus();
    await p.keyboard.press("Shift+F10");
    assert(await loc('[data-do="leave:0"]').isVisible());
    await p.keyboard.press("Escape");
    await loc('aside [data-do="tab:1"]').click({ button: "right" });
    await click("join:1:0");
    assert.equal(await loc(".members button").count(), 3);
    await loc('aside [data-do="tab:2"]').click({ button: "right" });
    await click("leave:2");
    await sidebarItem("groups");
    await click("editGroup:0");
    await loc("#groupForm input[name=title]").fill("Design");
    await submit("groupForm");
    assert.equal(await loc(".group-toggle span").innerText(), "Design");
    await click("tab:0");
    await click("move:0");
    await click("assign:0:1");
    assert.equal(await loc(".members button").count(), 1);
    await sidebarItem("groups");
    await click("editGroup:0");
    await click("ungroup:0");
    assert.deepEqual(await navOrder(), ["tab:1", "tab:2", "New tab"]);
    console.log("Tab groups and core workflows passed");
    for (const width of [320, 640, 1024]) {
      await p.setViewportSize({ width, height: 760 });
      await start();
      if (width === 320) {
        await changeHome("dark");
        await shot("small");
        await click("toggle");
        await check("drawer");
        await shot("drawer");
        await sidebarItem("groups");
        await click("editGroup");
        await loc("#groupForm input[name=title]").fill("Work");
        await chooseTab(0);
        await submit("groupForm");
        await click("fold:0");
        await check("narrow tab groups");
        assert(await loc('aside [data-do="tab:0"]').isHidden());
        assert.equal((await navOrder()).at(-1), "New tab");
        await click("fold:0");
        await loc('[popovertarget="more"]').click();
        await p.keyboard.press("Escape");
        assert(await loc("aside").isVisible());
        assert(await loc("#more").isHidden());
        await click("collapse");
      }
      await check("start " + width);
      await changeHome("section:0");
      await click("fav:0");
      await loc("article p")
        .first()
        .evaluate((el) => window.getSelection().selectAllChildren(el));
      await click("selection");
      assert.match(await loc("#ask textarea").inputValue(), /Move a tab into a project/);
      await navigateHome();
      async function navigateHome() {
        if (await loc("aside").isHidden()) await click("toggle");
        await click("New tab");
      }
      const navigate = async (a) => {
        if (await loc("aside").isHidden()) await click("toggle");
        if (a.startsWith("tab:")) await click(a);
        else await sidebarItem(a);
      };
      await loc(".mode select").selectOption("1");
      await loc("#composer input").fill("Test agent");
      await submit("composer");
      await check("agent");
      if (width >= 900) await click("Agent");
      await click("Research");
      await check("research");
      await submit("research");
      await check("report");
      await navigate("Library");
      await check("library");
      for (let i = 0; i < 6; i++) {
        await click("report:" + i);
        await check("artifact " + i);
        await click("back");
      }
      for (const a of [
        "Tasks",
        "task:0",
        "Automations",
        "Settings",
        "Memory",
        "Welcome",
        "Models",
        "project:0",
        "tab:0",
      ]) {
        if (a === "Memory" || a === "Models" || a === "task:0") await click(a);
        else await navigate(a);
        await check(a + " " + width);
      }
      console.log(width + "px passed");
    }
    assert.deepEqual(errors, []);
  } finally {
    await browser.close();
  }
})();
