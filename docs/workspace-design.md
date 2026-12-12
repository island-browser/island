# Island workspace

A tab can stay in a space until you need it for a project. Move it into a
project to keep the page, the questions you asked and the resulting reports
together.

[Try the prototype](../prototype/README.md) or look up a [term](../GLOSSARY.md).

## What to try

1. Open a tab, move it into a project and select it as a source.
2. Ask the agent a question. Review the research plan, run it and edit the
   report. Check that you can reopen its sources.
3. Open an active task from a new tab. Stop it, check the other task's
   progress, then resume the first one.

The standalone web prototype covers onboarding, browsing, spaces, projects,
the agent panel and full-page view, tasks, Research, artifacts, the library,
memory, automations, settings and model selection. It uses sample pages and
replies. We left detailed animation and live browser and agent behavior for
later stages.

## Interface

A new tab opens with one input field. The menu
inside the field switches between Search, Ask Agent and Research. The sidebar
starts hidden. Open it for tabs, projects and tasks, or collapse it to icons.
Use the sliders to show recent projects and active tasks or show favorites.

The default layout uses plain lists and a single accent per space. The space
name identifies it in either theme. The landscape illustration is optional.

Ask a quick question in the side panel or expand it to work through a plan.
Start in chat, the command bar or a page's context menu. Select text or type
`@` to add a source. The task keeps its sources when you switch views.

## Project automations

The initial workflow saves text from an approved open tab on a schedule or
when it changes. Each automation has a local activity log and costs $0.
Paid workflows need an enforceable spending limit before they can run.

## Platform decisions still open

First, compare working prototypes of the candidate architectures. Measure
performance and assess which interface features each supports and what they
cost to maintain. We haven't chosen a replacement stack or set the scope of
the first production release. The platform order is macOS, then Windows and Linux.

For long-term Chrome compatibility, evaluate extensions, profiles, imports,
DevTools, password managers, passkeys and protected media. The current browser
plan excludes extensions and profiles. Protected media also needs a technical
and licensing review.

## Implementation sequence

1. Port the minimal new tab and sidebar order to the live browser. Use the
   address validator and the existing agent and research entry points.
2. Persist named groups and projects inside spaces. Preserve research branch
   membership and the identity of open tabs across moves and restarts.
3. Attach selected sources, task progress, editable results, local memory and
   workflows to projects. Require explicit access to source contents and
   approval of consequential actions.
4. Exercise each path locally, then build, test and review the release via PR.

See the [engine comparison](engine-evaluation.md) for the initial CEF decision.
