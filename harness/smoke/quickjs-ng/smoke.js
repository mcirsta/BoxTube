// QuickJS-NG smoke test. Prints "PASS name" / "FAIL name: why" and a final summary line.
var results = [], pending = 0, failed = 0;
function ok(name, cond, extra) {
  if (!cond) failed++;
  console.log((cond ? "PASS " : "FAIL ") + name + (extra !== undefined ? "  [" + extra + "]" : ""));
}
function t(name, fn) {
  try { var r = fn(); ok(name, r === true, r === true ? undefined : "returned " + String(r)); }
  catch (e) { ok(name, false, "threw " + e); }
}

t("eval", () => { var loc = 5; return eval("var ev = 6 * 7; ev + loc") === 47 && ev === 42 && (0, eval)("typeof loc") === "undefined"; });
t("indirect eval global", () => { (0, eval)("var __g1 = 5"); return globalThis.__g1 === 5; });
t("new Function", () => new Function("a", "b", "return a * b")(6, 7) === 42);
t("Function.prototype.toString source", () => {
  function foo(a, b) { /* keep me */ return a + b; }
  var s = foo.toString();
  var nf = new Function("x", "return x+1 /*c*/").toString();
  return s === "function foo(a, b) { /* keep me */ return a + b; }" && nf.indexOf("return x+1 /*c*/") > 0
    && (class A { m() { return 1 } }).toString() === "class A { m() { return 1 } }"
    && ((x) => x * 2).toString() === "(x) => x * 2";
});
t("regex lookbehind", () => "price: $42 €17".match(/(?<=\$)\d+/)[0] === "42" && "a1b2".replace(/(?<!a)\d/g, "X") === "a1bX");
t("regex named groups", () => {
  var m = /(?<y>\d{4})-(?<m>\d{2})/u.exec("on 2026-12-06");
  return m.groups.y === "2026" && m.groups.m === "12" && "2026-12".replace(/(?<y>\d+)-(?<m>\d+)/, "$<m>/$<y>") === "12/2026";
});
t("regex misc (sticky, dotAll, unicode props, matchAll, d flag, v flag)", () => {
  var r = /a.c/sy; r.lastIndex = 1;
  return r.test("xa\nc") && /\p{Lu}/u.test("É") && [..."a1b22".matchAll(/\d+/g)].length === 2
    && /b/d.exec("ab").indices[0][0] === 1 && /[\p{L}--[a-z]]/v.test("A");
});
t("typed arrays / ArrayBuffer / DataView", () => {
  var buf = new ArrayBuffer(16), dv = new DataView(buf), u8 = new Uint8Array(buf);
  dv.setUint32(0, 0xdeadbeef, false); dv.setFloat64(8, Math.PI, true);
  var f = new Float32Array([1.5, 2.5]), u32 = new Uint32Array(buf, 0, 1);
  dv.setBigUint64(0, 0x0102030405060708n);
  return u8[7] === 8 && dv.getFloat64(8, true) === Math.PI && f[1] === 2.5
    && new Uint8Array([1, 2, 3]).subarray(1).join() === "2,3" && u32.length === 1
    && new Int16Array([70000])[0] === 4464 && new Uint8ClampedArray([300])[0] === 255
    && buf.slice(4, 8).byteLength === 4 && new Float64Array(2).BYTES_PER_ELEMENT === 8;
});
t("Proxy / Reflect", () => {
  var log = [];
  var p = new Proxy({ a: 1 }, {
    get(tg, k, r) { log.push("get:" + String(k)); return Reflect.get(tg, k, r); },
    has(tg, k) { log.push("has:" + String(k)); return k in tg; },
    set(tg, k, v) { tg[k] = v * 2; return true; },
    ownKeys(tg) { return Reflect.ownKeys(tg).concat("z"); },
    getOwnPropertyDescriptor(tg, k) { return k === "z" ? { value: 0, enumerable: true, configurable: true } : Reflect.getOwnPropertyDescriptor(tg, k); }
  });
  p.b = 21;
  return p.a === 1 && ("a" in p) && p.b === 42 && Object.keys(p).join() === "a,b,z" && log.join() === "get:a,has:a,get:b"
    && Reflect.apply(Math.max, null, [1, 3]) === 3 && Reflect.construct(Date, [0]).getTime() === 0
    && Reflect.ownKeys({ x: 1, [Symbol.iterator]: 2 }).length === 2;
});
t("property descriptors", () => {
  var o = {};
  Object.defineProperty(o, "x", { value: 1, writable: false, enumerable: false, configurable: false });
  var d = Object.getOwnPropertyDescriptor(o, "x"), threw = false;
  try { (function () { "use strict"; o.x = 2; })(); } catch (e) { threw = e instanceof TypeError; }
  var fr = Object.freeze({ q: 1 });
  return d.value === 1 && !d.writable && !d.enumerable && !d.configurable && threw && Object.keys(o).length === 0
    && Object.isFrozen(fr) && Object.getOwnPropertyNames(o)[0] === "x"
    && Object.getOwnPropertyDescriptors({ get g() { return 1 } }).g.get !== undefined;
});
t("BigInt", () => 2n ** 100n === 1267650600228229401496703205376n && BigInt("0xff") === 255n && typeof 1n === "bigint"
  && BigInt.asUintN(64, -1n) === 18446744073709551615n);
