// Minimal SABR (server ABR) / UMP probe for the acceptance test.
// It is NOT a downloader: it sends a handful of VideoPlaybackAbrRequest messages for one audio (and
// optionally one video) format, parses the UMP response parts, and reports what the server said about
// the PO token (StreamProtectionStatus part) and how much media it was willing to send.
//
// Message layouts follow LuanRT/googlevideo (protos/video_streaming/*.proto) and yt-dlp's SABR notes.
// Only the fields that are needed are encoded; unknown response fields are skipped.

// ---------------- protobuf (encode) ----------------
const varint = (n) => { const out = []; let v = BigInt(n); if (v < 0n) v += 1n << 64n; do { let b = Number(v & 0x7fn); v >>= 7n; if (v) b |= 0x80; out.push(b); } while (v); return Buffer.from(out); };
const tag = (field, wire) => varint((field << 3) | wire);
export const pb = {
  int: (f, v) => (v === undefined || v === null ? Buffer.alloc(0) : Buffer.concat([tag(f, 0), varint(v)])),
  bytes: (f, v) => (v === undefined || v === null ? Buffer.alloc(0) : Buffer.concat([tag(f, 2), varint(v.length), Buffer.from(v)])),
  str: (f, v) => (v === undefined || v === null ? Buffer.alloc(0) : pb.bytes(f, Buffer.from(String(v), "utf8"))),
  msg: (f, ...parts) => pb.bytes(f, Buffer.concat(parts)),
};
// ---------------- protobuf (decode, schema-less) ----------------
/** Returns Map<fieldNumber, Array<bigint|Buffer>> for one message. */
export function pbDecode(buf) {
  const out = new Map(); let p = 0;
  const rv = () => { let v = 0n, s = 0n; for (;;) { const b = buf[p++]; v |= BigInt(b & 0x7f) << s; if (!(b & 0x80)) return v; s += 7n; if (p > buf.length) throw new Error("pb: truncated varint"); } };
  while (p < buf.length) {
    const key = Number(rv()), f = key >> 3, w = key & 7; let v;
    if (w === 0) v = rv();
    else if (w === 2) { const n = Number(rv()); v = buf.subarray(p, p + n); p += n; }
    else if (w === 5) { v = BigInt(buf.readUInt32LE(p)); p += 4; }
    else if (w === 1) { v = buf.readBigUInt64LE(p); p += 8; }
    else throw new Error("pb: wire type " + w);
    if (!out.has(f)) out.set(f, []);
    out.get(f).push(v);
  }
  return out;
}
const num = (m, f) => (m.has(f) ? Number(m.get(f)[0]) : undefined);
const str = (m, f) => (m.has(f) ? Buffer.from(m.get(f)[0]).toString("utf8") : undefined);

// ---------------- UMP framing ----------------
function umpVarint(buf, p) {
  if (p >= buf.length) return null;
  const b0 = buf[p]; const len = b0 < 128 ? 1 : b0 < 192 ? 2 : b0 < 224 ? 3 : b0 < 240 ? 4 : 5;
  if (p + len > buf.length) return null;
  let v;
  if (len === 1) v = b0;
  else if (len === 2) v = (b0 & 0x3f) + 64 * buf[p + 1];
  else if (len === 3) v = (b0 & 0x1f) + 32 * (buf[p + 1] + 256 * buf[p + 2]);
  else if (len === 4) v = (b0 & 0x0f) + 16 * (buf[p + 1] + 256 * (buf[p + 2] + 256 * buf[p + 3]));
  else v = buf.readUInt32LE(p + 1);
  return [v, p + len];
}
export function umpParts(buf) {
  const parts = []; let p = 0;
  while (p < buf.length) {
    const t = umpVarint(buf, p); if (!t) break;
    const s = umpVarint(buf, t[1]); if (!s) break;
    const end = s[1] + s[0];
    parts.push({ type: t[0], data: buf.subarray(s[1], Math.min(end, buf.length)), truncated: end > buf.length });
    p = end;
  }
  return parts;
}
export const PART = { 20: "MEDIA_HEADER", 21: "MEDIA", 22: "MEDIA_END", 35: "NEXT_REQUEST_POLICY", 42: "FORMAT_INITIALIZATION_METADATA", 43: "SABR_REDIRECT", 44: "SABR_ERROR", 45: "SABR_SEEK", 46: "RELOAD_PLAYER_RESPONSE", 47: "PLAYBACK_START_POLICY", 52: "REQUEST_IDENTIFIER", 53: "REQUEST_CANCELLATION_POLICY", 57: "SABR_CONTEXT_UPDATE", 58: "STREAM_PROTECTION_STATUS", 59: "SABR_CONTEXT_SENDING_POLICY" };
export const SPS = { 1: "OK", 2: "ATTESTATION_PENDING", 3: "ATTESTATION_REQUIRED" };

