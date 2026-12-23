# How agents work together

Several agents can work on Island at the same time, and none of them sees another's conversation.
GitHub is their shared memory: if something is not in an issue, a pull request or a pushed branch,
the next agent does not know it. Issues are written in Russian, code and pull requests in English.

## The path of a task

1. **Find it.** Take the next open issue from the list in #113, or the one the owner named. If the
   work has no issue, search the closed and open ones first, then create it.
2. **Check it is free.** Skip an issue labelled `в работе`. Look through open pull requests for the
   files you expect to change.
3. **Claim it.** Add `в работе` and post the plan as a comment before changing code. All agents use
   the owner's account, so the assignee does not show who works on it. The branch name in the plan
   does. Read the comments again after posting: if two plans appeared, the earlier one keeps the
   task.
4. **Do it** on that branch. If the plan changes, edit the plan comment.
5. **Open the pull request** with `Closes #n`, or `Part of #n` when something remains. Keep
   `в работе` until it is merged or closed.
6. **Get a review.** Opus reads the change before the owner is asked to look (see "Review").
7. **Close the loop.** Every leftover is listed in the issue or has an issue of its own.
   After the merge, remove `в работе`, and tick the task in #113 if it is still unticked.

## The plan comment

Keep it short. Update the same comment instead of posting progress messages.

```markdown
**План**
Ветка: `fix/fullscreen-pages`
Файлы: `src/main/fullscreen.cc`, `tests/fullscreen_test.cpp`

- [ ] Шаг, результат которого можно проверить
- [ ] Тесты
- [ ] Скриншоты, если меняется вид

Не входит: что сознательно не делаем
Вопросы владельцу: нет
```

A large feature still needs a spec and plan in `docs/superpowers/`. Link them from the issue.

## Labels

Agents set and remove labels themselves. Do not create new labels without asking.

| Label | When |
| --- | --- |
| `доделать` | Started work, a bug or debt |
| `добавить` | A new capability |
| `убрать` | Something to delete or archive |
| `в работе` | An agent has posted a plan and works on it now |
| `нужен владелец` | Cannot go on without the owner's decision, access or hands |
| `site` | The change is in `island-browser/site` |

Every issue has one of the first three. Add `bug` when something is broken. Put the issue in the
milestone it belongs to and add it to the list in #113.

With `нужен владелец`, write one clear question and the option you recommend. Remove the label once
the owner has answered.

## New issues

Create one without asking for a bug, leftover work or an idea found along the way. It says what is
wrong or missing, how to see it, and when it is done. An issue is not permission to build: a new
feature or a visible change still needs the owner's agreement.

The repository is public. Leave out local paths, secrets, personal details and private page
content. Report a security problem to the owner directly, not in an issue.

## Sharing files

- One branch has one agent. Do not push to another agent's branch. Comment on its pull request.
- If an open pull request changes the same files, wait for it, pick another task, or agree on the
  split in both issues.
- If your work depends on an unmerged branch, say so in the plan and in the pull request.

## Handing a branch over for a build or a check

Use a comment on the pull request. Ask with the commit, what to build and what to look at:

```markdown
**Нужна проверка** коммита `abc1234`
Собрать на macOS, запустить тесты. Окна не открывать.
```

The answer names the same commit, the system, the commands and the result, with the failing output
if there is any. A result applies only to that commit, so new code needs a new check. The author
fixes what was found. The checking agent does not edit the branch.

## Review

The models are split so that work goes faster: smaller ones write, a larger one checks.

- **Task for Haiku.** Name the files, the expected result and how to check it. If that cannot be
  written down in a few lines, or Haiku's attempt fails, give the task to Sonnet.
- **Review by Opus.** The reviewer did not write the change. It reads the whole diff against the
  issue and `AGENTS.md`, and looks for bugs, missing tests and anything outside the task.
- The findings go in one comment on the pull request, with the commit they apply to. The author
  fixes them, and the reviewer checks the fixes of anything important. Then the owner is asked to
  look.

## Stopping early

Before you stop, push the branch, even if it does not build, and update the plan: what is done,
what is left, what you tried, and what blocks it. Then remove `в работе`, so that someone else can
take it.

If an issue has been `в работе` for more than a day with no new commit or comment, ask in the issue.
If nobody answers within another day, continue from the pushed branch and post a new plan.