t("BigInt exact", () => (123456789012345678901234567890n * 987654321n).toString() === "121932631124828532112482853211126352690" && Number(2n ** 53n) === 9007199254740992 && -7n / 2n === -3n);
t("deep recursion caught", () => {
  var depth = 0, caught = null;
  function rec() { depth++; rec(); }
  try { rec(); } catch (e) { caught = e; }
  var d1 = depth; depth = 0;
  try { rec(); } catch (e) { caught = e; }  // a second time: engine still healthy
  console.log("     recursion depth reached: " + d1 + " / " + depth + ", error: " + caught);
  return caught instanceof RangeError || caught instanceof Error;
});
t("deep recursion caught (non-trivial frames, JSON/regex nesting)", () => {
  var c = 0, a = [], x = a;
  for (var i = 0; i < 200000; i++) { x[0] = []; x = x[0]; }
  try { JSON.stringify(a); } catch (e) { c++; }
  try { new RegExp("(".repeat(100000) + ")".repeat(100000)); } catch (e) { c++; }
  try { eval("(".repeat(100000) + "1" + ")".repeat(100000)); } catch (e) { c++; }
  return c >= 2 ? true : "caught " + c;
});
t("Date", () => {
  var d = new Date(Date.UTC(2026, 11, 6, 12, 30, 15, 123));
  return d.toISOString() === "2026-12-06T12:30:15.123Z" && Date.parse("2020-02-29T00:00:00Z") === 1582934400000
    && typeof Date.now() === "number" && Date.now() > 1.7e12 && !isNaN(new Date().getTimezoneOffset())
    && new Date("Sun, 06 Dec 2026 12:30:15 GMT").getUTCHours() === 12 && typeof d.toLocaleString() === "string";
});
t("Math.random", () => {
  var s = new Set(); for (var i = 0; i < 1000; i++) { var r = Math.random(); if (!(r >= 0 && r < 1)) return "range"; s.add(r); }
  return s.size > 990;
});
t("Math misc", () => Math.imul(0xffffffff, 5) === -5 && Math.clz32(1) === 31 && Math.fround(5.5) === 5.5 && Math.trunc(-4.7) === -4 && Math.hypot(3, 4) === 5
  && (0.1 + 0.2).toString() === "0.30000000000000004" && (1e21).toString() === "1e+21" && (123.456).toFixed(2) === "123.46" && parseFloat("1.7976931348623157e308") === Number.MAX_VALUE);
