const $ = (s) => document.querySelector(s);
const esc = (s) =>
  String(s)
    .replaceAll("&", "&amp;")
    .replaceAll("<", "&lt;")
    .replaceAll(">", "&gt;")
    .replaceAll('"', "&quot;");
const button = (action, label, glyph = "", cls = "", extra = "") =>
  `<button type="button" class="${cls}" data-do="${action}">${glyph ? icon(glyph) : ""}<span>${esc(label)}</span>${extra}</button>`;
const tool = (action, title, glyph) =>
  `<button type="button" data-do="${action}" title="${title}" aria-label="${title}">${icon(glyph)}</button>`;
const row = (a, t, g) => button(a, t, g, "row");
const models = ["Local model", "ACP agent", "Provider API"];
const initial = () => ({
  projects: ["Island redesign", "User research", "Inspiration"],
  tabs: [
    ["Figma", "Design system – Figma"],
    ["Linear", "Sprint board – Linear"],
    ["Notion", "Team wiki – Notion"],
    ["Figma", "Navigation concepts", 0],
    ["Linear", "New tab exploration", 0],
    ["Notion", "Interview notes", 1],
    ["Dribbble", "Mobile inspiration", 2],
  ],
  contexts: [],
  groups: [],
  tasks: [
    { title: "Explore onboarding patterns", progress: 68, project: 0, model: models[0] },
    { title: "Compare design tools", progress: 36, project: 1, model: models[1] },
  ],
  reports: [],
  activity: [],
  permissions: {},
  memory: [],
  logs: [],
  autos: [],
  mode: 0,
});
const spaces = {
  Studio: initial(),
  Personal: { ...initial(), tabs: [], projects: ["Travel"], tasks: [] },
};
spaces.Studio.reports = examples.map(([type, title, text], i) =>
  artifact(type, title, text, i % 3),
);
let space = "Studio",
  s = spaces[space],
  side = "hidden",
  panel = false;
let dark = false,
  accent = "graphite",
  effects = false,
  sections = [false, false, false],
  favs = ["Figma", "Notion", "Linear", "Gmail", "YouTube", "Dribbble"];
let historyStack = ["New tab"],
  index = 0,
  view = "New tab",
  project = 0,
  pendingSources = [],
  returnPanel = false;
function context() {
  return (s.contexts[project] ??= {
    sources: [],
    question: "",
    draft: "",
    model: "Local model",
    plan: "",
  });
}
const modes = ["Search", "Ask Agent", "Research"];
const sectionNames = ["Favorites", "Recent projects", "Active tasks"];
const active = () => s.tasks.filter((t) => !t.stopped);
const names = () => context().sources.map((i) => s.tabs[i][1]);
const pick = (label, action, checked) =>
  `<label class="choice"><input type="checkbox" data-change="${action}" ${checked ? "checked" : ""}>${esc(label)}</label>`;
