# MCP fixtures — sanitized, minimal, reproducible

This directory holds **sanitized** schemas, tool contracts and the smallest
payload that reproduces a case.  It is *not* a place for MCP traffic.

## What may go in here

| Allowed | Example |
|---|---|
| Tool / API contract | request+response *schema*, parameter names and units |
| Minimal reproducible payload | one synthetic record with the shape of a real one |
| Input formats the program must accept | `parameters.example.xml` |

## What must never go in here

* Raw request/response bodies from a real run, JSONL event logs, transcripts.
* Tokens, API keys, bearer headers, cookies, `.env` values.
* Internal host names / URLs, e-mail addresses, personal names.
* Measurement data of real experiments (well IDs combined with values count as lab data).
* Absolute workstation paths (`C:\Users\...`, `C:\Labhub\...`) → use
  `<lab-data-dir>`, `<lab-import-dir>`, `<host>`.

Put raw material in `../local/` (git-ignored) and distill it here.

## Contents

| File | What it is | Source of truth |
|---|---|---|
| `parameters.example.xml` | minimal parameter file accepted by `Parameters::read()`; all values are the code defaults | `include/Parameters.h` |

No MCP payload was kept: the sessions that produced `3eed8b1` / `0ab4734`
either did not invoke an MCP server or retained no payload.  If a future
session needs a fixture, add the schema — not the response.

## Sanitization checklist (before committing anything here)

1. Search the candidate for `token`, `key`, `secret`, `password`, `Bearer`,
   `@`, `http`, `C:\`, `/home/`, `labhub`.
2. Replace identifiers with `<well>`, `<experiment>`, `<value>`.
3. Keep the structure and the data types; drop everything case-specific.
4. Confirm the fixture still parses / still describes a valid request.
