# Bug intake rule (owner order 2026-12-19)

When the user hands over a list of bugs, these steps are mandatory and in this order:

1. **Write it down FIRST.** Before any code search, grep, read_file or build: create/extend the bugfix plan file `plans/bugfix-<short-name>.md` and copy EVERY complaint into it verbatim (expected vs actual, numbered as given).
2. **Then do each bug step by step**, in the order given. For the current bug only:
   - read only the minimal code needed to locate the cause (no exploring other areas),
   - fix it,
   - run `build_check.bat`,
   - update the bugfix MD (cause, attempt, fix, status),
   - only then move to the next bug.
3. **Never pre-search the codebase for later bugs.** Context is finite. Researching bug 2 or 3 while on bug 1 is forbidden; the plan file is the memory, chat is not.
4. If an earlier `plans/*.md` already carries the same complaint, do not duplicate analysis: reference the section, keep the canonical bug list in the bugfix MD.
5. Loop guard (from workflow): max 3 attempts per bug, then stop and ask the owner. No reworded retries.
6. Never commit; leave changes for owner review.
