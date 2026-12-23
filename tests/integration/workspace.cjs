// Run from the root with a local macOS build and playwright-core on NODE_PATH.
// Exercise only the test process and the synthetic session created below.
const { chromium } = require("playwright-core");
const { spawn } = require("node:child_process");
const { once } = require("node:events");
const { mkdtempSync, mkdirSync, writeFileSync, readFileSync } = require("node:fs");
const path = require("node:path");
const { tmpdir } = require("node:os");
const assert = require("node:assert/strict");

const home = mkdtempSync(path.join(tmpdir(), "island-workspace-"));
const data = path.join(home, "Library/Application Support/Island");
mkdirSync(data, { recursive: true });
function write(name, value) {
  writeFileSync(path.join(data, name), JSON.stringify(value));
}
write("prefs.json", {
  version: 1,
  theme: "light",
  onboarding_completed: true,
  auto_check_updates: false,
});
write("session.json", {
  version: 1,
  active_space_id: 1,
  spaces: [
    {
      id: 1,
      name: "Studio",
      color_argb: 4278255360,
      active_tab_id: 3,
      tabs: [1, 2, 3].map((id) => ({ id, url: "" })),
    },
  ],
});

write("bookmarks.json", {
  version: 2,
  next_id: 5,
  global_favorite_ids: [2],
  space_favorite_ids: { "1": [3], "2": [4] },
  folders: [{ id: 1, name: "Library", bookmark_ids: [2, 3, 4] }],
  bookmarks: [
    { id: 2, title: "Global", url: "https://example.org/global" },
    { id: 3, title: "Studio link", url: "https://example.org/studio" },
    { id: 4, title: "Other space", url: "https://example.org/other" },
  ],
});
write("reports.json", {
  version: 1,
  reports: [
    {
      id: "r123",
      title: "Decisions",
      question: "What changed?",
      created_ms: 123,
      markdown: "Initial",
    },
  ],
});

