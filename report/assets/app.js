/* Report interactivity: sortable tables + state-strip selector. No dependencies. */
(function () {
  "use strict";

  /* ---- sortable tables ------------------------------------------------ */
  function makeSortable(table) {
    if (table.querySelector("th") === null || table.tBodies.length === 0) return;
    const headers = table.querySelectorAll("thead th, tr:first-child th");
    if (!headers.length) return;
    headers.forEach((th, i) => {
      th.style.cursor = "pointer";
      th.title = "Click to sort";
      th.addEventListener("click", () => {
        const tbody = table.tBodies[0];
        const rows = Array.from(tbody.rows);
        const dir = th.dataset.dir === "asc" ? -1 : 1;
        th.dataset.dir = dir === 1 ? "asc" : "desc";
        headers.forEach(h => { if (h !== th) delete h.dataset.dir; });
        const num = v => {
          const m = String(v).replace(/[,+\s]/g, "").match(/-?\d+(\.\d+)?/);
          return m ? parseFloat(m[0]) : null;
        };
        rows.sort((a, b) => {
          const av = a.cells[i] ? a.cells[i].textContent : "";
          const bv = b.cells[i] ? b.cells[i].textContent : "";
          const an = num(av), bn = num(bv);
          if (an !== null && bn !== null) return (an - bn) * dir;
          return av.localeCompare(bv) * dir;
        });
        rows.forEach(r => tbody.appendChild(r));
        headers.forEach(h => {
          h.textContent = h.textContent.replace(/ [▲▼]$/, "");
          if (h === th) h.textContent += dir === 1 ? " ▲" : " ▼";
        });
      });
    });
  }
  document.querySelectorAll("table.tbl").forEach(makeSortable);

  /* ---- state-strip week selector -------------------------------------- */
  const strip = document.getElementById("statestrip");
  if (strip) {
    let items = [];
    try { items = JSON.parse(strip.dataset.items); } catch (e) {}
    const img = strip.querySelector("img");
    const cap = strip.querySelector(".cap");
    const btns = strip.querySelector(".stripbtns");
    if (items.length && img && btns) {
      items.forEach((it, i) => {
        const b = document.createElement("button");
        b.textContent = it.label;
        b.className = "tag" + (i === 0 ? " hot" : "");
        b.style.cursor = "pointer";
        b.addEventListener("click", () => {
          img.src = it.file;
          img.alt = it.label + " — " + it.state;
          cap.textContent = it.label + " · " + it.state +
            (it.speed !== undefined && it.speed !== null ? " · speed " + it.speed + " km/h" : "") +
            (it.life !== undefined && it.life !== null && it.life > 0 ? " · life " + it.life + "/100" : "") +
            (it.note ? " · " + it.note : "");
          btns.querySelectorAll("button").forEach(x => x.classList.remove("hot"));
          b.classList.add("hot");
        });
        btns.appendChild(b);
      });
      if (items.length) btns.firstChild.click();
    }
  }

  /* ---- chart hover readout -------------------------------------------- */
  document.querySelectorAll(".svgwrap svg rect[title], .svgwrap svg circle[title]").forEach(el => {
    el.addEventListener("mouseenter", () => {
      const t = el.getAttribute("title");
      const cap = el.closest(".svgwrap").querySelector(".cap");
      if (cap && t) { cap.dataset.base = cap.dataset.base || cap.textContent; cap.textContent = t; }
    });
    el.addEventListener("mouseleave", () => {
      const cap = el.closest(".svgwrap").querySelector(".cap");
      if (cap && cap.dataset.base) cap.textContent = cap.dataset.base;
    });
  });
})();

