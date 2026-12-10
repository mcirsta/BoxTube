// Network helpers for the desktop reference (the embedded harness does these natively).
import { mkdirSync, writeFileSync } from "node:fs";
import { resolve, dirname } from "node:path";
import { fileURLToPath } from "node:url";
export const ROOT = resolve(dirname(fileURLToPath(import.meta.url)), "..", "..");
export const UA = "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/159.0.0.0 Safari/537.36";
export const REQUEST_KEY = "O43z0dpjhgX20SCx4KAo";
export const HEADERS = {
  "content-type": "application/json+protobuf",
  "x-goog-api-key": "AIzaSyDyT5W0Jh49F30Pqqtyfdf7pDLFKLJoAnw",
  "x-user-agent": "grpc-web-javascript/0.1",
  "user-agent": UA,
};
const descramble = (s) => Buffer.from(Buffer.from(s, "base64").map((b) => (b + 97) & 0xff)).toString("utf8");
/** Fetches a fresh challenge and writes botguard-interpreter.js + botguard-challenge.json into relDir. */
export async function fetchChallenge(relDir) {
  const r = await fetch("https://www.youtube.com/api/jnn/v1/Create", { method: "POST", headers: HEADERS, body: JSON.stringify([REQUEST_KEY]) });
  if (!r.ok) throw new Error("Create " + r.status);
  const raw = await r.json();
  let d = [];
  if (raw.length > 1 && typeof raw[1] === "string") d = JSON.parse(descramble(raw[1]));
  else if (raw.length && typeof raw[0] === "object") d = raw[0];
  const [messageId, wrappedScript, wrappedUrl, interpreterHash, program, globalName] = d;
  const pick = (a) => (Array.isArray(a) ? a.find((v) => v && typeof v === "string") : undefined);
  let js = pick(wrappedScript);
  const url = pick(wrappedUrl);
  if (!js && url) js = await (await fetch(url.startsWith("//") ? "https:" + url : url, { headers: { "user-agent": UA } })).text();
  const dir = resolve(ROOT, relDir);
  mkdirSync(dir, { recursive: true });
  writeFileSync(resolve(dir, "botguard-interpreter.js"), js);
  writeFileSync(resolve(dir, "botguard-challenge.json"), JSON.stringify({ messageId, interpreterHash, globalName, program, requestKey: REQUEST_KEY, fetched: new Date().toISOString() }));
  return { interpreterHash, globalName, js, program };
}
export async function generateIT(botguardResponse) {
  const r = await fetch("https://www.youtube.com/api/jnn/v1/GenerateIT", { method: "POST", headers: HEADERS, body: JSON.stringify([REQUEST_KEY, botguardResponse]) });
  const body = await r.text();
  let j = []; try { j = JSON.parse(body); } catch {}
  return { status: r.status, integrityToken: j[0] || null, ttl: j[1], refresh: j[2], fallback: j[3] || null, body };
}

// How to start a harness. A Windows program is started as it is. "wsl:armv7" / "wsl:x64" is the Linux build run
// inside WSL (ARMv7 under qemu-arm as a Cortex-A8, see scripts/arm32/run.sh); it sees the repository under /mnt.
export function harnessCmd(exe) {
  const m = /^wsl:(\w+)$/.exec(exe);
  if (!m) return { cmd: exe, pre: [], root: ROOT };
  const root = "/mnt/" + ROOT[0].toLowerCase() + ROOT.slice(2).replace(/\\/g, "/");
  return { cmd: "wsl.exe", pre: ["-d", process.env.BT_WSL_DISTRO || "archlinux", "--", "env", "BT_ARCH=" + m[1], "bash", root + "/scripts/arm32/run.sh"], root };
}