t("JSON", () => {
  var s = JSON.stringify({ a: [1, "x", null, { b: true }], u: undefined, d: new Date(0), n: 1e21, s: " \ud800" }, null, 1);
  var o = JSON.parse('{"a":[1,2,{"b":"\\u00e9"}],"big":12345678901234567890}', (k, v) => typeof v === "number" && k !== "big" ? v + 1 : v);
  var threw = false; try { JSON.parse("{bad"); } catch (e) { threw = e instanceof SyntaxError; }
  return s.indexOf('"d": "1970-01-01T00:00:00.000Z"') > 0 && s.indexOf("\\ud800") > 0 && o.a[2].b === "é" && o.a[0] === 2 && threw;
});
t("labelled loops", () => {
  var n = 0;
  outer: for (var i = 0; i < 10; i++) { inner: for (var j = 0; j < 10; j++) { if (j === 3) continue outer; if (i === 5) break outer; n++; } }
  blk: { n += 100; if (n > 0) break blk; n = -1; }
  return n === 115;
});
t("getters / setters", () => {
  var o = { _v: 1, get v() { return this._v * 2; }, set v(x) { this._v = x + 1; } };
  class C { static #count = 0; #p = 5; get p() { return this.#p; } set p(x) { this.#p = x; C.#count++; } static get count() { return C.#count; } }
  var c = new C(); c.p = 9; o.v = 10;
  return o.v === 22 && c.p === 9 && C.count === 1;
});
t("Symbol", () => {
  var s = Symbol("desc"), o = { [s]: 1, [Symbol.toPrimitive]() { return 42; }, [Symbol.toStringTag]: "Zed" };
  class It { *[Symbol.iterator]() { yield 1; yield 2; } }
  return s.description === "desc" && Symbol.for("k") === Symbol.for("k") && +o === 42 && String(o) === "42" && Object.prototype.toString.call(o) === "[object Zed]"
    && [...new It()].join() === "1,2" && Object.getOwnPropertySymbols(o).length === 3 && typeof Symbol.asyncIterator === "symbol";
});
t("generators", () => {
  function* g() { var x = yield 1; try { yield x * 2; } finally { yield 99; } return 7; }
  var it = g(), a = it.next(), b = it.next(21), c = it.return(5), d = it.next();
  function* fib() { var [a, b] = [0, 1]; for (;;) { yield a; [a, b] = [b, a + b]; } }
  var f = []; for (var v of fib()) { if (v > 50) break; f.push(v); }
  return a.value === 1 && b.value === 42 && c.value === 99 && d.value === 5 && d.done && f.join() === "0,1,1,2,3,5,8,13,21,34";
});
t("ES2020+ syntax (?. ?? ??= spread destructuring tagged templates, class fields, static blocks)", () => {
  var o = { a: { b: null } }, { a: { b = 3 } = {}, ...rest } = { a: {}, z: 1 }; o.a.b ??= 5;
  class K { static x; static { K.x = 4; } y = 2; }
  return o?.a?.b === 5 && (o.q ?? 7) === 7 && b === 3 && rest.z === 1 && ((s, ...v) => s.raw[0] + v[0])`a\n${1}` === "a\\n1" && K.x + new K().y === 6
    && [1, [2, [3]]].flat(Infinity).at(-1) === 3 && Object.fromEntries(new Map([["k", 1]])).k === 1 && "abc".replaceAll("b", "x") === "axc" && 1_000 === 1000;
});
t("Map/Set/WeakMap/WeakRef, structuredClone-ish, globalThis", () => {
  var k = {}, wm = new WeakMap([[k, 1]]), wr = new WeakRef(k);
  return wm.get(k) === 1 && wr.deref() === k && new Set([1, 1, 2]).size === 2 && typeof globalThis === "object" && typeof queueMicrotask === "function";
});
t("string/encoding helpers present", () => [typeof escape, typeof unescape, typeof encodeURIComponent, typeof decodeURIComponent, typeof String.prototype.normalize, typeof atob, typeof btoa].join() === "function,function,function,function,function,function,function"
  && decodeURIComponent("%E2%82%AC") === "€" && "é".normalize("NFD").length === 2);
t("large string / array ops", () => {
  var s = "ab".repeat(1 << 20), parts = s.split("b"), a = new Array(300000).fill(0).map((_, i) => i);
  a.sort((x, y) => y - x);
  return s.length === 2097152 && parts.length === 1048577 && a[0] === 299999 && String.fromCharCode.apply(null, new Array(60000).fill(65)).length === 60000;
});

// qjs has no global timers; they live in the "os" module (exposed as a global by `qjs --std`).
var setTimeout = globalThis.setTimeout || (typeof os !== "undefined" ? os.setTimeout : undefined);
ok("host timers (informational: global setTimeout " + (typeof globalThis.setTimeout) + ", os.setTimeout " + (typeof os !== "undefined" ? typeof os.setTimeout : "n/a") + ")", typeof setTimeout === "function");
// --- async section: microtask ordering, promises, async/await, async generators ---
var order = [];
pending++;
setTimeout(() => order.push("timeout"), 0);
Promise.resolve().then(() => order.push("micro1"));
queueMicrotask(() => order.push("micro2"));
(async function () {
  order.push("async-start");
  await null;
  order.push("after-await");
  var r = await Promise.all([1, Promise.resolve(2), new Promise(res => setTimeout(() => res(3), 5))]);
  var rs = await Promise.allSettled([Promise.reject(new Error("x")), 1]);
  var any = await Promise.any([Promise.reject(1), Promise.resolve("any")]);
  var race = await Promise.race([new Promise(r => setTimeout(r, 50, "slow")), "fast"]);
  async function* ag() { yield 1; await null; yield 2; }
  var sum = 0; for await (var v of ag()) sum += v;
  var caught; try { await (async () => { throw new TypeError("boom"); })(); } catch (e) { caught = e; }
  var fin = 0; await Promise.resolve(1).finally(() => { fin = 1; });
  return { r, rs, any, race, sum, caught, fin };
})().then(x => {
  ok("Promise.all/allSettled/any/race", x.r.join() === "1,2,3" && x.rs[0].status === "rejected" && x.rs[1].value === 1 && x.any === "any" && x.race === "fast");
  ok("async/await + async generators + finally", x.sum === 3 && x.caught instanceof TypeError && x.fin === 1);
  ok("microtask ordering", order.join() === "async-start,sync-end,micro1,micro2,after-await,timeout", order.join());
}).catch(e => ok("async section", false, String(e))).finally(() => {
  console.log(failed === 0 ? "SMOKE RESULT: ALL PASS" : "SMOKE RESULT: " + failed + " FAILED");
});
order.push("sync-end");
