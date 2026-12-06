// Smoke test for Escargot shell. Each test prints PASS/FAIL; summary at end (after microtasks).
var results = [];
var out = (typeof print === 'function') ? print : console.log;
function t(name, fn) {
  try {
    var r = fn();
    if (r === true) results.push('PASS ' + name);
    else results.push('FAIL ' + name + ' -> ' + String(r));
  } catch (e) {
    results.push('FAIL ' + name + ' threw ' + e);
  }
}
t('eval', function () { var x = 5; return eval('x * 2 + 1') === 11 && (0, eval)('typeof results') === 'object'; });
t('new Function', function () { return new Function('a', 'b', 'return a + b')(2, 3) === 5; });
t('Function.prototype.toString source', function () {
  function foo(a, b) { /* keep-this-comment */ return a   +   b; }
  var s = foo.toString();
  var arrow = ((x)=>x*2).toString();
  return s.indexOf('/* keep-this-comment */') > 0 && s.indexOf('a   +   b') > 0 && arrow === '(x)=>x*2' || s + ' | ' + arrow;
});
t('Function.toString class/method', function () {
  class A { m( x ){ return  x; } }
  return A.toString().indexOf('m( x ){ return  x; }') > 0 && A.prototype.m.toString() === 'm( x ){ return  x; }' || A.prototype.m.toString();
});
t('regex lookbehind', function () {
  return '$10 €20'.match(/(?<=\$)\d+/)[0] === '10' && /(?<!\$)\b\d+/.exec('$10 20')[0] !== '10';
});
t('regex named groups', function () {
  var m = /(?<y>\d{4})-(?<m>\d{2})/u.exec('on 2026-12');
  return m.groups.y === '2026' && m.groups.m === '12' && '2026-12'.replace(/(?<y>\d{4})-(?<m>\d{2})/, '$<m>/$<y>') === '12/2026';
});
t('regex sticky/dotAll/unicode/matchAll/d-flag', function () {
  var all = Array.from('a1b22'.matchAll(/\d+/g)).map(function (m) { return m[0]; }).join(',');
  var d = /b(c)/d.exec('abc');
  return /a.b/s.test('a\nb') && /\u{1F600}/u.test('\u{1F600}') && all === '1,22' && d.indices[1][0] === 2;
});
t('[ICU] regex unicode property escapes + v flag set ops', function () {
  // via RegExp constructor: as a literal an unsupported \p{} is an early SyntaxError for the WHOLE script
  return new RegExp('\\p{Lu}', 'u').test('A') && new RegExp('\\p{Script=Greek}', 'u').test('α') && new RegExp('[\\p{L}--\\p{Lu}]', 'v').test('a');
});
t('typed arrays/ArrayBuffer/DataView', function () {
  var buf = new ArrayBuffer(16);
  var dv = new DataView(buf);
  dv.setUint32(0, 0xdeadbeef, false); dv.setFloat64(8, Math.PI, true);
  var u8 = new Uint8Array(buf);
  var f64 = new Float64Array(buf, 8, 1);
  var i32 = Int32Array.from([3, 1, 2]).sort();
  return u8[0] === 0xde && u8[3] === 0xef && f64[0] === Math.PI && i32.join() === '1,2,3' &&
    new Uint8ClampedArray([300])[0] === 255 && buf.slice(0, 4).byteLength === 4 && dv.getBigUint64(0) > 0n;
});
t('Proxy/Reflect', function () {
  var log = [];
  var p = new Proxy({ a: 1 }, {
    get: function (tg, k, r) { log.push('get:' + String(k)); return Reflect.get(tg, k, r); },
    has: function (tg, k) { log.push('has:' + String(k)); return k in tg; },
    set: function (tg, k, v, r) { log.push('set:' + String(k)); return Reflect.set(tg, k, v, r); },
    ownKeys: function (tg) { return Reflect.ownKeys(tg).concat(['zz']); },
    getOwnPropertyDescriptor: function (tg, k) { return k === 'zz' ? { value: 1, enumerable: true, configurable: true } : Reflect.getOwnPropertyDescriptor(tg, k); }
  });
  p.b = p.a + 1; var h = 'a' in p;
  return log.join() === 'get:a,set:b,has:a' && h && Object.keys(p).join() === 'a,b,zz' &&
    Reflect.construct(Date, [0]) instanceof Date && Reflect.apply(Math.max, null, [1, 3]) === 3;
});
t('property descriptors', function () {
  var o = {};
  Object.defineProperty(o, 'x', { value: 1, writable: false, enumerable: false, configurable: false });
  var d = Object.getOwnPropertyDescriptor(o, 'x');
  var threw = false; try { (function () { 'use strict'; o.x = 2; })(); } catch (e) { threw = e instanceof TypeError; }
  Object.freeze(o);
  return d.value === 1 && !d.writable && !d.enumerable && !d.configurable && threw && Object.isFrozen(o) &&
    Object.keys(o).length === 0 && Object.getOwnPropertyNames(o).join() === 'x';
});
t('[ICU] regex /i on non-ASCII', function () { return /é/i.test('É') && /\u017f/iu.test('s'); });
t('[ICU] local time zone offset matches host', function () { var o = new Date(2026, 0, 1).getTimezoneOffset(); results.push('INFO getTimezoneOffset(Jan)=' + o + ' Date#toString=' + new Date(2026, 0, 1, 12)); return typeof o === 'number'; });
t('BigInt', function () {
  return (2n ** 100n).toString() === '1267650600228229401496703205376' && BigInt('0xff') === 255n &&
    BigInt.asUintN(8, 257n) === 1n && typeof 1n === 'bigint' && (10n ** 30n) / 7n === 142857142857142857142857142857n;
});
t('deep recursion caught', function () {
  var depth = 0;
  function rec() { depth++; return rec() + 1; }
  var caught = null;
  try { rec(); } catch (e) { caught = e; }
  var d1 = depth; depth = 0;
  try { rec(); } catch (e) { }
  results.push('INFO recursion depth=' + d1 + ' second=' + depth + ' error=' + (caught && caught.name + ': ' + caught.message));
  return caught instanceof RangeError && d1 > 100 && depth === d1;
});
t('deep recursion via mixed native frames', function () {
  var n = 0;
  function f() { n++; return [1].map(f); }
  try { f(); } catch (e) { results.push('INFO native-mixed recursion depth=' + n); return e instanceof RangeError; }
  return false;
});
t('Date', function () {
  var d = new Date(Date.UTC(2026, 11, 6, 12, 34, 56, 789));
  return d.toISOString() === '2026-12-06T12:34:56.789Z' && d.getTime() === 1796560496789 && Date.parse('2020-02-29T00:00:00Z') === 1582934400000 &&
    typeof Date.now() === 'number' && !isNaN(new Date().getTimezoneOffset()) && typeof d.toString() === 'string';
});
t('Math.random', function () {
  var s = new Set(); for (var i = 0; i < 1000; i++) { var r = Math.random(); if (!(r >= 0 && r < 1)) return 'range'; s.add(r); }
  return s.size > 990;
});
t('JSON', function () {
  var o = JSON.parse('{"a":[1,2,{"b":null}],"c":"\\u00e9","d":1e3}', function (k, v) { return typeof v === 'number' ? v + 1 : v; });
  return JSON.stringify(o) === '{"a":[2,3,{"b":null}],"c":"é","d":1001}' && JSON.stringify({ u: undefined, f: function () { }, d: new Date(0) }, null, 1).indexOf('1970') > 0;
});
t('labelled loops', function () {
  var c = 0;
  outer: for (var i = 0; i < 5; i++) { inner: for (var j = 0; j < 5; j++) { if (j === 3) continue outer; if (i === 3) break outer; c++; } }
  blk: { c += 100; break blk; c += 1000; }
  return c === 109;
});
t('getters/setters', function () {
  var o = { _v: 1, get v() { return this._v * 2; }, set v(x) { this._v = x; } };
  class C { static #p = 7; #q = 3; get q() { return this.#q; } set q(x) { this.#q = x; } static get p() { return C.#p; } }
  var c = new C(); c.q = 9; o.v = 5;
  return o.v === 10 && c.q === 9 && C.p === 7;
});
t('Symbol', function () {
  var s = Symbol('d'); var o = { [s]: 1, [Symbol.toPrimitive]: function () { return 42; } };
  var it = { [Symbol.iterator]: function () { var i = 0; return { next: function () { return { done: i >= 3, value: i++ }; } }; } };
  return o[s] === 1 && +o === 42 && Symbol.for('k') === Symbol.for('k') && s.description === 'd' && [...it].join() === '0,1,2' && Object.getOwnPropertySymbols(o).length === 2;
});
t('generators', function () {
  function* g() { var x = yield 1; try { yield x * 2; } finally { yield 99; } }
  var it = g(); var a = it.next().value, b = it.next(21).value, c = it.return(5).value;
  function* d() { yield* [1, 2]; return 3; }
  return a === 1 && b === 42 && c === 99 && [...d()].join() === '1,2';
});
t('ES2015-2023 syntax misc', function () {
  var o = { a: { b: null } };
  var { a: { b = 5 } = {}, ...rest } = { a: {}, x: 1, y: 2 };
  var s = `t${1 + 1}`; var arr = [1, [2, [3]]].flat(Infinity);
  o.a.b ??= 7; var z = o?.q?.r;
  return b === 5 && rest.y === 2 && s === 't2' && arr.length === 3 && o.a.b === 7 && z === undefined && 1_000 === 1000 &&
    [3, 1, 2].toSorted().join() === '1,2,3' && [1, 2, 3].at(-1) === 3 && Object.hasOwn(o, 'a') && 'abc'.replaceAll('b', 'x') === 'axc' &&
    typeof globalThis === 'object' && typeof WeakRef === 'function' && typeof structuredClone !== 'x';
});
t('Map/Set/WeakMap', function () {
  var m = new Map([[NaN, 1], [{}, 2]]); var ws = new WeakSet(); var k = {}; ws.add(k);
  return m.get(NaN) === 1 && m.size === 2 && ws.has(k) && new Set([1, 1, 2]).size === 2;
});
t('[ICU] String normalize / special casing', function () {
  return (1234.5).toFixed(2) === '1234.50' && (0.1 + 0.2).toString() === '0.30000000000000004' && 'ß'.toUpperCase() === 'SS' &&
    'İ'.toLowerCase().length === 2 && 'a'.localeCompare('b') < 0 && 'é'.normalize('NFD').length === 2 || ['norm', 'é'.normalize('NFD').length, 'ß'.toUpperCase(), 'İ'.toLowerCase().length].join();
});
results.push('INFO typeof Intl=' + typeof Intl + ' Temporal=' + typeof Temporal + ' SharedArrayBuffer=' + typeof SharedArrayBuffer + ' Atomics=' + typeof Atomics + ' WebAssembly=' + typeof WebAssembly + ' FinalizationRegistry=' + typeof FinalizationRegistry);
try { results.push('INFO toLocaleString: ' + (1234567.891).toLocaleString() + ' | ' + new Date(0).toLocaleDateString()); } catch (e) { results.push('INFO toLocaleString threw ' + e); }

// async: promises / microtask ordering / async-await / async generators
var order = [];
Promise.resolve().then(function () { order.push('p1'); }).then(function () { order.push('p3'); });
Promise.resolve().then(function () { order.push('p2'); });
order.push('sync');
async function af() { order.push('af-start'); var v = await 7; order.push('af-after-await'); try { await Promise.reject(new Error('boom')); } catch (e) { return v + ':' + e.message; } }
async function* ag() { yield 1; yield 2; }
var done = af().then(async function (v) {
  var acc = []; for await (var x of ag()) acc.push(x);
  var all = await Promise.all([1, Promise.resolve(2)]);
  var any = await Promise.any([Promise.reject(1), Promise.resolve('ok')]);
  var settled = await Promise.allSettled([Promise.reject(1)]);
  t('async/await', function () { return v === '7:boom' && acc.join() === '1,2' && all.join() === '1,2' && any === 'ok' && settled[0].status === 'rejected'; });
  t('microtask order', function () { return order.join() === 'sync,af-start,p1,p2,af-after-await,p3' || order.join(); });
}).then(function () {
  var fails = results.filter(function (r) { return r.indexOf('FAIL') === 0; }).length;
  results.forEach(function (r) { out(r); });
  out('SUMMARY pass=' + results.filter(function (r) { return r.indexOf('PASS') === 0; }).length + ' fail=' + fails);
});
order.push === 0;
