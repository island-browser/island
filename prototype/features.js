// The prototype keeps all examples and edits in memory for the current page session.
const examples = [
  [
    "Document",
    "Onboarding brief",
    "Let people open a tab before asking them to set up a project.\n\nMeasure the time from the first visit to the first saved project.",
  ],
  [
    "Table",
    "Usability findings",
    "Step | Observations | Priority\nOpen tab | 8 of 8 succeeded | Low\nSelect sources | 5 of 8 succeeded | High\nSave report | 7 of 8 succeeded | Medium",
  ],
  ["Graph", "Research flow", "Question\nSelect sources\nReview plan\nPublish report"],
  ["Slides", "Design review", "Open a tab\nMove it to a project\nCan you find it again?"],
  ["Page", "Welcome page", "Welcome to Island\nStart with an example or create your own project."],
  [
    "Code",
    "Button preview",
    '<button style="background:#5b42c9;color:white;padding:12px 24px;border:0;border-radius:12px">Explore Island</button>',
  ],
];
function artifact(type, title, text, project, sources = []) {
  return { type, title, text, project, sources, versions: [text] };
}
function artifactPreview(r) {
  const lines = r.text.split("\n").filter(Boolean).map(esc);
  if (r.type === "Table")
    return (
      '<div class="scrollTable" tabindex="0"><table>' +
      lines
        .map((l, i) => {
          const tag = i ? "td" : "th";
          return (
            "<tr>" +
            l
              .split("|")
              .map((v) => "<" + tag + ">" + v + "</" + tag + ">")
              .join("") +
            "</tr>"
          );
        })
        .join("") +
      "</table></div>"
    );
  if (r.type === "Graph")
    return '<ol class="graph">' + lines.map((l) => "<li>" + l + "</li>").join("") + "</ol>";
  if (r.type === "Slides")
    return (
      '<div class="slides">' +
      lines
        .map((l, i) => "<div><small>Slide " + (i + 1) + "</small><h2>" + l + "</h2></div>")
        .join("") +
      "</div>"
    );
  if (r.type === "Page")
    return "<article><h2>" + lines.shift() + "</h2>" + lines.join("<br>") + "</article>";
  if (r.type === "Code") {
    const csp =
      "<meta http-equiv=\"Content-Security-Policy\" content=\"default-src 'none'; style-src 'unsafe-inline'\">";
    // Only the built-in example renders as HTML. User input stays plain text.
    if (r.text === examples[5][2])
      return '<iframe sandbox title="Sample preview" srcdoc="' + esc(csp + r.text) + '"></iframe>';
    return "<pre>" + esc(r.text) + "</pre>";
  }
  return '<p class="lines">' + esc(r.text) + "</p>";
}
function editor(r, i) {
  return `<small>${esc(r.type)} · ${esc(s.projects[r.project])} · Export before reloading</small><h1>${esc(r.title)}</h1>
    ${r.plan ? '<details><summary>Research plan</summary><p class="lines">' + esc(r.plan) + "</p></details>" : ""}
    <form id="edit"><label>Edit ${r.type.toLowerCase()}<textarea name="text" rows="7" required>${esc(r.draft ?? r.text)}</textarea></label>
    <div class="actions"><button class="primary">Save changes</button>${button("versions:" + i, "History", "clock")}${button("export:" + i, "Export", "down")}</div></form>
    <h2>Saved version</h2>${artifactPreview(r)}
    <h2>Sources</h2>${r.sources.map(tab).join("") || "<p>No tabs selected.</p>"}${row("Library", "Open library", "library")}`;
}
function library() {
  return (
    "<p>Files in " +
    esc(space) +
    ". Reloading clears your edits.</p>" +
    '<div class="actions">' +
    button("Research", "Start research", "compass", "primary") +
    button("newArtifact", "New artifact", "plus") +
    "</div>" +
    "<h2>Saved work</h2>" +
    reports()
  );
}
function taskDetails(i) {
  const { title, progress, stopped, model, background, project } = s.tasks[i];
  return `<small>${esc(s.projects[project])} · Demo task</small><h1>${esc(title)}</h1>
    <article><h2>${!stopped ? "Reviewing sources · " + progress + "%" : "Stopped"}</h2><progress class="progress" value="${progress}" max="100" aria-label="Progress"></progress>
    ${stopped ? "<p>Resume from " + progress + "%.</p>" : ""}
    ${button("stop:" + i, !stopped ? "Stop task" : "Resume task", !stopped ? "x" : "rotate-cw", "primary")}</article>
    <h2>Activity</h2><ol class="timeline"><li>Plan approved</li><li>Sources selected</li><li>${!stopped ? "Review in progress" : "Task stopped"}</li></ol>
    <label>Task model<select data-change="taskModel:${i}">${models.map((m) => "<option " + (model === m ? "selected" : "") + ">" + m + "</option>").join("")}</select></label>
    <h2>Permissions</h2>${pick("Keep working after I close Island", "permission:" + i, background)}
    <small>This demo stops when you close it.</small>
    ${row("Tasks", "All tasks", "tasks")}`;
}
function automations() {
  return `<p>Set up a workflow in ${esc(space)}. Schedules stay paused in the demo.</p>
    ${s.autos.map((v, n) => pick(v.title + " · " + v.trigger + " · $" + v.limit + " limit", "auto:" + n, v.on)).join("")}
    <h2>New automation</h2>
    <form id="automation"><label>Workflow<input name="title" required placeholder="Summarize design updates"></label>
    <label>Trigger<select name="trigger"><option>Every morning</option><option>Every Monday</option><option>Page changes</option></select></label>
    <label>Spending limit ($)<input type="number" min="0" name="limit" value="5" required></label>
    ${button("sources", names().length ? names().join(", ") : "Choose sources", "source", "row")}
    ${names().length ? pick("Allow access to selected sources", "access", false) : ""}
    <button class="primary">Save automation</button></form>
    <h2>Activity</h2>${s.activity.map((v) => "<p>" + esc(v) + "</p>").join("") || "<small>No activity yet.</small>"}`;
}
function settings() {
  return (
    "<h2>Workspace</h2>" +
    row("customize", "Appearance & new tab", "sliders") +
    row("spaces", "Spaces · " + space, "folder") +
    "<h2>Agent</h2>" +
    row("Models", "Models · " + context().model, "sparkles") +
    row("Memory", "Project memory · " + s.projects[project], "book-open") +
    "<h2>Getting started</h2>" +
    row("Welcome", "Welcome to Island", "island")
  );
}