/* ---- term tooltips --------------------------------------------------- */
(function () {
  "use strict";
  const TERMS = {
    // game / platform
    "dgf": "The game's executable: a 32-bit ARM Linux binary built with the Aqualead engine for Taito's 2018 plug-and-play train game.",
    "Aqualead": "The C++ game engine the original runs on, with PS2-era rendering concepts carried into a 2018 ARM/GLES port.",
    "Allwinner R16": "The quad-core ARM chip inside the plug-and-play game stick. It runs Linux 3.4 and has a Mali GPU.",
    "armhf": "32-bit ARM with hardware floating point. The original game binary is compiled for this architecture.",
    "GIFtag": "A PlayStation 2 graphics command header that tells the hardware how many registers and how much data follow in a drawing packet.",
    "Graphics Synthesizer": "The PS2's graphics chip. It uses one flat memory space for everything: textures, framebuffers, and palettes all share the same window.",
    "PSMT4": "A PS2 pixel format that stores 4-bit color indices, swizzled in a fixed page-block-column pattern.",
    "VU0": "The PS2's Vector Unit 0, a coprocessor for 3D math. Sony provided macro functions (sceVu0*) that the game's code still calls by name.",
    // AI / ML
    "LLM": "Large Language Model: an AI system trained on text to predict the next word. Used here as coding agents, image judges, and text generators.",
    "token": "A word or piece of a word that an AI model processes. Models read and write text as sequences of tokens.",
    "context window": "How much text an AI model can 'see' at once, measured in tokens. Larger windows let the model hold more of the project in mind.",
    "quantization": "Compressing a model's weights to use less memory (at some cost in quality). Formats range from 2-bit (IQ2_XXS) to full precision (BF16).",
    "chain-of-thought": "The reasoning text an AI model generates before giving its answer. Also called CoT or 'thinking'.",
    "CoT": "Chain of Thought: the internal reasoning text an AI model generates before giving its answer.",
    "TTFT": "Time To First Token: how long the model takes to start responding. Under heavy load this can be much longer than the generation time.",
    "vision model": "An AI model that accepts images as input, used here to compare screenshots of the original game against the reimplementation.",
    "Stop hook": "A Claude Code mechanism that runs a check every time the agent tries to stop, forcing it to continue if a goal condition isn't met.",
    "worktree": "A separate git working directory that shares the same commit history, allowing parallel work without branches colliding.",
    "workpool": "omp's named subagent pool: each member gets its own transcript file and runs as an independent task.",
    "hallucination": "When an AI model generates plausible-sounding but false information.",
    "inference": "Running an AI model to generate output (as opposed to training it). Also used in this report to mean a conclusion drawn from evidence.",
    // tools
    "Ghidra": "A reverse-engineering tool from the NSA that decompiles machine code into readable C-like pseudocode.",
    "Binary Ninja": "A commercial decompiler similar to Ghidra, used here as a second opinion on decompiled code.",
    "MCP": "Model Context Protocol: a standard for connecting AI agents to external tools (decompilers, file systems, browsers).",
    "PCSX2": "An open-source PlayStation 2 emulator. Its source code was consulted as a reference for PS2 graphics hardware behavior.",
    "qemu-user": "A program that runs ARM binaries on x86 computers by translating instructions on the fly.",
    "Xvfb": "X Virtual Framebuffer: a virtual display server that lets graphical programs run without a real monitor.",
    "llvmpipe": "A software renderer that draws 3D graphics on the CPU when no GPU is available. Part of the Mesa graphics library.",
    "Emscripten": "A compiler that converts C/C++ code into WebAssembly, allowing native programs to run in a web browser.",
    "WebGL2": "The browser's 3D graphics API. Stricter than desktop OpenGL: rejects some valid constructs and has different error behavior.",
    "EVIOCGKEY": "The Linux ioctl call that reads the current button state from a controller device. The project routes all input through this interface.",
    // project-specific
    "BLOCK_A\u2013K": "Eleven reverse-engineering reports covering the game engine from platform (A) through sound (K). Each documents one subsystem with addresses, pseudocode, and behavioral notes.",
    "BLOCKING_COMPONENTS": "A 4,368-line work order listing 48 tasks across 7 phases, written by one AI as instructions for a second AI to reverse-engineer.",
    "REVISIT": "A marker placed in code where a table value or data stride is unknown, flagging the spot for later investigation.",
    "coverage gate": "A script that checks every named function and data object from the original binary appears in the reimplementation's source code.",
    "oki": "The game's internal term for scenery and objects placed in the 3D world (buildings, trees, signals, fences).",
    "taikou": "The game's term for other trains running on the track alongside the player.",
    "SSIM": "Structural Similarity Index: a metric that compares two images for visual likeness (1.0 = identical).",
    "MAE": "Mean Absolute Error: the average pixel difference between two images (0 = identical).",
    "BiDi": "WebDriver BiDi: a browser automation protocol used to drive and verify the web demo in Firefox.",
    "Gitea": "A self-hosted git server with CI/CD (like a private GitHub), running on the project's LAN.",
  };

  // tags whose text we skip
  const SKIP = new Set(["CODE", "PRE", "BLOCKQUOTE", "SCRIPT", "STYLE", "SVG", "A", "TITLE", "TEXTAREA"]);
  // terms already wrapped (don't double-wrap)
  let wrapped = 0;
  const MAX_PER_PAGE = 30;

  function walk(node) {
    if (wrapped >= MAX_PER_PAGE) return;
    if (node.nodeType === 3) { // text node
      const text = node.textContent;
      // find the first matching term
      for (const [term, def] of Object.entries(TERMS)) {
        if (wrapped >= MAX_PER_PAGE) return;
        const idx = text.indexOf(term);
        if (idx === -1) continue;
        // skip if inside a word (check boundaries)
        const chBefore = idx > 0 ? text[idx - 1] : " ";
        const chAfter = idx + term.length < text.length ? text[idx + term.length] : " ";
        if (/\w/.test(chBefore) || /\w/.test(chAfter)) continue;
        // split the text node: before / term-span / after
        const beforeText = text.slice(0, idx);
        const afterText = text.slice(idx + term.length);
        const span = document.createElement("span");
        span.className = "term";
        span.setAttribute("data-tip", def);
        span.textContent = term;
        // set this node to only the before-text
        node.textContent = beforeText;
        // insert the term span right after
        node.parentNode.insertBefore(span, node.nextSibling);
        // insert the after-text node after the span
        const restNode = document.createTextNode(afterText);
        span.parentNode.insertBefore(restNode, span.nextSibling);
        wrapped++;
        // continue walking the after-text
        if (afterText.length > 0) walk(restNode);
        return;
      }
    } else if (node.nodeType === 1) { // element node
      if (SKIP.has(node.tagName)) return;
      if (node.classList.contains("term")) return;
      for (const child of [...node.childNodes]) {
        walk(child);
        if (wrapped >= MAX_PER_PAGE) return;
      }
    }
  }

  // run after DOM is ready
  function init() {
    const main = document.querySelector("main");
    if (main) walk(main);
  }
  if (document.readyState === "loading") {
    document.addEventListener("DOMContentLoaded", init);
  } else {
    init();
  }
})();