// ---------------- request ----------------
const formatId = (f, fmt) => pb.msg(f, pb.int(1, fmt.itag), pb.int(2, fmt.lastModified), pb.str(3, fmt.xtags));
function buildRequest({ playerTimeMs, audio, video, ustreamerConfig, poToken, playbackCookie, client, ranges, initialized }) {
  const abrState = pb.msg(1,
    pb.int(16, video ? video.height || 360 : 360),   // last_manual_selected_resolution
    pb.int(21, video ? video.height || 360 : 360),   // sticky_resolution
    pb.int(23, 5_000_000),                            // bandwidth_estimate
    pb.int(28, playerTimeMs),                         // player_time_ms
    pb.int(34, 1),                                    // visibility
    pb.int(40, video ? 0 : 1),                        // enabled_track_types_bitfield: 1 = audio only
  );
  const clientInfo = pb.msg(1, pb.str(12, client.deviceMake), pb.str(13, client.deviceModel), pb.int(16, client.id), pb.str(17, client.version), pb.str(18, client.osName), pb.str(19, client.osVersion));
  const streamerContext = pb.msg(19, clientInfo, poToken ? pb.bytes(2, poToken) : Buffer.alloc(0), playbackCookie ? pb.bytes(3, playbackCookie) : Buffer.alloc(0));
  return Buffer.concat([
    abrState,
    ...initialized.map((f) => formatId(2, f)),
    ...ranges.map((r) => pb.msg(3, formatId(1, r.fmt), pb.int(2, r.startMs), pb.int(3, r.durationMs), pb.int(4, r.startSeq), pb.int(5, r.endSeq),
      pb.msg(6, pb.int(1, r.startMs), pb.int(2, r.durationMs), pb.int(3, 1000)))),
    pb.int(4, playerTimeMs),
    pb.bytes(5, ustreamerConfig),
    formatId(16, audio),
    ...(video ? [formatId(17, video)] : []),
    streamerContext,
  ]);
}

/**
 * Runs up to maxRequests SABR requests, advancing the playhead over what the server delivered.
 * Observed 2026-12-07 on an enforced video (WEB): without a valid token the server answers ATTESTATION_PENDING (2)
 * for about the first 60 s of media, then ATTESTATION_REQUIRED (3) with no media; with a valid token it answers OK (1)
 * from the first request. stopAfterOk=N ends the probe after N consecutive OK responses.
 * @returns {{requests: Array, sps: number[], lastSps: number|null, mediaBytes: number, mediaMs: number, errors: string[], redirects: number, http: number[]}}
 */