const narrow = matchMedia("(max-width:759px)");
narrow.addEventListener("change", () => {
  side = "hidden";
  if (narrow.matches && panel) return go("Agent");
  render();
});
matchMedia("(max-width:899px)").addEventListener("change", (e) => {
  if (e.matches && panel) go("Agent");
});
function go(next) {
  if (next === "New tab") s.mode = 0;
  if (view !== next) {
    historyStack.splice(++index, Infinity, next);
    view = next;
  }
  if (narrow.matches) side = "hidden";
  $("#status").textContent = "";
  panel = false;
  render();
  $("main").scrollTop = 0;
  ($("main input[autofocus]") || $("main")).focus();
}
function tab(i) {
  const [brand, title] = s.tabs[i];
  return button(
    "tab:" + i,
    title,
    "",
    "row " + (view === "tab:" + i ? "selected" : ""),
    mark(brand),
  );
}
function touchProject(i) {
  s.recent = [i, ...(s.recent || s.projects.map((_, n) => n)).filter((n) => n !== i)];
}
function projectButton(i, card = false) {
  const count = s.tabs.filter((t) => t[2] === i).length;
  return button(
    "project:" + i,
    s.projects[i],
    "folder",
    "row p" + (i % 3) + (card ? " card" : "") + (view === "project:" + i ? " selected" : ""),
    card ? `<small>${count} ${count === 1 ? "tab" : "tabs"}</small>` : "",
  );
}
function sidebar() {
  const item = (name, glyph, action = name) =>
    button(action, name, glyph, "row" + (view === action ? " selected" : ""));

  return `<aside aria-label="Sidebar">
    <div class="top">
      ${tool("collapse", narrow.matches ? "Close sidebar" : side === "wide" ? "Collapse sidebar" : "Expand sidebar", side === "rail" ? "chevron-right" : "panel")}
    </div>
    <nav aria-label="Open tabs">${tabList()}${row("New tab", "New tab", "plus")}</nav>
    <footer>
      <button type="button" class="row space" data-do="spaces" aria-label="Switch space · ${esc(space)}" title="Switch space · ${esc(space)}">${side === "rail" ? icon("layers") : ""}<span>${esc(space)}</span></button>
      <button type="button" popovertarget="projects" aria-label="Projects" title="Projects">${icon("folder")}</button>
      <div id="projects" popover aria-label="Projects">
        ${s.projects.map((_, i) => projectButton(i)).join("")}
        ${row("newProject", "New project", "plus")}
      </div>
      <button type="button" popovertarget="more" aria-label="More" title="More">${icon("more")}</button>
      <div id="more" popover aria-label="More">
        ${row("command", "Command bar", "search")}
        ${row("groups", "Tab groups", "folder")}
        ${item("Library", "library")}
        ${item("Tasks", "tasks")}
        ${item("Automations", "auto")}
        ${item("Settings", "settings")}
        ${item("Welcome", "island")}
      </div>
    </footer>
  </aside>`;
}
function toolbar() {
  const [kind, id] = view.split(":");
  const title =
    kind === "tab"
      ? s.tabs[id][1]
      : kind === "project"
        ? s.projects[id]
        : kind === "task"
          ? s.tasks[id].title
          : kind === "report"
            ? s.reports[id].title
            : view;
  document.title = title + " · Island";
  if (view === "New tab")
    return `<header class="minimal">
    ${tool("toggle", side === "hidden" ? "Show sidebar" : "Hide sidebar", "panel")}
    ${index ? tool("back", "Back", "chevron-left") : ""}
    ${index < historyStack.length - 1 ? tool("forward", "Forward", "chevron-right") : ""}
    ${tool("customize", "Customize new tab", "sliders")}
    ${tool("panel", panel ? "Close agent" : "Open agent", "sparkles")}
  </header>`;
  return `<header>
    ${tool("toggle", side === "hidden" ? "Show sidebar" : "Hide sidebar", "panel")}
    <button data-do="back" aria-label="Back" ${index ? "" : "disabled"}>${icon("chevron-left")}</button>
    <button data-do="forward" aria-label="Forward" ${index < historyStack.length - 1 ? "" : "disabled"}>${icon("chevron-right")}</button>
    ${tool("reload", "Reload", "rotate-cw")}
    ${button("command", title, "globe", "address", "<kbd>⌘ K</kbd>")}
    ${tool("theme", dark ? "Light mode" : "Dark mode", dark ? "sun" : "moon")}
    ${button("panel", view === "Agent" ? "Close agent" : "Agent", "sparkles", "agentBtn " + (panel ? "selected" : ""))}
  </header>`;
}
function composer() {
  return `<form id="composer" class="composer">
    <div class="entry">
      <label class="mode" title="Change mode">${s.mode ? modes[s.mode] : icon("search")}${icon("down")}
        <select aria-label="Input mode" data-change="mode">${modes.map((m, i) => `<option value="${i}" ${i === s.mode ? "selected" : ""}>${m}</option>`).join("")}</select>
      </label>
      <input autofocus name="q" aria-label="${modes[s.mode]}" value="${esc(context().draft)}" placeholder="${["Search or enter an address", "Ask a question", "Enter a topic"][s.mode]}">
      ${s.mode ? tool("sources", "Select sources", "plus") : ""}
      <button class="send" ${context().draft.trim() ? "" : "hidden"} aria-label="${modes[s.mode]} now">${icon("up")}</button>
    </div>
    ${s.mode && names().length ? button("sources", names().join(", "), "source", "chip") : ""}
  </form>`;
}
function task(i) {
  const { title, progress: n, stopped } = s.tasks[i];
  return button(
    "task:" + i,
    title,
    !stopped ? "clock" : "tasks",
    "row task",
    !stopped
      ? `<progress max="100" value="${n}" aria-label="Progress"></progress><small>${n}%</small>`
      : "<small>Stopped</small>",
  );
}
function home() {
  return `<div class="home">
    ${effects ? '<div class="art">' + panorama + "</div>" : ""}
    ${composer()}
    ${sections[0] ? `<div class="favorites" aria-label="Favorites">${favs.map((f, i) => button("fav:" + i, f, "", "fav")).join("")}</div>` : ""}
    ${
      sections[1]
        ? `<h2>Recent projects${button("Projects", "View all", "chevron-right", "quiet")}</h2><div class="cards">${(
            s.recent || s.projects.map((_, i) => i)
          )
            .slice(0, 3)
            .map((i) => projectButton(i, true))
            .join("")}</div>`
        : ""
    }
    ${
      sections[2] && active().length
        ? `<h2>Active tasks${button("Tasks", "View all", "chevron-right", "quiet")}</h2>${active()
            .map((t) => task(s.tasks.indexOf(t)))
            .join("")}`
        : ""
    }

  </div>`;
}
function sources() {
  return (
    '<small class="context">Project · ' +
    esc(s.projects[project]) +
    "</small>" +
    button("sources", names().length ? names().join(", ") : "Choose sources", "source", "row") +
    button("Models", context().model, "sliders", "row")
  );
}
function agent() {
  return `<div class="stack">${sources()}
  ${context().question ? `<p class="bubble">${esc(context().question)}</p><p>Try opening a tab, moving it to a project, then finding it again. Where did you expect the tab to appear?</p>` : "<p>Type @ to add a tab as a source.</p>"}
  <form id="ask"><textarea aria-label="Message" name="q" placeholder="Ask Agent" required>${esc(context().draft)}</textarea><button class="primary">Send</button></form>
  ${row("Research", "Create research plan", "compass")}<small>This demo uses sample replies.</small></div>`;
}
function reports() {
  return (
    s.reports
      .map((r, i) =>
        button("report:" + i, r.title, "book-open", "row", "<small>" + esc(r.type) + "</small>"),
      )
      .reverse()
      .join("") || "<p>Run a plan or create an artifact to add it here.</p>"
  );
}
function page(kind, i) {
  const t = s.tabs[i],
    p = s.projects[i],
    r = s.reports[i];
  switch (kind) {
    case "New tab":
      return home();
    case "Projects":
      return (
        s.projects.map((_, n) => projectButton(n, true)).join("") +
        row("newProject", "New project", "plus")
      );
    case "project":
      project = i;
      touchProject(i);
      return (
        "<h1>" +
        esc(p) +
        "</h1><h2>Tabs</h2>" +
        s.tabs.map((v, n) => (v[2] === i ? tab(n) : "")).join("") +
        row("moveHere", "Add a tab", "plus") +
        (s.tabs.some((t) => t[2] === i)
          ? row("allSources", "Use project tabs as sources", "source")
          : "") +
        row("Memory", "Project memory", "book-open") +
        (s.tasks.some((t) => t.project === i)
          ? "<h2>Tasks</h2>" + s.tasks.map((t, n) => (t.project === i ? task(n) : "")).join("")
          : "") +
        "<h2>Artifacts</h2>" +
        s.reports
          .map((v, n) => (v.project === i ? row("report:" + n, v.title, "book-open") : ""))
          .join("")
      );
    case "tab":
      return `<small>Local preview · ${t[2] == null ? "Standalone tab" : esc(s.projects[t[2]])}</small>
      <h1>${esc(t[1])}</h1>${row("move:" + i, "Move to project", "folder")}${row("use:" + i, "Ask about this tab", "sparkles")}
      <article><h2>Where did my tab go?</h2><p>Move a tab into a project and it leaves the Tabs list. Open the project to find it again.</p><p>To ask about the page, open the tab and choose “Ask about this tab”.</p>
      ${row("selection", "Ask about selected text", "sparkles")}</article>`;
    case "Agent":
      return agent();
    case "Research":
      return `<p>Edit the plan, then run it to see a sample report.</p>${sources()}
      <form id="research"><label>Question<input name="question" required value="${esc(context().draft || context().question)}"></label>
      <label>Research plan<textarea name="plan" required>${esc(context().plan || "1. Read the selected tabs.\n2. Note where the sources disagree.\n3. Cite each source in the report.")}</textarea></label>
      <label>Save to project<select name="project">${s.projects.map((v, n) => `<option value="${n}" ${n === project ? "selected" : ""}>${esc(v)}</option>`).join("")}</select></label>
      <button class="primary">Run plan</button></form>`;
    case "report":
      return editor(r, i);
    case "Library":
      return library();
    case "Tasks":
      return (
        s.tasks.map((_, n) => task(n)).join("") ||
        "<p>No tasks yet. Start with a question.</p>" + row("Agent", "Ask Agent", "sparkles")
      );
    case "task":
      return taskDetails(i);
    case "Memory":
      return `<p>${esc(s.projects[project])} · Review what the agent remembers.</p>
      ${pick("Automatically save suggestions", "autoMemory", s.permissions[project])}
      ${s.memory.map((v, n) => (v.project === project ? row("forget:" + n, "Remove · " + v.text, "x") : "")).join("")}
      <form id="remember"><label>Suggested memory<input required name="text" value="Keep reports concise"></label><button class="primary">Approve and save</button></form>
      <h2>Change history</h2>${s.logs
        .filter((v) => v.project === project)
        .map((v) => "<p>" + esc(v.text) + "</p>")
        .join("")}`;
    case "Automations":
      return automations();
    case "Settings":
      return settings();
    case "Models":
      return (
        "<p>Choose a model or agent. The demo uses the same sample replies for each option.</p>" +
        models
          .map((m, n) => row("model:" + n, m, context().model === m ? "tasks" : "sparkles"))
          .join("")
      );
    case "Welcome":
      return (
        "<h1>Welcome to Island</h1><p>Open a tab in any space. Move it into a project to keep it with related tasks and reports.</p>" +
        row("spaces", "Choose a space", "layers") +
        row("Models", "Choose a model", "sparkles") +
        button("New tab", "Start browsing", "plus", "primary")
      );
  }
}
function hideRailHint() {
  $("#railHint")?.remove();
}
function showRailHint(button) {
  hideRailHint();
  if (modal.open || $("aside :popover-open")) return;
  const hint = document.createElement("div");
  hint.id = "railHint";
  hint.setAttribute("aria-hidden", "true");
  hint.textContent = button.getAttribute("aria-label");
  document.body.append(hint);
  const rect = button.getBoundingClientRect();
  hint.style.top =
    Math.max(
      4,
      Math.min(
        innerHeight - hint.offsetHeight - 4,
        rect.top + (rect.height - hint.offsetHeight) / 2,
      ),
    ) + "px";
}
function render() {
  hideRailHint();
  const previous = $("main");
  const navScroll = previous?.dataset.space === space ? $("aside nav").scrollTop : 0;
  const same = previous?.dataset.view === view && previous.dataset.space === space;
  const scroll = same ? previous.scrollTop : 0;
  const drafts = same
    ? [...previous.querySelectorAll("form:not(#composer):not(#ask) [name]")].map((el) => [
        el.form.id,
        el.name,
        el.value,
      ])
    : [];
  const [kind, id] = view.split(":");
  const content = page(kind, Number(id));
  document.body.className = side + (dark ? " dark" : "") + " " + accent;
  $("#shell").innerHTML =
    sidebar() +
    `<div class="work">${toolbar()}<div class="split"><main tabindex="-1">${kind === "New tab" ? content : `<section>${id || kind === "Welcome" ? "" : "<h1>" + kind + "</h1>"}${content}</section>`}</main>
    ${panel ? '<section class="panel"><div class="top"><h2>Ask Agent</h2>' + tool("Agent", "Expand agent", "panel") + tool("panel", "Close agent", "x") + "</div>" + agent() + "</section>" : ""}</div></div>`;
  $("main").dataset.view = view;
  $("main").dataset.space = space;
  $("main").scrollTop = scroll;
  $("aside nav").scrollTop = navScroll;
  for (const [id, key, value] of drafts) {
    const field = document.getElementById(id)?.elements.namedItem(key);
    if (field) field.value = value;
  }
  $(".work").inert = narrow.matches && side !== "hidden";
  document
    .querySelectorAll("aside .selected")
    .forEach((el) => el.setAttribute("aria-current", "page"));
  if (side === "rail") {
    const buttons = document.querySelectorAll("aside button:not([popover] button)");
    let tabNumber = 0;
    for (const button of buttons) {
      const title =
        button.getAttribute("aria-label") ||
        button.querySelector("span")?.textContent ||
        button.title;
      const isTab = button.dataset.do?.startsWith("tab:");
      const label = isTab ? ++tabNumber + " · " + title : title;
      button.removeAttribute("title");
      button.setAttribute("aria-label", label);
      button.onmouseenter = () => showRailHint(button);
      button.onfocus = () => {
        if (button.matches(":focus-visible")) showRailHint(button);
      };
      button.onmouseleave = button.onblur = button.onclick = hideRailHint;
    }
    $("aside nav").onscroll = hideRailHint;
  }
}
const modal = $("#modal");
let timer;
function notify(msg) {
  $("#status").textContent = msg;
  clearTimeout(timer);
  timer = setTimeout(() => ($("#status").textContent = ""), 3200);
}
function show(title, html) {
  modal.innerHTML =
    '<div class="top"><h2 id="modalName">' +
    title +
    "</h2>" +
    tool("close", "Close", "x") +
    "</div>" +
    html;
  modal.showModal();
  (modal.querySelector("input,select") || modal.querySelector("button")).focus();
}
function create(title, id) {
  show(
    title,
    `<form id="${id}"><label>Name<input name="title" maxlength="60" required></label><button class="primary">Create</button></form>`,
  );
}
function openTab(title, brand = "") {
  s.tabs.push([brand, title]);
  go("tab:" + (s.tabs.length - 1));
}
function action(a) {
  const [k, v] = a.split(":"),
    i = Number(v);
  if (modal.open) modal.close();
  $("aside :popover-open")?.hidePopover();
  if (
    narrow.matches &&
    side !== "hidden" &&
    ![
      "toggle",
      "collapse",
      "close",
      "fold",
      "groups",
      "editGroup",
      "ungroup",
      "groupTab",
      "join",
      "leave",
    ].includes(k)
  ) {
    side = "hidden";
    render();
  }
  switch (k) {
    case "close":
      return;
    case "groups":
      return manageGroups();
    case "editGroup":
      return editGroup(v == null ? undefined : i);
    case "groupTab":
      return editGroup(undefined, i);
    case "fold": {
      const g = s.groups[i];
      g.closed = !g.closed;
      render();
      $('[data-do="fold:' + i + '"]').focus();
      return;
    }
    case "ungroup":
      s.groups.splice(i, 1);
      break;
    case "join": {
      const target = s.groups[Number(a.split(":")[2])];
      detachTabs([i]);
      target.tabs.push(i);
      target.closed = false;
      break;
    }
    case "leave":
      detachTabs([i]);
      break;
    case "toggle":
      side = side === "hidden" ? (narrow.matches ? "wide" : "rail") : "hidden";
      break;
    case "collapse":
      side = innerWidth < 760 ? "hidden" : side === "wide" ? "rail" : "wide";
      break;
    case "theme":
      dark = !dark;
      break;
    case "back":
      $("#status").textContent = "";
      if (index) view = historyStack[--index];
      panel = false;
      break;
    case "forward":
      $("#status").textContent = "";
      if (index < historyStack.length - 1) view = historyStack[++index];
      panel = false;
      break;
    case "reload":
      notify("Preview refreshed");
      break;
    case "panel":
      if (view === "Agent") return index ? action("back") : go("New tab");
      if (innerWidth < 900) return go("Agent");
      panel = !panel;
      break;
    case "spaces":
      return show(
        "Spaces",
        Object.keys(spaces)
          .map((name, n) => row("space:" + n, name, name === space ? "tasks" : "layers"))
          .join("") + row("addSpace", "New space", "plus"),
      );
    case "addSpace":
      return create("New space", "spaceForm");
    case "space":
      space = Object.keys(spaces)[i];
      s = spaces[space];
      accent = s.accent || "graphite";
      project = 0;
      index = 0;
      historyStack = ["New tab"];
      view = "New tab";
      return go(view);
    case "newProject":
      return create("New project", "projectForm");
    case "fav":
      return openTab(favs[i], favs[i]);
    case "mode":
      s.mode = i;
      panel = false;
      render();
      return $("#composer input").focus();
    case "customize":
      return show(
        "Customize",
        pick("Dark mode", "dark", dark) +
          pick("Show landscape", "effects", effects) +
          '<label>Space palette<select data-change="accent">' +
          ["paper", "graphite", "pine", "violet", "ocean", "forest"]
            .map(
              (c) =>
                `<option value="${c}" ${c === accent ? "selected" : ""}>${c[0].toUpperCase() + c.slice(1)}</option>`,
            )
            .join("") +
          "</select></label><h2>New tab</h2>" +
          sectionNames.map((x, n) => pick(x, "section:" + n, sections[n])).join("") +
          button("close", "Done", "", "primary"),
      );
    case "command":
      return show(
        "Go to",
        `<p class="current-title">${esc(document.title)}</p><form id="command"><input name="q" aria-label="Search or enter an address" placeholder="Search or enter an address" required><button class="primary">Open preview</button><button name="ask" value="yes">Ask Agent</button></form>` +
          ["New tab", "Agent", "Projects", "Tasks", "Library", "Settings"]
            .map((x) => row(x, x, "chevron-right"))
            .join(""),
      );
    case "move":
      return show(
        "Move to project",
        s.projects.map((x, n) => row("assign:" + i + ":" + n, x, "folder")).join(""),
      );
    case "moveHere":
      return show(
        "Add a tab",
        s.tabs
          .map((t, n) =>
            t[2] !== project ? row("assign:" + n + ":" + project, t[1], "globe") : "",
          )
          .join("") || row("New tab", "Open a new tab", "plus"),
      );
    case "assign":
      project = Number(a.split(":")[2]);
      detachTabs([i]);
      s.tabs[i][2] = project;
      return go("project:" + project);
    case "sources": {
      pendingSources = [...context().sources];
      const choices = s.tabs
        .map((t, n) => pick(t[1], "source:" + n, context().sources.includes(n)))
        .join("");
      return show(
        "Select sources",
        choices
          ? choices + button("doneSources", "Done", "", "primary")
          : "<p>Open a tab to add it as a source.</p>" + row("New tab", "New tab", "plus"),
      );
    }
    case "doneSources":
      context().sources = pendingSources;
      if (view === "New tab" && !s.mode && context().sources.length) s.mode = 1;
      render();
      (panel
        ? $(".panel textarea")
        : $("#composer input") || $('main [data-do="sources"]') || $("main")
      ).focus();
      return;
    case "selection":
      project = s.tabs[Number(view.split(":")[1])][2] ?? project;
      context().draft = window.getSelection().toString() || "Summarize this page";
      return action("use:" + view.split(":")[1]);
    case "use":
      if (s.tabs[i][2] != null) project = s.tabs[i][2];
      if (!context().sources.includes(i)) context().sources.push(i);
      if (innerWidth < 900) return go("Agent");
      panel = true;
      break;
    case "allSources":
      context().sources = s.tabs.flatMap((t, n) => (t[2] === project ? [n] : []));
      return go("Agent");
    case "Models":
      returnPanel = panel;
      return go("Models");
    case "model":
      context().model = models[i];
      action("back");
      notify("Selected " + context().model);
      if (returnPanel && view !== "Agent") {
        panel = true;
        render();
      }
      returnPanel = false;
      return;
    case "newArtifact":
      return show(
        "Start from an example",
        examples.map(([type], n) => row("example:" + n, type, "plus")).join(""),
      );
    case "example": {
      const [type, title, text] = examples[i];
      s.reports.push(artifact(type, title, text, project, [...context().sources]));
      return go("report:" + (s.reports.length - 1));
    }
    case "versions":
      return show(
        "Saved versions",
        s.reports[i].versions
          .map((text, n) =>
            row(
              "restore:" + i + ":" + n,
              "Edit version " + (n + 1) + " · " + text.slice(0, 40),
              "clock",
            ),
          )
          .reverse()
          .join(""),
      );
    case "restore": {
      const r = s.reports[i];
      r.drafts ??= [...r.versions];
      r.drafts[r.activeVersion ?? r.versions.length - 1] = $("#edit textarea").value;
      r.activeVersion = Number(a.split(":")[2]);
      r.draft = r.drafts[r.activeVersion];
      $("#edit textarea").value = r.draft;
      $("#edit textarea").focus();
      return;
    }
    case "export": {
      const r = s.reports[i],
        link = document.createElement("a");
      link.download = r.title + ".txt";
      link.href = URL.createObjectURL(new Blob([r.draft ?? r.text], { type: "text/plain" }));
      link.click();
      setTimeout(() => URL.revokeObjectURL(link.href), 1000);
      return;
    }
    case "stop": {
      const t = s.tasks[i];
      t.stopped = !t.stopped;
      break;
    }
    case "forget":
      return show(
        "Remove memory?",
        "<p>" +
          esc(s.memory[i].text) +
          "</p>" +
          row("close", "Cancel", "x") +
          button("remove:" + i, "Remove memory", "", "primary"),
      );
    case "remove":
      s.logs.push({ project, text: "Removed · " + s.memory.splice(i, 1)[0].text });
      break;
    default:
      return go(a);
  }
  render();
  if (narrow.matches && side !== "hidden") $("aside button").focus();
  else if (panel) $(".panel textarea").focus();
  else if (["toggle", "collapse"].includes(k))
    $(side === "hidden" ? "header button" : "aside button").focus();
  else (document.querySelector('[data-do="' + a + '"]') || $("main")).focus();
}
document.addEventListener("click", (e) => {
  const b = e.target.closest("[data-do]");
  if (b) action(b.dataset.do);
});
document.addEventListener("change", (e) => {
  const el = e.target;
  if (!el.dataset.change) return;
  const [k, v] = el.dataset.change.split(":"),
    i = Number(v);
  if (k === "mode") return action("mode:" + el.value);
  if (k === "section") sections[i] = el.checked;
  if (k === "effects") effects = el.checked;
  if (k === "dark") dark = el.checked;
  if (k === "accent") accent = s.accent = el.value;
  if (k === "permission") s.tasks[i].background = el.checked;
  if (k === "taskModel") s.tasks[i].model = el.value;
  if (k === "auto") {
    s.autos[i].on = el.checked;
    s.activity.unshift((el.checked ? "Enabled · " : "Paused · ") + s.autos[i].title);
    render();
    $('[data-change="auto:' + i + '"]').focus();
  }
  if (k === "autoMemory") s.permissions[project] = el.checked;
  if (k === "source")
    pendingSources = el.checked ? [...pendingSources, i] : pendingSources.filter((n) => n !== i);
  if (k !== "source" && modal.open) render();
});
document.addEventListener("input", (e) => {
  const f = e.target.form?.id;
  if (["composer", "ask"].includes(f) && e.target.name === "q") {
    const other = f === "composer" ? $("#ask textarea") : $("#composer input");

    context().draft = e.target.value;
    if (e.data === "@" && (f === "ask" || s.mode !== 0) && /(^|\s)@$/.test(context().draft)) {
      context().draft = context().draft.slice(0, -1);
      e.target.value = context().draft;
      action("sources");
    }
    if (other) other.value = context().draft;
    if ($(".send")) $(".send").hidden = !context().draft.trim();
  }
  if (f === "research") {
    if (e.target.name !== "project") context()[e.target.name] = e.target.value;
  }
  if (f === "edit") s.reports[Number(view.split(":")[1])].draft = e.target.value;
  e.target.setCustomValidity?.("");
});
document.addEventListener("submit", (e) => {
  e.preventDefault();
  const f = e.target,
    data = Object.fromEntries(new FormData(f));
  for (const field of f.querySelectorAll("[required]")) {
    const duplicate =
      (f.id === "spaceForm" && Object.hasOwn(spaces, field.value.trim())) ||
      (f.id === "projectForm" && s.projects.includes(field.value.trim()));
    if (!field.value.trim() || duplicate) {
      field.setCustomValidity(
        duplicate ? "That name is taken. Choose another." : "Enter text before continuing.",
      );
      field.reportValidity();
      return;
    }
  }
  if (f.id === "groupForm") return saveGroup(f);
  if (modal.open) modal.close();
  switch (f.id) {
    case "command":
      if (e.submitter?.name === "ask") {
        context().question = data.q;
        context().draft = "";
        return go("Agent");
      }
      return openTab(data.q);
    case "composer":
      if (!data.q.trim()) {
        notify("Type an address or question to continue.");
        return $("#composer input").focus();
      }
      context().draft = "";
      if (!s.mode) return openTab(data.q);
      context().question = data.q;
      if (s.mode === 2) return go("Research");
      if (innerWidth < 900) return go("Agent");
      panel = true;
      break;
    case "ask":
      context().question = data.q;
      context().draft = "";
      break;
    case "projectForm":
      return go("project:" + (s.projects.push(data.title.trim()) - 1));
    case "spaceForm":
      Object.defineProperty(spaces, data.title.trim(), {
        value: { ...initial(), tasks: [], tabs: [], projects: ["General"] },
        enumerable: true,
      });
      return action("space:" + Object.keys(spaces).indexOf(data.title.trim()));
    case "research":
      const destination = Number(data.project);
      s.reports.push({
        type: "Report",
        project: destination,
        title: data.question,
        plan: data.plan,
        sources: [...context().sources],
        text: "Summary\n\nMoving a tab into a project removes it from the sidebar’s Tabs list. The tab stays open inside the project.\n\nNext test\n\nAsk someone to find the tab again. Compare an empty project with one that contains an example tab.",
      });
      s.reports.at(-1).versions = [s.reports.at(-1).text];
      if (s.permissions[destination]) {
        const memory = { project: destination, text: "Research topic · " + data.question };
        s.memory.push(memory);
        s.logs.push({ project: destination, text: "Auto-saved · " + memory.text });
      }
      return go("report:" + (s.reports.length - 1));
    case "edit": {
      const r = s.reports[Number(view.split(":")[1])];
      if (r.text !== data.text) r.versions.push(data.text);
      r.text = data.text;
      delete r.draft;
      delete r.drafts;
      delete r.activeVersion;
      render();
      $("#edit button").focus();
      return notify("Saved for this session");
    }
    case "automation": {
      const access = f.querySelector("[data-change=access]")?.checked;
      s.activity.unshift(
        "Created · " + data.title + (access ? " · " + names().join(", ") : " · No source access"),
      );
      s.autos.push({ ...data, on: true, sources: access ? [...context().sources] : [] });
      f.reset();
      break;
    }
    case "remember":
      f.reset();
      s.memory.push({ ...data, project });
      s.logs.push({ project, text: "Added · " + data.text });
      break;
  }
  render();
  if (panel) $(".panel textarea").focus();
});
document.addEventListener("keydown", (e) => {
  if (modal.open || $("aside :popover-open")) return;
  if (e.shiftKey && e.key === "F10" && e.target.closest("aside nav button")) {
    e.preventDefault();
    e.target.dispatchEvent(new MouseEvent("contextmenu", { bubbles: true, cancelable: true }));
    return;
  }
  if (e.key === "Escape" && $("#railHint")) return hideRailHint();
  if (e.key === "Escape" && panel) return action("panel");
  if (e.key === "Escape" && innerWidth < 760 && side !== "hidden") return action("toggle");
  if (e.metaKey || e.ctrlKey) {
    const a = { k: "command", b: "toggle", t: "New tab" }[e.key.toLowerCase()];
    if (a) {
      e.preventDefault();
      action(a);
    }
  }
});
document.addEventListener("pointerdown", (e) => {
  if (!modal.open && narrow.matches && side !== "hidden" && !e.target.closest("aside")) {
    e.preventDefault();
    action("toggle");
  }
});
document.addEventListener("contextmenu", (e) => {
  const tabButton = e.target.closest("aside nav button[data-do]");
  if (tabButton) {
    const [kind, id] = tabButton.dataset.do.split(":");
    e.preventDefault();
    hideRailHint();
    if (kind === "tab") tabMenu(Number(id));
    else if (kind === "fold") editGroup(Number(id));
    else editGroup();
    return;
  }
  if (e.target.closest("article")) {
    e.preventDefault();
    action("selection");
  }
});
render();
