# LLM RE & Reimplementation Process Report

A website-format report documenting **how LLM agents were used** to reverse-engineer and
reimplement *Densha de Go! Plug & Play* — assembled from the harness session logs
(Claude Code, Codex, omp/Oh-my-Pi), the two project repos' git histories, and the dated
survey/RE documents the agents produced between 2026-07-11 and 2026-11-07.

## Reading the report

Open `index.html` directly in a browser (relative links, including the sibling-report link,
resolve over `file://`), or serve it with any static file server:

```sh
python3 -m http.server 8231
# http://localhost:8231/
```

If serving over HTTP and you want the "Game architecture report" sidebar link to work,
serve the parent directory instead, so the sibling site is inside the web root:

```sh
python3 -m http.server -d /code 8232
# http://localhost:8232/densha_de_go_report_reimplementation/
```

17 pages: overview, timeline, harnesses & model routing, five phase deep-dives, a weekly
snapshots timemap (15 snapshots rebuilt and driven against the original on Nov 7), results,
playbook, appendix (session inventory, extraction method, glossary).

## Provenance

- Every quote is verbatim from a session log under `~/.claude/projects/`,
  `~/.codex/sessions/`, or `~/.omp/agent/sessions/`, or from a file in
  `/code/densha_de_go_reimplementation` / `~/code/dgtyp3zzzz.tar`.
- Log timestamps are UTC; displayed dates are local (UTC−8).
- Claims not directly evidenced are marked `[INFERENCE]`.
- The sibling product report (architecture of the original game) lives at
  `../densha_de_go_report/site/index.html`.

## Source snapshot used to write it

- Prompt digests, model-switch lists, and per-phase briefs were extracted to scratch
  (`/tmp/llm_report_digest/`); the harness logs themselves were never modified.
- Screenshots in `assets/img/` are copied from `docs/screenshots/` (Aug 12 clean-room vs
  original captures) and `densha_webdemo/verification/` (web demo verification).
