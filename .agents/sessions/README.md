# Session notes

One file per working session: `YYYY-MM-DD-topic.md` (e.g.
`2026-12-22-review-and-hardening.md`).  Newest file wins when two notes
contradict each other — and the older one should then be corrected.

## Rules

* **Never** paste raw MCP responses, wire logs, tokens, internal URLs, absolute
  workstation paths or measurement data.  Redact to `<lab-import-dir>`,
  `<host>`, `<token>`.
* Facts only: a claim is either checked (`verified: <how>`) or marked
  `unverified`.
* Keep it under ~150 lines; details belong in `../state.md`, `docs/` or the PR.

## Template

```markdown
# <date> — <topic>

## Done
- <what was changed, with file/commit pointers>

## MCP Findings (redacted)
- <server / tool used, what it returned in one line; no payloads>
- none — no MCP server was invoked

## Unverified Assumptions
- <what was assumed but not checked, and how to check it>

## Commit SHA & MCP server/tool versions
- commit: <sha> (<short subject>)
- host tool versions: <editor/shell/compiler if relevant>
- MCP servers: <name> — version <x.y.z | not reported>

## Resume Command
```bash
git clone https://github.com/meyerti/foc48.git && cd foc48
# then read, in order:
#   .agents/handoff.md  ->  .agents/state.md  ->  this file
```
```
