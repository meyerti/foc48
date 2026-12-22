# ADR-0001 — Curated handoff + fixtures instead of raw MCP transcripts

* Status: accepted
* Date: 2026-12-22
* Context: resuming work on FOC48 across machines, people and agent runs

## Context

Work on this repository is done in sessions that use tooling (shell, editor,
MCP servers such as `pubmed-search-mcp`, `crossref`, `arxiv-mcp-server`).  The
natural by-products are raw transcripts, JSONL event logs and full MCP request/
response dumps.  They are large, noisy, machine-specific, contain absolute
paths, and — depending on the tool — can contain credentials, internal host
names or unpublished lab data.  They are also unreadable for a human who only
wants to know *what state the project is in*.

The earlier handoff material (`docs/CONTEXT.md`, `docs/AI_SESSION.md`) was
useful but unstructured: project documentation, session log and "how to resume"
were mixed in one place, and nothing defined where raw dumps should go.

## Decision

1. Keep **curated** handoff artefacts in `.agents/`, versioned with the code:
   `handoff.md` (startup order), `state.md` (goal/state/next steps),
   `sessions/YYYY-MM-DD-topic.md` (one distilled note per session) and
   `adr/` (decisions like this one).
2. Keep **sanitized minimal fixtures** in `.agents/mcp-fixtures/`: schemas,
   tool contracts and the smallest payload that reproduces a case — never a
   full response, never identifiers or data from a real measurement.
3. Keep **raw** artefacts (wire logs, full transcripts, screenshots, event
   streams) out of the repository, in the git-ignored `.agents/local/`.
4. Record in `state.md` only what is verifiable from the repository, `git log`
   or a command that was actually run; everything else is marked `unverified`.

## Consequences

* A new person or agent can resume from four small Markdown files instead of
  replaying a conversation, and `git log` stays readable.
* Every session costs a few minutes of distillation; in exchange the notes are
  reviewable, diffable and safe to publish.
* Raw evidence is still available locally while a session is active, but it is
  never committed and therefore cannot leak secrets into the repository.
* The curated notes can drift from reality.  Mitigation: `state.md` links every
  claim to a commit, a file or a command, and the "Unverified assumptions"
  section is mandatory.

## Alternatives considered

| Alternative | Why not |
|---|---|
| Commit raw transcripts / JSONL | large, noisy, leaks paths/secrets, unreadable, conflicts on every commit |
| Store the handoff in a wiki / external tracker | not available offline, not versioned with the code, hard to keep in sync |
| No handoff, rely on commit messages | commit messages are per-change, not per-state; a resuming agent cannot tell what is verified vs. assumed |
| Put everything in one `CONTEXT.md` | mixes stable project docs with volatile session state; both become stale at different rates |