async function run(restored, source = "") {
  const agent = path.resolve("tests/agent/fixtures/fake_acp_agent.py");
  const trace = path.join(home, "synthetic-inputs.jsonl");
  function sourceFor(question) {
    const prompts = readFileSync(trace, "utf8").trim().split("\n").map(line => JSON.parse(line));
    const input = prompts.find(blocks => blocks.at(-1).text === question);
    assert(input && input.length === 2);
    return input[0].text;
  }
  const proc = spawn(
    "build/src/main/island_browser.app/Contents/MacOS/island_browser",
    [
      "-ApplePersistenceIgnoreState",
      "YES",
      "--island-dev-remote-debugging=" + (20000 + (process.pid % 20000)),
      restored ? "--island-dev-actions=wait:1" : "--island-dev-actions=wait:3,tab_overview",
      source ? "--island-dev-delay=40" : restored ? "--island-dev-delay=16" : "--island-dev-delay=14",
      "--island-dev-capture=" + path.join(home, "workspace.png"),
    ],
    { env: { ...process.env, HOME: home, ISLAND_AGENT_COMMAND: 'python3 "' + agent + '" --workspace "' + trace + '"' }, stdio: ["ignore", "ignore", "pipe"] },
  );
  const done = once(proc, "exit");
  const stop = setTimeout(() => proc.kill("SIGTERM"), source ? 50000 : 35000);
  const errors = [];
  let browser;
  try {
    const endpoint = await new Promise((resolve, reject) => {
      proc.stderr.on("data", (data) => {
        const match =
          /DevTools listening on (ws:\/\/127\.0\.0\.1:\d+\/devtools\/browser\/[\w-]+)/.exec(data);
        if (match) resolve(match[1]);
      });
      done.then(() => reject(Error("Test process stopped before exposing its own endpoint")));
    });
    browser = await chromium.connectOverCDP(endpoint);
    const context = browser.contexts()[0];
    const pageWith = async (selector) => {
      for (let i = 0; i < 180; i++) {
        for (const page of context.pages()) {
          if (
            await page
              .locator(selector)
              .isVisible()
              .catch(() => false)
          )
            return page;
        }
        await new Promise((resolve) => setTimeout(resolve, 100));
      }
      throw Error("No page with " + selector);
    };
    if (source) {
      const fixture = await pageWith("#fixture");
      const page = await pageWith("#spaces");
      page.setDefaultTimeout(4500);
      await page.getByRole("button", { name: "Automations" }).click();
      const form = page.locator("#workflow-form");
      await form.locator("input[type=text]").fill("Local capture");
      await form.getByText("Create").click();
      assert.equal(await page.locator("#workflow-list article").count(), 0);
      await form.locator("input[type=checkbox]").check();
      await form.getByText("Create").click();
      const list = page.locator("#workflow-list");
      await list.locator("article").waitFor();
      await list.getByText("Saved report", {exact: false}).waitFor({state: "attached"});
      await list.getByText("Pause", {exact: true}).click();
      await list.getByText("Resume").click();
      await list.getByText("Run now").waitFor();
      await fixture.locator("#fixture").evaluate(node => node.textContent = "Second version");
      await page.waitForFunction(() => document.getElementById("workflow-list")
        .textContent.split("Saved report").length === 3, null, {timeout: 32000});
      await fixture.evaluate(() => history.pushState(null, "", "/other"));
      await list.getByText("Run now").click();
      await page.waitForSelector("#workflow-error:not(:empty)");
      await page.click("#workflow-done");
      await page.getByRole("button", { name: "Local capture", exact: true }).first().click();
      const report = await pageWith("#edit");
      report.setDefaultTimeout(3500);
      await report.click("#sources summary");
      assert.deepEqual(await report.locator("#sources button").allTextContents(), [source]);
      const opened = context.waitForEvent("page", { timeout: 5000 });
      await report.click("#sources button");
      const reopened = await opened;
      await reopened.waitForURL(source, { timeout: 4000 });
      assert.equal(await reopened.innerText("#fixture"), "First version");
      const [code] = await done;
      assert.equal(code, 0);
      const project = JSON.parse(readFileSync(path.join(data, "session.json"))).spaces[0].workspace[0];
      assert.equal(project.reports.length, 2);
      assert.equal(project.workflows[0].url, source);
      const reports = JSON.parse(readFileSync(path.join(data, "reports.json"))).reports;
      assert.deepEqual(reports[0].sources, [source]);
      assert.match(reports[0].markdown, /Second version/);
      assert.match(reports[1].markdown, /First version/);
      console.log("Native automations passed", home);
      return;
    }
    if (restored) {
      const homePage = await pageWith("#switch");
      homePage.setDefaultTimeout(3000);
      assert(await homePage.locator("#projects").isHidden());
      await homePage.waitForSelector('#sidebar[aria-label="Show sidebar"]');
      const width = await homePage.evaluate(() => innerWidth);
      await homePage.click("#sidebar");
      await homePage.waitForSelector('#sidebar[aria-label="Hide sidebar"]');
      await homePage.waitForFunction(w => innerWidth < w - 40, width);
      await homePage.click("#sidebar");
      await homePage.waitForFunction(w => innerWidth === w, width);
      await homePage.click("#agent-toggle");
      await homePage.waitForSelector('#agent-toggle[aria-label="Close agent"]');
      await homePage.waitForFunction(w => innerWidth < w - 100, width);
      await homePage.click("#agent-toggle");
      await homePage.waitForFunction(w => innerWidth === w, width);
      await homePage.click("#customize");
      await homePage.click('[data-section="projects"]');
      await homePage.click('[data-section="tasks"]');
      await homePage.click('[data-section="favorites"]');
      await homePage.keyboard.press("Escape");
      await homePage.waitForSelector("#favorites button:has-text('Studio link')");
      assert.deepEqual(await homePage.locator("#favorites button").allTextContents(), ["Global", "Studio link"]);
      await homePage.click("#projects button:has-text('Design')");
      const overview = await pageWith("#spaces");
      await overview.waitForSelector(".collection strong:has-text('Design')", { timeout: 3000 });
      assert.equal(await overview.locator(".card").count(), 2);
      assert.equal(await overview.getByText("Read", { exact: true }).count(), 0);
      overview.setDefaultTimeout(3000);
      overview.on("pageerror", (e) => errors.push(e.message));
      async function independent(question, choice) {
        await overview.getByRole("button", { name: "Ask Agent" }).click();
        assert.equal(await overview.inputValue("#provider"), "configured");
        await overview.getByText(choice, { exact: true }).click();
        await overview.fill("#question", question);
        await overview.click("#ask button[type=submit]");
        await overview.waitForSelector("#run-status:has-text('waiting')", { timeout: 5000 });
        assert(await overview.locator("#run-log .reply strong").isVisible());
        assert(!(await overview.innerText("#run-log")).includes("<memory>"));
        return sourceFor(question);
      }
      const first = await independent("First comparison", "Project notes");
      assert(first.includes("Local notes"));
      assert(!first.includes("Prefer short reports"));
      await overview.click("#run-close");
      const second = await independent("Second comparison", "Memory · Prefer short reports");
      assert(!second.includes("Local notes"));
      assert(!second.includes("First comparison"));
      await overview.click("#run-close");
      await overview.waitForSelector(".collection button:has-text('Second comparison / waiting')");
      await overview.locator(".collection").filter({ hasText: "First comparison" })
        .getByRole("button", { name: "Stop" }).click();
      await overview.waitForSelector(".collection button:has-text('First comparison / cancelled')");
      // Let the last queued UI refresh finish while All tabs still covers the new tab.
      await overview.waitForTimeout(150);
      await overview.click("#close");
      await homePage.click("#tasks button:has-text('Second comparison')");
      await overview.waitForSelector("#run-status:has-text('waiting')");
      await overview.locator("#run").getByRole("button", { name: "Deny" }).click();
      await overview.waitForSelector("#run-status:has-text('done')");
      assert((await overview.innerText("#run-status")).includes("Fake Agent"));
      assert.equal(await overview.locator("#run-log .reply li").count(), 2);
      assert.equal(await overview.locator("#run-log .reply table tbody tr").count(), 2);
      assert.equal(await overview.locator("#run-log .decision").innerText(), "List open tabs · Denied");
      await overview.locator("#run").screenshot({ path: path.join(home, "project.png") });
      await overview.click("#run-save");
      await overview.waitForSelector("#run-save:has-text('Saved to project')");
      await overview.click("#run-close");
      await overview.click(".collection button:has-text('First comparison / cancelled')");
      await overview.click("#run-continue");
      await overview.getByText("Previous answer", { exact: true }).click();
      await overview.fill("#question", "Continue first");
      await overview.click("#ask button[type=submit]");
      await overview.waitForSelector("#run-status:has-text('waiting')", { timeout: 5000 });
      const resumed = sourceFor("Continue first");
      assert(resumed.includes("**Compact view**"), resumed);
      assert(!resumed.includes("Layout comparison"), resumed);
      await overview.click("#run-action");
      await overview.waitForSelector("#run-status:has-text('cancelled')");
      await overview.click("#run-close");
      await overview.getByRole("button", { name: "Ask Agent" }).click();
      await overview.selectOption("#provider", "panel");
      await overview.getByText("Memory · Prefer short reports").click();
      await overview.fill("#question", "Compare layouts");
      await overview.getByRole("button", { name: "Send", exact: true }).click();
      const panel = await pageWith("#log");
      await panel.waitForSelector("#log .agent h3:has-text('Layout comparison')", { timeout: 5000 });
      const reply = sourceFor("Compare layouts");
      assert(reply.includes("Prefer short reports"), reply);
      assert(!reply.includes("Local notes"), reply);
      assert(!reply.includes("Temporary entry"), reply);
      await homePage.click("#tasks button:has-text('Compare layouts')");
      await panel.waitForSelector("#tasks [data-task]:focus", { timeout: 2000 });
      await panel.getByRole("button", { name: "Deny", exact: true }).click({ timeout: 2000 });
      await homePage.waitForSelector("#tasks", { state: "hidden" });
      assert.equal(await panel.locator("#log .resolved").innerText(), "List open tabs · Denied");
      assert.equal(await panel.locator("#log .card.ask, #log .tool").count(), 0);
      assert.equal(await panel.locator("#log .agent table").count(), 1);
      assert(!(await panel.innerText("#log")).includes("<memory>"));
      const bubble = await panel.locator("#log .user .bubble").boundingBox();
      assert(bubble && bubble.height < 50);
      await panel.locator("#log").screenshot({ path: path.join(home, "panel.png") });
      const [code] = await done;
      assert.equal(code, 0);
      const session = JSON.parse(readFileSync(path.join(data, "session.json")));
      assert.deepEqual(errors, []);
      const result = JSON.parse(readFileSync(path.join(data, "reports.json"))).reports[0];
      assert.equal(result.question, "Second comparison");
      assert(result.markdown.includes("### Layout comparison"));
      assert(!result.markdown.includes("First comparison"));
      assert(session.spaces[0].workspace[0].reports.includes(result.id));
      assert.deepEqual(session.spaces[0].workspace[0].memory, [
        "Prefer short reports", "First comparison", "Second comparison", "Continue first", "Compare layouts",
      ]);
      console.log("Restored workspace and local ACP source selection passed");
      return;
    }
    const start = await pageWith("#switch");
    start.on("pageerror", (e) => errors.push(e.message));
    start.setDefaultTimeout(2000);
    assert(await start.locator("#go").isHidden());
    await start.click("#switch");
    await start.click('[data-mode="agent"]');
    assert.equal(await start.locator("#q").getAttribute("placeholder"), "Ask the agent anything");
    await start.click("#switch");
    await start.click('[data-mode="search"]');
    await start.fill("#q", "example.org");
    assert(await start.locator("#go").isVisible());
    await start.fill("#q", "");
    const page = await pageWith("#spaces");
    page.on("pageerror", (e) => errors.push(e.message));
    page.setDefaultTimeout(2200);
    const button = (name) => page.getByRole("button", { name, exact: true });
    await button("New project").click();
    await page.fill("#name", "Design");
    await page.fill("#notes", "Local notes");
    await page.locator("#members [name=report]").check();
    await page.locator("#members input").first().check();
    await button("Save").click();
    await button("Memory").click();
    assert.equal(await page.isChecked("#automatic"), false);
    await page.fill("#suggestion", "Temporary entry");
    await button("Approve and save").click();
    await button("Remove").click();
    await button("Confirm removal").click();
    await page.waitForSelector("#memories div", { state: "detached" });
    await page.fill("#suggestion", "Prefer short reports");
    await button("Approve and save").click();
    await page.waitForSelector("#memories span:has-text('Prefer short reports')");
    await page.check("#automatic");
    await page.waitForFunction(() => document.querySelector("#history").textContent.includes("saving on"));
    await button("Done").click();
    await button("Ask Agent").click();
    assert.equal(await page.locator("#sources input").count(), 2);
    assert(await page.getByText("Memory · Prefer short reports").isVisible());
    assert.equal(await page.locator("#sources input:checked").count(), 0);
    await button("Cancel").click();
    await page.locator(".collection button").first().click();
    await page.waitForSelector(".collection [aria-expanded=false]");
    assert.equal(await page.locator(".card").count(), 1);
    await button("New group").click();
    await page.fill("#name", "Read");
    await page.locator("#members input").last().uncheck();
    await page.locator("#members input").nth(1).check();
    await button("Save").click();
    await page.waitForSelector(".collection button:has-text('Read')");
    await page.locator(".collection [aria-expanded=false]").click();
    await button("Decisions").click();
    const report = await pageWith("#edit");
    report.setDefaultTimeout(2200);
    report.on("pageerror", (e) => errors.push(e.message));
    await report.waitForFunction(() => getComputedStyle(document.body).backgroundImage.includes("linear-gradient"));
    assert(await report.locator("#sources").isHidden());
    await report.click("#edit");
    await report.fill("#draft", "Revised");
    await report.click("#commit");
    await report.waitForSelector("#doc:has-text('Revised')");
    await report.click("#edit");
    await report.selectOption("#versions", "1");
    assert.equal(await report.inputValue("#draft"), "Initial");
    await report.click("#commit");
    await report.waitForSelector("#doc:has-text('Initial')");
    assert.deepEqual(errors, []);
    const [exitCode] = await done;
    assert.equal(exitCode, 0);
    const session = JSON.parse(readFileSync(path.join(data, "session.json")));
    assert(session.spaces[0].tabs.every((tab) => tab.url === ""));
    const [project, group] = session.spaces[0].workspace;
    assert.deepEqual(project.members, ["1", "3"]);
    assert.equal(project.notes, "Local notes");
    assert.deepEqual(project.memory, ["Prefer short reports"]);
    assert.equal(project.auto_memory, true);
    assert.equal(project.memory_log.length, 4);
    assert.deepEqual(group.memory, []);
    assert.equal(project.collapsed, false);
    assert.deepEqual(project.reports, ["r123"]);
    const stored = JSON.parse(readFileSync(path.join(data, "reports.json"))).reports[0];
    assert.equal(stored.markdown, "Initial");
    assert.deepEqual(stored.history, ["Revised", "Initial"]);
    assert.deepEqual(group.members, ["2"]);
    console.log("Native workspace passed", home);
  } finally {
    if (browser) await browser.close().catch(() => {});
    if (proc.exitCode === null) await done;
    clearTimeout(stop);
  }
}
async function workflows() {
  const server = require("node:http").createServer((req, res) => {
    res.writeHead(200, {"Content-Type": "text/html"});
    res.end('<title>Fixture</title><p id="fixture">First version</p>');
  });
  server.listen(0, "127.0.0.1");
  await once(server, "listening");
  try {
    const url = "http://127.0.0.1:" + server.address().port + "/";
    write("session.json", { version: 1, active_space_id: 1, spaces: [{
      id: 1, name: "Studio", color_argb: 4278255360, active_tab_id: 1, tabs: [{ id: 1, url }],
      workspace: [{ name: "Design", project: true, members: ["1"] }]
    }] });
    await run(false, url);
  } finally {
    server.close();
  }
}
(process.argv.includes("--workflows") ? workflows() : run(false).then(() => run(true))).catch((error) => {
  console.error(home, error);
  process.exitCode = 1;
});