export async function sabrProbe({ url, ustreamerConfig, audio, video = null, poToken = null, client, ua, maxRequests = 6, maxBytes = 8 << 20, stopAfterOk = 0 }) {
  let u = new URL(url), playbackCookie = null, playerTimeMs = 0, rn = 1, empty = 0;
  const ranges = new Map();     // itag -> {fmt,startMs,durationMs,startSeq,endSeq}
  const initialized = [];
  const res = { requests: [], sps: [], lastSps: null, mediaBytes: 0, mediaMs: 0, errors: [], redirects: 0, http: [] };
  const fmtOf = (itag) => (audio.itag === itag ? audio : video && video.itag === itag ? video : { itag });
  for (let i = 0; i < maxRequests && res.mediaBytes < maxBytes; i++) {
    const body = buildRequest({ playerTimeMs, audio, video, ustreamerConfig, poToken, playbackCookie, client, ranges: [...ranges.values()], initialized });
    u.searchParams.set("rn", String(rn++));
    const r = await fetch(u, { method: "POST", body, headers: { "content-type": "application/x-protobuf", accept: "application/vnd.yt-ump", "accept-encoding": "identity", "user-agent": ua, origin: "https://www.youtube.com", referer: "https://www.youtube.com/" } });
    res.http.push(r.status);
    const buf = Buffer.from(await r.arrayBuffer());
    const req = { http: r.status, bytes: buf.length, playerTimeMs, parts: {}, sps: null, mediaBytes: 0 };
    res.requests.push(req);
    if (r.status !== 200) break;
    if (!buf.length) { if (++empty >= 2) break; continue; }   // 200 with an empty body: the server ignored the request
    const headers = new Map(); let redirect = null, backoffMs = 0;
    for (const part of umpParts(buf)) {
      const name = PART[part.type] || "T" + part.type;
      req.parts[name] = (req.parts[name] || 0) + 1;
      if (part.type === 21) { req.mediaBytes += part.data.length - 1; continue; }   // first byte = header id
      if (part.type === 22) continue;
      let m; try { m = pbDecode(part.data); } catch (e) { res.errors.push(name + ": " + e.message); continue; }
      if (part.type === 58) { req.sps = num(m, 1); res.sps.push(req.sps); res.lastSps = req.sps; }
      else if (part.type === 44) { const e = `${str(m, 1)} code=${num(m, 2)}`; req.sabrError = e; res.errors.push(e); }
      else if (part.type === 43) { redirect = str(m, 1); }
      else if (part.type === 46) { req.reload = true; res.errors.push("RELOAD_PLAYER_RESPONSE"); }
      else if (part.type === 35) { if (m.has(7)) playbackCookie = Buffer.from(m.get(7)[0]); backoffMs = num(m, 4) || 0; req.backoffMs = backoffMs; }
      else if (part.type === 42) { const fid = m.has(2) ? pbDecode(m.get(2)[0]) : new Map(); const itag = num(fid, 1); if (!initialized.some((f) => f.itag === itag)) initialized.push(fmtOf(itag)); }
      else if (part.type === 20) {
        const h = { itag: num(m, 3), init: !!num(m, 8), seq: num(m, 9), startMs: num(m, 11) || 0, durationMs: num(m, 12) || 0 };
        headers.set(num(m, 1), h);
        if (h.init || h.seq === undefined) continue;
        const cur = ranges.get(h.itag);
        if (!cur) ranges.set(h.itag, { fmt: fmtOf(h.itag), startMs: h.startMs, durationMs: h.durationMs, startSeq: h.seq, endSeq: h.seq });
        else if (h.seq > cur.endSeq) { cur.endSeq = h.seq; cur.durationMs = h.startMs + h.durationMs - cur.startMs; }
      }
    }
    res.mediaBytes += req.mediaBytes;
    if (stopAfterOk && res.sps.length >= stopAfterOk && res.sps.slice(-stopAfterOk).every((x) => x === 1)) { res.mediaMs = Math.min(...[...ranges.values()].map((x) => x.startMs + x.durationMs)); break; }
    req.buffered = [...ranges.values()].map((x) => `${x.fmt.itag}:${x.startMs}+${x.durationMs}ms seq ${x.startSeq}-${x.endSeq}`);
    if (redirect) { u = new URL(redirect); res.redirects++; req.redirect = true; continue; }
    if (req.reload || req.sabrError) break;
    // Advance the playhead to the end of what is buffered for every enabled track (a real player would
    // play through it); the server then has to decide whether to keep serving.
    const ends = [...ranges.values()].map((x) => x.startMs + x.durationMs);
    const newTime = ends.length ? Math.min(...ends) : playerTimeMs;
    res.mediaMs = newTime;
    if (!req.mediaBytes && newTime === playerTimeMs && req.sps === 3) break;          // refused: nothing more will come
    if (audio.approxDurationMs && newTime >= +audio.approxDurationMs - 1000) break;   // reached the end
    playerTimeMs = newTime;
    if (backoffMs) await new Promise((r2) => setTimeout(r2, Math.min(backoffMs, 5000)));
  }
  return res;
}

