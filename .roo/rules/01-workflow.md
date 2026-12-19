# Workflow Rules

These rules apply to every task in every mode.

---

## 1. Plan file

The plan file is the project's memory. Chat history can be condensed or lost, the plan stays.

**Location:** `plans/<feature-name>.md` in the workspace root.

### When to write it

At the end of every Architect mode discussion about a new feature, write the plan **before any code is changed**.

### Extend or create

1. Look in `plans/` for an existing plan on the same feature or area.
2. If one exists, **extend it**. Keep finished tasks and earlier findings. Mark outdated items as `~~obsolete~~` with a short reason instead of deleting them.
3. If none exists, **create a new one** from the template below.

### Template

```markdown
# Plan: <feature name>

## Goal
What we are building and when it counts as done.

## Decisions
- <decision> (reason)

## Key findings
- `path/to/file.ext` > `functionName`: what it does, why it matters

## Tasks
- [ ] 1. <small task> (files: ...)
- [ ] 2. <small task> (files: ...)

## Next step
The one thing to do next.

## Open questions / blockers
- ...
```

---

## 2. Record key findings

- After analyzing code, write the key findings to the plan **immediately**, before continuing.
- Record what is needed to pick up later: file paths, function names, data flow, dependencies, pitfalls.
- Write short facts. Do not paste large code blocks.
- At the start of a task, **read the plan first** and do not re-analyze what is already documented. Verify a finding if the code has changed since.

---

## 3. Small subtasks

Keep the context window small and never work on a large problem in one go.

- Break work into subtasks that each do **one thing** and can be tested on their own.
- Aim for at most **3 edited files** per subtask. If it needs more, split it.
- Delegate subtasks with `new_task` where useful. A subtask does not see the parent chat, so its message must include the goal, the plan file path, the task number and the relevant files.
- Search first, then read only the relevant parts of large files.
- After each subtask:
  1. Tick it off in the plan.
  2. Add new findings.
  3. Update **Next step**.

### Loop protection

Stop if **the same error or approach fails 3 times**, or if you keep reading the same files without making progress. Then:

1. Write down in the plan what was tried and what happened.
2. Ask the user how to continue.

---

## 4. Logging

Write **generous debug logs** in all new and changed code, so it can be tested and diagnosed later.

### What to log

- Function entry and exit, with relevant parameters and results
- Decisions and branches (which path was taken and why)
- External calls (API, database, files, processes), with duration and outcome
- State changes
- Every error, with context and stack trace

### How to log

- Use the project's existing logging framework. If there is none, create **one central logger** and use it everywhere.
- Use levels: `ERROR`, `WARN`, `INFO`, `DEBUG`, `TRACE`.
- Prefix messages with the module and function name.
- Very frequent events (loops, per-frame, per-row) go to `TRACE`.
- No loose `print`, `console.log`, `printf` or `Write-Host` for debugging. In PowerShell, use `Write-Debug` and `Write-Verbose` or the central logger.

### Toggleable for production

- **Every** debug and trace log must be switchable **without changing code**, through a setting such as `LOG_LEVEL` (environment variable or config file).
- Production default is `WARN`. Debug output must be explicitly enabled.
- When disabled, logs must not change behavior or cost noticeable performance (no expensive string building).
- **Never log passwords, tokens, keys or personal data**, at any level.

---

## 5. Git: no automatic commits

- **Do not commit automatically**, neither at the end of a job nor after a subtask.
- Leave all changes uncommitted so the user can review and test them first.
- Commit or push **only when the user explicitly asks** for it. One request covers that one time only.
- At the end of a job, list the changed files. You may suggest a commit message, but do not run it.
- Pass this rule on in every `new_task` message.


## 6. Bugfixing

Every bug gets documented in the plan, just like a new feature.

**Which plan:** extend the existing plan for that feature or area. If there is none, create `plans/bugfix-<short-name>.md`.

### Entry format

```markdown
## Bugs

### <short title> (<date>): open | fixed, untested | fixed | blocked
- **Complaint:** what the user reported (expected vs. actual, error message, steps to reproduce)
- **Cause:** what was found, or "unknown"
- **Attempts:**
  1. <what was changed or checked> > <result>
- **Fix:** short summary of what solved it (files)
```

### Steps

1. **Before analyzing**, write down the complaint.
2. Read earlier entries. If the bug came back, **reopen its entry** and do not repeat attempts that already failed.
3. **After every attempt**, add it to **Attempts** with the result. Do not start the next attempt before this is written.
4. When fixed, fill in **Cause** and **Fix**. Mark it `fixed` only once a test or the user has confirmed it.

### No endless loops

- After **3 failed attempts**, stop. Set the status to `blocked`, note what you know and what you would try next, then ask the user.
- Rewording or slightly varying a failed fix counts as another attempt.
- If the context is filling up, update the plan first and continue in a new subtask.

---