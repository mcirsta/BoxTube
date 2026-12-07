// JSC smoke test. Works in jsc.exe shell (print) and in the embedder (print supplied natively).
var results = [];
function check(name, fn) {
    try {
        var r = fn();
        results.push((r === true ? "PASS " : "FAIL ") + name + (r === true ? "" : " -> " + r));
    } catch (e) { results.push("FAIL " + name + " threw " + e); }
}
check("eval", () => eval("1+2") === 3 && (0, eval)("typeof results") === "object");
check("new Function", () => new Function("a", "b", "return a*b")(6, 7) === 42);
check("Function.prototype.toString", () => {
    function foo(a, b) { /* keep me */ return a + b; }
    return foo.toString() === "function foo(a, b) { /* keep me */ return a + b; }";
});
check("regex lookbehind", () => "price: $42, €17".replace(/(?<=\$)\d+/, "X") === "price: $X, €17" && /(?<!\$)\b\d+/.exec("$42 17")[0] === "17");
check("regex named groups", () => { var m = /(?<y>\d{4})-(?<m>\d{2})/u.exec("on 2026-12"); return m.groups.y === "2026" && m.groups.m === "12"; });
check("regex unicode sets / sticky / dotAll", () => /\p{Lu}./su.test("Ä\n") && /a/y.test("a"));
check("typed arrays", () => {
    var b = new ArrayBuffer(16), f = new Float64Array(b), u = new Uint8Array(b);
    f[0] = 1.5; var dv = new DataView(b); dv.setUint32(8, 0xdeadbeef, true);
    return u[7] === 0x3f && new Uint32Array(b)[2] === 0xdeadbeef && Uint8Array.from([3,1,2]).sort().join() === "1,2,3";
});
check("Proxy/Reflect", () => {
    var log = [];
    var p = new Proxy({a: 1}, { get(t, k, r) { log.push(k); return Reflect.get(t, k, r); }, has(t, k) { return k === "zz" || Reflect.has(t, k); } });
    return p.a === 1 && ("zz" in p) && log.join() === "a" && Reflect.ownKeys({x:1, [Symbol.iterator]:2}).length === 2;
});
check("BigInt", () => (2n ** 100n).toString() === "1267650600228229401496703205376" && BigInt.asUintN(8, 257n) === 1n && typeof 1n === "bigint");
check("deep recursion -> RangeError", () => {
    function rec(n) { return rec(n + 1) + 1; }
    try { rec(0); return "no throw"; } catch (e) { return e instanceof RangeError; }
});
check("generators", () => {
    function* g() { var x = yield 1; yield x * 2; return 9; }
    var it = g(); var a = it.next().value, b = it.next(21).value, c = it.next();
    return a === 1 && b === 42 && c.done && c.value === 9 && [...(function*(){ yield* [1,2,3]; })()].length === 3;
});
check("modern syntax", () => { class A { #p = 1; static s = 2; get p() { return this.#p; } } var o = {a: {b: null}}; return new A().p === 1 && A.s === 2 && (o?.a?.b ?? 5) === 5 && [1,[2,[3]]].flat(Infinity).at(-1) === 3; });
check("WeakRef/FinalizationRegistry/globalThis", () => typeof WeakRef === "function" && typeof FinalizationRegistry === "function" && typeof globalThis === "object");
check("Intl (ICU)", () => typeof Intl === "object" && new Intl.NumberFormat("de-DE").format(1234567.5) === "1.234.567,5" && "ä".localeCompare("z", "sv") > 0);
check("JSON/Date", () => JSON.stringify({a:[1,{b:2}]}) === '{"a":[1,{"b":2}]}' && new Date(Date.UTC(2026, 11, 6)).toISOString() === "2026-12-06T00:00:00.000Z");

// Promise / microtask ordering and async/await: verified after the synchronous part.
var order = [];
Promise.resolve().then(() => order.push("p1")).then(() => order.push("p3"));
if (typeof queueMicrotask === "function") queueMicrotask(() => order.push("qm"));
(async function () {
    order.push("a0");
    await null;
    order.push("a1");
    var v = await new Promise(r => r(7));
    order.push("a" + v);
    try { await Promise.reject(new Error("boom")); } catch (e) { order.push(e.message); }
    async function* ag() { yield 1; yield 2; }
    var s = 0; for await (var x of ag()) s += x;
    order.push("ag" + s);
})().then(() => {
    var got = order.join(",");
    var want = typeof queueMicrotask === "function" ? "a0,sync,p1,qm,a1,p3,a7,boom,ag3" : "a0,sync,p1,a1,p3,a7,boom,ag3";
    results.push((got === want ? "PASS " : "FAIL ") + "Promise/microtasks + async/await order" + (got === want ? "" : " -> " + got));
    var fails = results.filter(r => r.startsWith("FAIL")).length;
    for (var r of results) print(r);
    print("SMOKE " + (fails ? "FAILED " + fails : "OK") + " (" + results.length + " checks)");
});
order.push("sync");
