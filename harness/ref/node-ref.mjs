// Desktop reference: runs the shared workload scripts inside a bare V8 context (node:vm) so that,
// like an embedded engine, only ECMAScript built-ins exist plus the __host_* functions.
// Usage: node node-ref.mjs <task> [args]    tasks: player <playerFile> | bg [--dom probe|none|<file>] [--live]
import vm from "node:vm";
import { readFileSync, writeFileSync, mkdirSync } from "node:fs";
import { join, dirname, resolve } from "node:path";
import { fileURLToPath } from "node:url";
import { performance } from "node:perf_hooks";
import { fetchChallenge, generateIT } from "./net.mjs";

const HERE = dirname(fileURLToPath(import.meta.url));
const ROOT = resolve(HERE, "..", "..");
const JS = join(ROOT, "harness", "js");

export function makeRuntime(extraScripts = []) {
  const logs = [];
  const sandbox = {
    __host_log: (s) => { logs.push(s); if (process.env.REF_VERBOSE) console.log(s); },
    __host_now: () => performance.now(),
    // a second realm for the shim's <iframe>.contentWindow (cw.Object !== Object, as in a browser); BT_NO_REALM=1 disables
    ...(process.env.BT_NO_REALM ? {} : { __host_new_realm: () => vm.runInNewContext("globalThis") }),
    ...(process.env.BT_UA ? { __BT_UA: process.env.BT_UA } : {}),
    __host_random: () => Math.random(),
    __host_read: (p) => readFileSync(resolve(ROOT, p), "utf8"),
    __host_write: (p, s) => { mkdirSync(dirname(resolve(ROOT, p)), { recursive: true }); writeFileSync(resolve(ROOT, p), s); },
  };
  const missing = new Map();
  const builtins = new Set(Object.getOwnPropertyNames(globalThis));
  const note = (t, k) => { if (typeof k === "string" && !(k in t) && !builtins.has(k)) missing.set(k, (missing.get(k) || 0) + 1); };
  const box = process.env.REF_PROBE
    ? new Proxy(Object.assign(sandbox, { __PROBE: process.env.REF_PROBE === "all" ? "all" : true }), {
        has(t, k) { note(t, k); return k in t; },
        getOwnPropertyDescriptor(t, k) { note(t, k); return Reflect.getOwnPropertyDescriptor(t, k); },
      })
    : sandbox;
  const ctx = vm.createContext(box, { microtaskMode: "afterEvaluate" });
  const ev = (src, name = "eval") => vm.runInContext(src, ctx, { filename: name });
  for (const f of ["shim.js", ...extraScripts, "vendor/ytsolver.js", "driver.js"]) ev(readFileSync(join(JS, f), "utf8"), f);
  async function run(expr, timeoutMs = 60000) {
    const t0 = performance.now();
    ev(`__run(function(){ return ${expr}; })`);
    for (;;) {
      const wait = ev("__timers_run()");
      const st = ev("__op_state()");
      if (st[0] !== "P") {
        const ms = performance.now() - t0;
        if (st[0] === "E") throw Object.assign(new Error(st.slice(1)), { ms });
        return { value: st.slice(1), ms };
      }
      if (performance.now() - t0 > timeoutMs) throw new Error("timeout; pending timers=" + ev("__timers_pending()"));
      await new Promise((r) => setTimeout(r, wait < 0 ? 5 : Math.min(wait, 20)));
    }
  }
  return { ev, run, logs, missing };
}

const HEADERS = {
  "content-type": "application/json+protobuf",
  "x-goog-api-key": "AIzaSyDyT5W0Jh49F30Pqqtyfdf7pDLFKLJoAnw",
  "x-user-agent": "grpc-web-javascript/0.1",
  "user-agent": "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/158.0.0.0 Safari/537.36",
};

async function main() {
  const [task, ...args] = process.argv.slice(2);
  const out = { task, args, node: process.version, stages: {} };
  const stage = async (name, p) => { const r = await p; out.stages[name] = { ms: +r.ms.toFixed(2), value: r.value.length > 200 ? r.value.slice(0, 200) + "…" : r.value }; return r.value; };
  if (task === "player") {
    const file = args[0];
    const pre = `build/work/ref-${file.replace(/[^\w.-]/g, "_")}.pre.js`;
    const rt = makeRuntime();
    await stage("preprocess", rt.run(`yt_preprocess(${JSON.stringify(file)}, ${JSON.stringify(pre)})`));
    await stage("load", rt.run(`yt_load(${JSON.stringify(pre)})`));
    const sigIn = Array.from({ length: 0x6b }, (_, i) => String.fromCharCode(i)).join("");
    await stage("n_first", rt.run(`yt_solve("n", "rYKKd90cGmViBQaX")`));
    await stage("n_warm", rt.run(`yt_solve("n", "rYKKd90cGmViBQaX")`));
    const sig = await stage("sig", rt.run(`yt_solve("sig", ${JSON.stringify(sigIn)})`));
    out.sigHex = Buffer.from(sig, "latin1").toString("hex").toUpperCase();
    out.n = out.stages.n_warm.value;
    out.touched = JSON.parse(rt.ev("__touched()"));
  } else if (task === "bg") {
    const domIdx = args.indexOf("--dom");
    const dom = domIdx >= 0 ? args[domIdx + 1] : "dom";
    const live = args.includes("--live");
    let dir = args.find((a) => a.startsWith("fixtures/")) || "fixtures/2026-12-06";
    if (args.includes("--fresh")) { dir = "build/work/live-ref"; await fetchChallenge(dir); }
    const rt = makeRuntime(dom === "none" ? [] : dom === "probe" ? ["dom-probe.js"] : dom === "dom" ? ["dom-data.js", "dom-ifaces.js", "dom.js"] : [dom]);
    try {
      await stage("load", rt.run(`bg_load("${dir}/botguard-interpreter.js")`));
      await stage("init", rt.run(`bg_init("${dir}/botguard-challenge.json")`));
      const resp = await stage("snapshot", rt.run(`bg_snapshot()`));
      out.botguardResponseChars = resp.length;
      if (live) {
        const t0 = performance.now();
        const it = await generateIT(resp);
        out.stages.generateIT = { ms: +(performance.now() - t0).toFixed(2), status: it.status };
        const integrityToken = it.integrityToken;
        out.integrity = { chars: integrityToken ? integrityToken.length : 0, ttl: it.ttl, refresh: it.refresh, fallbackOnly: !integrityToken && !!it.fallback };
        if (!integrityToken) throw new Error("no integrity token (server rejected attestation): " + it.body.slice(0, 80));
        await stage("minter", rt.run(`bg_minter(${JSON.stringify(integrityToken)})`));
        out.token = await stage("mint", rt.run(`bg_mint("dQw4w9WgXcQ")`));
        await stage("mint_warm", rt.run(`bg_mint("jNQXAC9IVRw")`));
      }
    } catch (e) { out.error = e.message.slice(0, 1500); }
    out.events = rt.ev("bg_events()");
    out.touched = JSON.parse(rt.ev("__touched()"));
    out.logs = rt.logs.slice(0, 40);
    if (rt.missing.size) out.missingGlobals = Object.fromEntries(rt.missing);
  }
  console.log(JSON.stringify(out, null, 1));
}
if (process.argv[1] && resolve(process.argv[1]) === fileURLToPath(import.meta.url)) await main();