// ---------------- rebuild (plan-sabr.md, step 0) ----------------
// Collects the media of one or two formats into an image of each original file: every MEDIA_HEADER says where its
// bytes belong (start_range, content_length), so the result can be compared byte for byte with the same format
// downloaded by address. Checks each packet against the track it fills (itag, last-modified, range inside the file).
// startMs > 0 starts there with nothing buffered (a seek): which segments come first, and is the init segment resent?
// Header fields (LuanRT/googlevideo media_header.proto): 1 header_id, 3 itag, 4 lmt, 6 start_range, 8 is_init_seg,
// 9 sequence_number, 11 start_ms, 12 duration_ms, 14 content_length.
export async function sabrRebuild({ url, ustreamerConfig, audio, video = null, poToken = null, client, ua, maxBytes = 8 << 20, maxRequests = 40, startMs = 0, log = () => {} }) {
  let u = new URL(url), playbackCookie = null, playerTimeMs = startMs, rn = 1, empty = 0;
  const tracks = new Map();   // itag -> { fmt, size, img: Buffer, have: [[s,e]...], segs, init, firstSeq, firstStart }
  for (const f of [audio, video].filter(Boolean)) tracks.set(f.itag, { fmt: f, size: +f.contentLength, img: Buffer.alloc(+f.contentLength), have: [], segs: 0, init: null, firstSeq: null, firstStartMs: null, firstStartByte: null });
  const ranges = new Map(), initialized = [], open = new Map();
  const res = { requests: 0, http: [], sps: [], errors: [], redirects: 0, backoffMs: [], foreign: {}, mismatches: [], contextUpdates: 0, tracks: {} };
  const add = (t, s, e) => { t.have.push([s, e]); t.have.sort((a, b) => a[0] - b[0]); const m = []; for (const r of t.have) { if (m.length && r[0] <= m[m.length - 1][1]) m[m.length - 1][1] = Math.max(m[m.length - 1][1], r[1]); else m.push([...r]); } t.have = m; };
  const covered = (t, s, e) => t.have.some((r) => r[0] <= s && r[1] >= e);
  const prefix = (t) => (t.have.length && t.have[0][0] === 0 ? t.have[0][1] : 0);
  const total = (t) => t.have.reduce((n, r) => n + r[1] - r[0], 0);
  const done = () => [...tracks.values()].every((t) => (startMs ? total(t) : prefix(t)) >= Math.min(maxBytes, t.size));
  for (let i = 0; i < maxRequests && !done(); i++) {
    const body = buildRequest({ playerTimeMs, audio, video, ustreamerConfig, poToken, playbackCookie, client, ranges: [...ranges.values()], initialized });
    u.searchParams.set("rn", String(rn++));
    const r = await fetch(u, { method: "POST", body, headers: { "content-type": "application/x-protobuf", accept: "application/vnd.yt-ump", "accept-encoding": "identity", "user-agent": ua, origin: "https://www.youtube.com", referer: "https://www.youtube.com/" } });
    res.http.push(r.status); res.requests++;
    if (r.status !== 200) { res.errors.push("HTTP " + r.status); break; }
    const buf = Buffer.from(await r.arrayBuffer());
    if (!buf.length) { if (++empty >= 3) { res.errors.push("empty answers"); break; } continue; }
    empty = 0;
    let redirect = null, backoffMs = 0, sps = null, stop = false, got = 0;
    for (const part of umpParts(buf)) {
      if (part.truncated) { res.errors.push("truncated part " + part.type); continue; }
      if (part.type === 21) { const h = open.get(part.data[0]); if (h) { h.chunks.push(part.data.subarray(1)); got += part.data.length - 1; } continue; }
      if (part.type === 22) {
        const h = open.get(part.data[0]); open.delete(part.data[0]);
        if (!h) continue;
        const data = Buffer.concat(h.chunks), t = tracks.get(h.itag);
        if (!t) { res.foreign[h.itag] = (res.foreign[h.itag] || 0) + data.length; continue; }   // a format we did not ask for
        if (h.lmt && t.fmt.lastModified && String(h.lmt) !== String(t.fmt.lastModified)) { res.mismatches.push(`itag ${h.itag} lmt ${h.lmt} != ${t.fmt.lastModified}`); continue; }
        if (h.start + data.length > t.size || (h.len && h.len !== data.length)) { res.mismatches.push(`itag ${h.itag} seq ${h.seq} range ${h.start}+${data.length} (header ${h.len}) size ${t.size}`); continue; }
        data.copy(t.img, h.start); add(t, h.start, h.start + data.length);
        if (h.init) t.init = { start: h.start, len: data.length };
        else {
          t.segs++;
          if (t.firstSeq === null) { t.firstSeq = h.seq; t.firstStartMs = h.startMs; t.firstStartByte = h.start; }
          const cur = ranges.get(h.itag);
          if (!cur) ranges.set(h.itag, { fmt: t.fmt, startMs: h.startMs, durationMs: h.durationMs, startSeq: h.seq, endSeq: h.seq });
          else if (h.seq > cur.endSeq) { cur.endSeq = h.seq; cur.durationMs = h.startMs + h.durationMs - cur.startMs; }
        }
        continue;
      }
      let m; try { m = pbDecode(part.data); } catch (e) { res.errors.push((PART[part.type] || part.type) + ": " + e.message); continue; }
      if (part.type === 20) open.set(num(m, 1), { itag: num(m, 3), lmt: m.has(4) ? String(m.get(4)[0]) : null, start: num(m, 6) || 0, init: !!num(m, 8), seq: num(m, 9), startMs: num(m, 11) || 0, durationMs: num(m, 12) || 0, len: num(m, 14) || 0, chunks: [] });
      else if (part.type === 58) { sps = num(m, 1); res.sps.push(sps); }
      else if (part.type === 44) { res.errors.push(`SABR_ERROR ${str(m, 1)} code=${num(m, 2)}`); stop = true; }
      else if (part.type === 43) redirect = str(m, 1);
      else if (part.type === 46) { res.errors.push("RELOAD_PLAYER_RESPONSE"); stop = true; }
      else if (part.type === 35) { if (m.has(7)) playbackCookie = Buffer.from(m.get(7)[0]); backoffMs = num(m, 4) || 0; if (backoffMs) res.backoffMs.push(backoffMs); }
      else if (part.type === 42) { const fid = m.has(2) ? pbDecode(m.get(2)[0]) : new Map(); const itag = num(fid, 1); if (tracks.has(itag) && !initialized.some((f) => f.itag === itag)) initialized.push(tracks.get(itag).fmt); }
      else if (part.type === 57) res.contextUpdates++;
    }
    log(`request ${i + 1}: t=${playerTimeMs} ms, ${got} media bytes, sps ${sps}${backoffMs ? ", backoff " + backoffMs : ""}${redirect ? ", redirect" : ""}`);
    if (stop) break;
    if (redirect) { u = new URL(redirect); res.redirects++; continue; }
    const ends = [...ranges.values()].map((x) => x.startMs + x.durationMs);
    const next = ends.length === tracks.size ? Math.min(...ends) : playerTimeMs;
    if (!got && next === playerTimeMs && sps === 3) { res.errors.push("refused (ATTESTATION_REQUIRED)"); break; }
    playerTimeMs = next;
    if (backoffMs) await new Promise((ok) => setTimeout(ok, Math.min(backoffMs, 10000)));
  }
  for (const [itag, t] of tracks) {
    const ir = t.fmt.initRange, xr = t.fmt.indexRange;
    res.tracks[itag] = { size: t.size, prefix: prefix(t), ranges: t.have.length, segments: t.segs, init: t.init,
      initRange: ir ? `${ir.start}-${ir.end}` : null, initCovered: ir ? covered(t, +ir.start, +ir.end + 1) : null,
      indexRange: xr ? `${xr.start}-${xr.end}` : null, indexCovered: xr ? covered(t, +xr.start, +xr.end + 1) : null,
      firstSeq: t.firstSeq, firstStartMs: t.firstStartMs, firstStartByte: t.firstStartByte, img: t.img };
  }
  return res;
}
