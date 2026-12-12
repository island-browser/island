// Tab indices stay stable because reports and source selections use them too.
function tabList() {
  const grouped = new Set(s.groups.flatMap((group) => group.tabs));
  const groups = s.groups
    .map(({ name, tabs, closed }, i) => {
      const current = closed && tabs.some((n) => view === "tab:" + n);
      const label = esc(name);
      return `<div class="tab-group">
      <button type="button" class="row group-toggle ${current ? "selected" : ""}" data-do="fold:${i}" aria-expanded="${!closed}" aria-controls="group-${i}" aria-label="${label}, ${tabs.length} ${tabs.length === 1 ? "tab" : "tabs"}">
        ${icon(closed ? "chevron-right" : "down")}<span>${label}</span><b aria-hidden="true">${esc(Array.from(name)[0].toUpperCase())}</b>
      </button>
      <div id="group-${i}" class="members" ${closed ? "hidden" : ""}>${tabs.map(tab).join("")}</div>
    </div>`;
    })
    .join("");
  return groups + s.tabs.map((t, i) => (t[2] == null && !grouped.has(i) ? tab(i) : "")).join("");
}

function manageGroups() {
  const list = s.groups.map((group, i) => row("editGroup:" + i, group.name, "folder")).join("");
  show("Tab groups", list + row("editGroup", "New group", "plus"));
}
function editGroup(index, selected) {
  const group = s.groups[index];
  const choices = s.tabs
    .map(([, title, project], i) => {
      if (project != null) return "";
      const owner = s.groups.find((g) => g.tabs.includes(i));
      const note = owner && owner !== group ? " · Move from " + owner.name : "";
      return `<label class="choice"><input type="checkbox" name="tabs" value="${i}" ${group?.tabs.includes(i) || selected === i ? "checked" : ""}>${esc(title + note)}</label>`;
    })
    .join("");
  if (!choices)
    return show(
      "Tab groups",
      "<p>Open a tab outside a project to group it.</p>" + row("New tab", "New tab", "plus"),
    );
  show(
    group ? "Edit group" : "New group",
    `<form id="groupForm" data-index="${index ?? -1}">
    <label>Name<input name="title" required maxlength="48" value="${esc(group?.name || "")}"></label>
    <fieldset><legend>Tabs</legend>${choices}</fieldset>
    <button class="primary">${group ? "Save changes" : "Create group"}</button>
    ${group ? button("ungroup:" + index, "Ungroup and keep tabs") : ""}
  </form>`,
  );
}
function detachTabs(tabs) {
  for (const g of s.groups) g.tabs = g.tabs.filter((n) => !tabs.includes(n));
  s.groups = s.groups.filter((g) => g.tabs.length);
}
function saveGroup(form) {
  const index = Number(form.dataset.index);
  const name = form.elements.title.value.trim();
  const tabs = new FormData(form).getAll("tabs").map(Number);
  const first = form.querySelector("input[name=tabs]");
  const duplicate = s.groups.some(
    (g, i) => i !== index && g.name.toLowerCase() === name.toLowerCase(),
  );
  if (!tabs.length || duplicate) {
    const field = duplicate ? form.elements.title : first;
    field.setCustomValidity(
      duplicate ? "Choose a different group name." : "Select at least one tab.",
    );
    field.reportValidity();
    form.addEventListener("input", () => field.setCustomValidity(""), { once: true });
    return;
  }
  const group = s.groups[index] || { closed: false };
  if (index >= 0) s.groups.splice(index, 1);
  detachTabs(tabs);
  Object.assign(group, { name, tabs });
  s.groups.splice(index < 0 ? s.groups.length : index, 0, group);
  modal.close();
  render();
  $('aside [data-do="fold:' + s.groups.indexOf(group) + '"]')?.focus();
}
function tabMenu(i) {
  const owner = s.groups.findIndex((g) => g.tabs.includes(i));
  const choices = s.groups
    .map((group, n) => (n === owner ? "" : row("join:" + i + ":" + n, group.name, "folder")))
    .join("");
  show(
    "Tab group",
    `<p class="current-title">${esc(s.tabs[i][1])}</p>` +
      choices +
      row("groupTab:" + i, "New group", "plus") +
      (owner < 0 ? "" : row("leave:" + i, "Remove from group", "x")),
  );
}
