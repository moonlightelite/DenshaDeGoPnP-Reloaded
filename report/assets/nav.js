/* Shared sidebar navigation. Each page sets <body data-page="N"> and uses <main>…</main>. */
(function () {
  const PAGES = [
    ["index.html", "Overview", "What this report covers"],
    ["timeline.html", "Timeline", "Jul 11 → Nov 7, day by day"],
    ["environment.html", "The Environment", "Rigs, stacks, CI, what worked"],
    ["harnesses.html", "Harnesses & Routing", "Three tools, model routing, patterns"],
    ["steering.html", "Steering & Tools", "Goals, advisor, BN, corpus"],
    ["phase-play.html", "1 · Learning to Play & RE", "Codex drives the real game"],
    ["phase-cleanroom.html", "2 · Clean-Room Kickoff", "omp + local LLMs build a plan"],
    ["phase-byteexact.html", "3 · The Byte-Exact Pivot", "Subagents port the engine"],
    ["phase-swarm.html", "4 · The Claude Swarm", "Worktrees, rigs, defect wave"],
    ["phase-web.html", "5 · Web Demo & Reports", "Emscripten, site, this report"],
    ["psx2.html", "The PS2 Inheritance", "GS packets & the PCSX2 detour"],
    ["timemap.html", "6 · Weekly Timemap", "15 snapshots, findings"],
    ["timemap-data.html", "Timemap Data", "Charts, drives, metrics, growth"],
    ["jev.html", "JEV & the Autodrive", "A System-One model proposal"],
    ["models.html", "Models & Serving", "Fleet, GPUs, quantization"],
    ["cognition.html", "Cognition", "Context, CoT audit, paid vs local"],
    ["tokens.html", "Token Statistics", "All harnesses, all models"],
    ["results.html", "Results", "What exists on Nov 7"],
    ["method.html", "The Playbook", "What worked, what didn't"],
    ["appendix.html", "Appendix", "Session inventory, provenance"],
    ["reference.html", "Reference", "Claim-by-claim evidence (258 audited)"],
  ];
  const GRP = [
    [0, 2, "Start here"],
    [3, 4, "Orchestration & lab"],
    [5, 9, "The five phases + archaeology"],
    [10, 13, "Evidence & analysis"],
    [14, 16, "Models"],
    [17, 17, "Outcomes"],
    [19, 19, "Appendix & reference"],
  ];
  const cur = document.body.dataset.page;
  let html = `<a class="brand" href="index.html"><span class="go">電車でGO!</span> LLM&nbsp;RE&nbsp;&amp;&nbsp;Reimplementation<small>How agents rebuilt a train game · Jul–Nov 2026</small></a><hr>`;
  for (const [from, to, label] of GRP) {
    html += `<div class="grp">${label}</div>`;
    for (let i = from; i <= to; i++) {
      const [file, title, sub] = PAGES[i];
      const act = file === cur ? " active" : "";
      html += `<a class="item${act}" href="${file}"><span class="num">${String(i + 1).padStart(2, "0")}</span>${title}<br><small style="color:var(--muted)">${sub}</small></a>`;
    }
  }
  html += `<hr><div class="grp">Sibling report</div>
    <a class="item" href="../densha_de_go_report/site/index.html"><span class="num">→</span>Game architecture report<br><small style="color:var(--muted)">the result of all this RE</small></a>`;
  const nav = document.createElement("nav");
  nav.className = "sidebar";
  nav.innerHTML = html;
  const layout = document.createElement("div");
  layout.className = "layout";
  const main = document.querySelector("main") || document.body;
  document.body.insertBefore(layout, main);
  layout.appendChild(nav);
  layout.appendChild(main);
  main.classList.add("content");
})();
