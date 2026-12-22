# .agents — start here

Curated, human-readable handoff for this repository.  This is the single entry
point for resuming work — for you, a teammate, or a new agent run.
Raw transcripts and wire logs are deliberately **not** stored here
(see `.agents/adr/0001-mcp-context-handoff.md` and `.agents/local/`).

## Startup order (≈5 minutes)

```bash
git status -sb                  # must be clean, or know what the local changes are
git branch -vv                  # expect: main -> origin/main
git worktree list               # expect: a single worktree (this repo)
git log -n 5 --oneline          # what the last commits did
```

Then read, in this order:

1. `.agents/state.md` — active goal, done, blockers, next steps, verification
2. `.agents/sessions/<latest>.md` — what the last session actually did
3. `.agents/adr/0001-mcp-context-handoff.md` — why this layout exists
4. `README.md` and `docs/CHANGELOG-review.md`, `docs/BUILD.md` when touching code

MCP reachability check (only if the task needs literature/DOI tooling):

```
tools/list        # does the client see any server?
```

Servers that were available in this workspace: `pubmed-search-mcp`,
`crossref`, `arxiv-mcp-server`.  If none respond, work from the repository
files only and note it in the session file.  **Do not** copy raw MCP responses
into the repo — sanitized minimal fixtures go to `.agents/mcp-fixtures/`.

## Hard constraints (do not change without asking)

These are recorded in full in `.agents/state.md` § "Requirements that must be
preserved".  Short version:

* `0.0` in the `.csv` = failed measurement — stays numeric, is flagged invalid
  internally and must never create a peak.
* `.csv` has no header line (time in s, then 48 distances in pixel).
* The MySQL layer was removed on purpose; an external parser reads the `.csv`.
* Unused parameters stay (they are prepared for later use).
* `MY_NO_pylon` must stay removed; video replay is to be re-implemented as a
  camera/replay abstraction.
* pylon is required to build.

## Layout

| Path | Purpose | Tracked |
|---|---|---|
| `.agents/handoff.md` | this file, startup order | yes |
| `.agents/state.md` | current goal, done, blockers, next steps, decisions | yes |
| `.agents/sessions/` | one file per working session | yes |
| `.agents/adr/` | architecture/process decisions | yes |
| `.agents/mcp-fixtures/` | sanitized schemas / minimal reproducible payloads | yes |
| `.agents/local/` | raw dumps, transcripts, screenshots | **no** (git-ignored) |
| `.agents/*.local.md` | per-machine scratchpad | **no** (git-ignored) |
| `docs/` | project documentation (unchanged) | yes |

## Recording a session

1. Copy `.agents/sessions/README.md` to `.agents/sessions/YYYY-MM-DD-topic.md`.
2. Fill in: Done · MCP Findings (redacted) · Unverified Assumptions ·
   Commit SHA & MCP server/tool versions · Resume Command.
3. Update `.agents/state.md` (goal, done, blockers, next step).
4. Never paste secrets, tokens, lab data, internal URLs or absolute
   workstation paths — describe them instead (e.g. `<lab-import-dir>\7za.exe`).

## Visibility rule of thumb

If losing the file would make a handover *harder*, it belongs in `.agents/`
(curated).  If it would only be useful for debugging one broken run, it stays
in `.agents/local/` (never committed).
