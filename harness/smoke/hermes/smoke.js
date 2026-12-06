// Hermes smoke test. Each case prints "PASS|FAIL|INFO name :: actual output".
// Syntax that may be rejected by the compiler is kept in strings and compiled
// through indirect eval so that one failure cannot take down the whole file.
var log = (typeof print === 'function') ? print : console.log;
var geval = eval; // indirect eval
var results = [];
function show(v) {
  try { return typeof v === 'string' ? v : JSON.stringify(v, function (k, x) { return typeof x === 'bigint' ? x.toString() + 'n' : x; }); }
  catch (e) { return String(v); }
}
function t(name, fn, expect) {
  var out, ok;
  try {
    out = fn();
    ok = (expect === undefined) ? true : (show(out) === show(expect));
  } catch (e) {
    out = 'THROWS ' + (e && e.name) + ': ' + (e && e.message);
    ok = false;
  }
  var line = (ok ? 'PASS ' : 'FAIL ') + name + ' :: ' + show(out) + (ok || expect === undefined ? '' : '   (expected ' + show(expect) + ')');
  results.push(line); log(line);
}
function info(name, fn) {
  var out;
  try { out = fn(); } catch (e) { out = 'THROWS ' + (e && e.name) + ': ' + (e && e.message); }
  log('INFO ' + name + ' :: ' + show(out));
}

// ---------- eval ----------
var gvar = 41;
t('eval.indirect global expr', function () { return geval('gvar + 1'); }, 42);
t('eval.indirect defines global var', function () { geval('var gdef = 7'); return gdef; }, 7);
t('eval.indirect defines global function', function () { geval('function gfn(a){return a*2}'); return gfn(21); }, 42);
t('eval.direct global expr (inside function)', function () { return eval('gvar + 1'); }, 42);
t('eval.direct reads local variable', function () { var loc = 5; return eval('loc + 1'); }, 6);
t('eval.direct reads function parameter', function () { return (function (p) { return eval('p * 2'); })(21); }, 42);
t('eval.direct writes local variable', function () { var loc = 1; eval('loc = 99'); return loc; }, 99);
t('eval.direct declares var in function scope', function () { eval('var ev = 3'); return typeof ev === 'undefined' ? 'not visible' : ev; }, 3);
t('eval.direct sees `this`', function () { return (function () { return eval('this.k'); }).call({ k: 'thisok' }); }, 'thisok');
t('eval.direct sees `arguments`', function () { return (function () { return eval('arguments[0]'); })(11); }, 11);
t('eval.direct closure created in eval captures local', function () { var loc = 8; var f = eval('(function(){return loc})'); return f(); }, 8);
t('eval.direct strict reads local', function () { 'use strict'; var loc = 5; return eval('loc + 1'); }, 6);
t('eval.nested eval', function () { return geval('eval("1+" + "1")'); }, 2);
t('eval.syntax error is catchable SyntaxError', function () { try { geval('var = ;'); return 'no throw'; } catch (e) { return e.name; } }, 'SyntaxError');
t('eval.returns completion value of statements', function () { return geval('var q = 1; if (q) { 10 } else { 20 }'); }, 10);
t('eval.large generated source (20000 statements)', function () { var s = 'var acc=0;'; for (var i = 0; i < 20000; i++) s += 'acc+=' + i + ';'; s += 'acc'; return geval(s); }, 199990000);

// ---------- Function constructor ----------
t('Function.new basic', function () { return new Function('a', 'b', 'return a + b')(40, 2); }, 42);
t('Function.call without new', function () { return Function('return 7')(); }, 7);
t('Function.sees globals', function () { return new Function('return gvar')(); }, 41);
t('Function.does not see locals (spec)', function () { var hidden = 1; try { return new Function('return typeof hidden')(); } catch (e) { return e.name; } }, 'undefined');
t('Function.return this is global', function () { return new Function('return this')() === globalThis; }, true);
t('Function.default/rest params', function () { return new Function('a = 2', '...r', 'return a + r.length')(undefined, 1, 2); }, 4);
t('Function.GeneratorFunction ctor', function () { var GF = Object.getPrototypeOf(function* () { }).constructor; var g = new GF('yield 1; yield 2'); return Array.from(g()); }, [1, 2]);
t('Function.AsyncFunction ctor', function () { var AF = Object.getPrototypeOf(async function () { }).constructor; return typeof new AF('return 1'); }, 'function');

// ---------- Function.prototype.toString ----------
function namedFn(alpha, beta) { return alpha + beta; }
info('toString.declaration', function () { return namedFn.toString(); });
info('toString.arrow', function () { return ((x) => x * 2).toString(); });
info('toString.method', function () { return ({ m(a) { return a; } }).m.toString(); });
info('toString.class', function () { return geval('(class Foo { constructor(a){this.a=a} bar(){return 1} })').toString(); });
info('toString.native', function () { return Math.max.toString(); });
info('toString.bound', function () { return namedFn.bind(null).toString(); });
info('toString.new Function', function () { return new Function('a', 'b', 'return a+b').toString(); });
info('toString.eval-created', function () { return geval('(function evalMade(x){return x+1})').toString(); });
info('toString.async', function () { return (async function af() { }).toString(); });
info('toString.generator', function () { return (function* gf() { }).toString(); });
t('toString.returns real source', function () { return namedFn.toString(); }, 'function namedFn(alpha, beta) { return alpha + beta; }');
t("toString.'show source' directive returns real source", function () {
  function shown(a, b) { 'show source'; return a + b; }
  return shown.toString();
}, "function shown(a, b) { 'show source'; return a + b; }");
t("toString.'show source' inside new Function", function () { return new Function('a', "'show source'; return a").toString().indexOf('return a') >= 0; }, true);
t("toString.'show source' at top of eval'd program applies to inner functions", function () { return geval("'show source'; (function inner(z){return z})").toString(); }, 'function inner(z){return z}');
t('toString.length of fn preserved', function () { return namedFn.length; }, 2);
t('toString.name preserved', function () { return namedFn.name; }, 'namedFn');
t('toString.native-code sniff regex (typical anti-tamper check)', function () { return /\{\s*\[native code\]\s*\}/.test(Function.prototype.toString.call(Array.prototype.push)); }, true);

// ---------- with ----------
t('with.statement via eval', function () { return geval('var wo = {wx: 5}; var wr; with (wo) { wr = wx + 1 } wr'); }, 6);
t('with.statement via new Function', function () { return new Function('o', 'with (o) { return y }')({ y: 9 }); }, 9);
t('with.Symbol.unscopables exists', function () { return typeof Symbol.unscopables; }, 'symbol');

// ---------- Promise / microtasks ----------
var order = [];
Promise.resolve().then(function () { order.push('micro1'); }).then(function () { order.push('micro2'); });
order.push('sync');
t('promise.exists with full statics', function () { return ['all', 'allSettled', 'any', 'race', 'resolve', 'reject'].filter(function (k) { return typeof Promise[k] !== 'function'; }); }, []);
t('promise.queueMicrotask exists', function () { return typeof queueMicrotask; }, 'function');
t('promise.setTimeout exists (host-provided normally)', function () { return typeof setTimeout; }, 'function');

// ---------- RegExp ----------
t('regex.lookbehind positive', function () { return 'price $42'.match(/(?<=\$)\d+/)[0]; }, '42');
t('regex.lookbehind negative', function () { return 'a1 b2'.match(/(?<!a)\d/)[0]; }, '2');
t('regex.named groups', function () { var m = /(?<y>\d{4})-(?<m>\d{2})/.exec('2026-12'); return [m.groups.y, m.groups.m]; }, ['2026', '12']);
t('regex.named backreference + replace $<name>', function () { return 'aa-bb'.replace(/(?<c>\w)\k<c>/g, '[$<c>]'); }, '[a]-[b]');
t('regex.sticky/unicode/dotAll flags', function () { return [/a.b/s.test('a\nb'), /\u{1F600}/u.test('\u{1F600}'), /b/y.test('ab')]; }, [true, true, false]);
t('regex.unicode property escapes', function () { return geval('/\\p{Lu}/u.test("A")'); }, true);
t('regex.matchAll', function () { return Array.from('a1b2'.matchAll(/\d/g)).map(function (m) { return m[0]; }); }, ['1', '2']);
t('regex.hasIndices (d flag)', function () { return geval('/b/d.exec("abc").indices[0]'); }, [1, 2]);
t('regex.v flag (unicodeSets)', function () { return geval('/[\\p{L}--[a-z]]/v.test("A")'); }, true);
t('regex.catastrophic-ish backtracking completes', function () { return /^(a+)+$/.test('aaaaaaaaaaaaaaaaaaaab'); }, false);

// ---------- Typed arrays ----------
t('typed.ArrayBuffer/Uint8Array/DataView', function () {
  var b = new ArrayBuffer(16), u8 = new Uint8Array(b), dv = new DataView(b);
  dv.setUint32(0, 0xdeadbeef, false); dv.setFloat64(8, Math.PI, true);
  return [u8[0], u8[3], dv.getUint32(0, true) >>> 0, dv.getFloat64(8, true) === Math.PI];
}, [0xde, 0xef, 0xefbeadde, true]);
t('typed.all kinds', function () { return [Int8Array, Uint8Array, Uint8ClampedArray, Int16Array, Uint16Array, Int32Array, Uint32Array, Float32Array, Float64Array, BigInt64Array, BigUint64Array].map(function (C) { return new C(2).BYTES_PER_ELEMENT; }); }, [1, 1, 1, 2, 2, 4, 4, 4, 8, 8, 8]);
t('typed.set/subarray/slice/from', function () { var a = Uint16Array.from([1, 2, 3, 4]); a.set([9, 9], 2); return [Array.from(a.subarray(1, 3)), Array.from(a.slice(-1))]; }, [[2, 9], [9]]);
t('typed.ArrayBuffer.slice / resizable / transfer', function () { var b = new ArrayBuffer(8); return [b.slice(2).byteLength, typeof b.resize, typeof b.transfer]; }, [6, 'function', 'function']);
t('typed.TextEncoder/TextDecoder present', function () { return [typeof TextEncoder, typeof TextDecoder]; }, ['function', 'function']);
t('typed.SharedArrayBuffer/Atomics present', function () { return [typeof SharedArrayBuffer, typeof Atomics]; }, ['function', 'object']);

// ---------- Proxy / Reflect ----------
t('proxy.get/set/has/deleteProperty/ownKeys traps', function () {
  var seen = [];
  var p = new Proxy({ a: 1 }, {
    get: function (o, k, r) { seen.push('get:' + String(k)); return Reflect.get(o, k, r); },
    set: function (o, k, v, r) { seen.push('set:' + String(k)); return Reflect.set(o, k, v, r); },
    has: function (o, k) { seen.push('has:' + String(k)); return k in o; },
    deleteProperty: function (o, k) { seen.push('del:' + String(k)); return delete o[k]; },
    ownKeys: function (o) { seen.push('keys'); return Reflect.ownKeys(o); }
  });
  p.a; p.b = 2; 'a' in p; delete p.a; Object.keys(p);
  return seen.filter(function (s) { return s.indexOf('get:') !== 0 || s === 'get:a'; }).slice(0, 5);
}, ['get:a', 'set:b', 'has:a', 'del:a', 'keys']);
t('proxy.apply/construct traps', function () {
  var p = new Proxy(function () { return 1; }, { apply: function () { return 'applied'; }, construct: function () { return { c: 'constructed' }; } });
  return [p(), new p().c];
}, ['applied', 'constructed']);
t('proxy.revocable', function () { var r = Proxy.revocable({}, {}); r.revoke(); try { r.proxy.x; return 'no throw'; } catch (e) { return e.name; } }, 'TypeError');
t('reflect.all 13 methods', function () { return ['apply', 'construct', 'defineProperty', 'deleteProperty', 'get', 'getOwnPropertyDescriptor', 'getPrototypeOf', 'has', 'isExtensible', 'ownKeys', 'preventExtensions', 'set', 'setPrototypeOf'].filter(function (k) { return typeof Reflect[k] !== 'function'; }); }, []);

// ---------- Property descriptors ----------
t('descriptors.defineProperty/getOwnPropertyDescriptor', function () {
  var o = {}; Object.defineProperty(o, 'x', { value: 1, writable: false, enumerable: false, configurable: false });
  o.x = 2; return [o.x, Object.keys(o).length, Object.getOwnPropertyDescriptor(o, 'x')];
}, [1, 0, { value: 1, writable: false, enumerable: false, configurable: false }]);
t('descriptors.freeze/seal/preventExtensions', function () { var o = Object.freeze({ a: 1 }); o.a = 2; o.b = 3; return [o.a, 'b' in o, Object.isFrozen(o), Object.isSealed(Object.seal({}))]; }, [1, false, true, true]);
t('descriptors.getOwnPropertyDescriptors/entries/fromEntries', function () { return [Object.keys(Object.getOwnPropertyDescriptors({ a: 1, get b() { return 2; } })), Object.fromEntries(Object.entries({ k: 1 }))]; }, [['a', 'b'], { k: 1 }]);
t('descriptors.strict-mode write to readonly throws', function () { 'use strict'; var o = Object.freeze({ a: 1 }); try { o.a = 2; return 'no throw'; } catch (e) { return e.name; } }, 'TypeError');

// ---------- BigInt ----------
t('bigint.arithmetic', function () { return geval('(2n ** 64n + 1n).toString()'); }, '18446744073709551617');
t('bigint.typeof/mixed compare/asUintN', function () { return geval('[typeof 1n, 2n > 1, BigInt.asUintN(8, 257n).toString(), BigInt("0x10").toString(), (-7n / 2n).toString()]'); }, ['bigint', true, '1', '16', '-3']);
t('bigint.mixing throws TypeError', function () { try { geval('1n + 1'); return 'no throw'; } catch (e) { return e.name; } }, 'TypeError');

// ---------- Deep recursion ----------
t('recursion.RangeError is catchable and VM survives', function () {
  var depth = 0; function rec() { depth++; rec(); }
  var name; try { rec(); } catch (e) { name = e.name; }
  var again = 0; function rec2() { again++; rec2(); } try { rec2(); } catch (e) { }
  return [name, depth > 1000, again > 1000];
}, ['RangeError', true, true]);
info('recursion.max depth reached (plain function)', function () { var d = 0; function r() { d++; r(); } try { r(); } catch (e) { } return d; });
t('recursion.try/finally unwinding through 5000 frames', function () {
  var fin = 0; function r(n) { try { if (n === 0) throw new Error('bottom'); r(n - 1); } finally { fin++; } }
  try { r(5000); } catch (e) { return [e.message, fin]; }
}, ['bottom', 5001]);
t('recursion.deeply nested JSON/array parse', function () { var s = ''; for (var i = 0; i < 2000; i++) s += '['; for (i = 0; i < 2000; i++) s += ']'; try { JSON.parse(s); return 'ok'; } catch (e) { return e.name; } }, 'ok');

// ---------- Date / Math / JSON ----------
t('date.UTC/ISO roundtrip', function () { var d = new Date(Date.UTC(2026, 11, 6, 12, 34, 56, 789)); return [d.toISOString(), d.getTime(), Date.parse('2026-12-06T12:34:56.789Z')]; }, ['2026-12-06T12:34:56.789Z', 1796560496789, 1796560496789]);
t('date.now is sane and monotonic-ish', function () { var a = Date.now(), b = Date.now(); return a > 1.7e12 && b >= a; }, true);
info('date.local toString / timezone offset', function () { var d = new Date(); return [d.toString(), d.getTimezoneOffset()]; });
info('date.toLocaleString (no Intl)', function () { return [new Date(0).toLocaleString(), (1234567.891).toLocaleString(), typeof Intl]; });
t('date.performance.now present', function () { return typeof performance === 'object' && typeof performance.now === 'function'; }, true);
t('math.random in [0,1) and varies', function () { var s = {}; for (var i = 0; i < 100; i++) { var r = Math.random(); if (!(r >= 0 && r < 1)) return 'out of range ' + r; s[r] = 1; } return Object.keys(s).length > 90; }, true);
t('math.functions', function () { return [Math.imul(0xffffffff, 5), Math.clz32(1), Math.fround(5.5), Math.trunc(-4.7), Math.sign(-3), Math.hypot(3, 4), Math.cbrt(27), Math.log2(8)]; }, [-5, 31, 5.5, -4, -1, 5, 3, 3]);
t('json.parse/stringify with reviver/replacer/indent', function () {
  return [JSON.stringify({ a: [1, { b: 2 }], c: 'x', u: undefined }, null, 1).replace(/\s+/g, ''), JSON.parse('{"a":1,"b":[true,null]}', function (k, v) { return typeof v === 'number' ? v + 1 : v; }), JSON.stringify(' \ud800')];
}, ['{"a":[1,{"b":2}],"c":"x"}', { a: 2, b: [true, null] }, '" \\ud800"']);
t('json.parse error is SyntaxError', function () { try { JSON.parse('{bad'); } catch (e) { return e.name; } }, 'SyntaxError');

// ---------- Control flow / syntax ----------
t('labels.break/continue', function () { var out = []; outer: for (var i = 0; i < 3; i++) { for (var j = 0; j < 3; j++) { if (j === 1) continue outer; if (i === 2) break outer; out.push(i + '' + j); } } return out; }, ['00', '10']);
t('labels.block label break', function () { var x = 0; blk: { x = 1; break blk; x = 2; } return x; }, 1);
t('accessors.object literal get/set', function () { var o = { _v: 1, get v() { return this._v * 2; }, set v(x) { this._v = x; } }; o.v = 5; return o.v; }, 10);
t('accessors.defineProperty + __defineGetter__/__lookupGetter__', function () { var o = {}; Object.defineProperty(o, 'g', { get: function () { return 3; } }); o.__defineGetter__('h', function () { return 4; }); return [o.g, o.h, typeof o.__lookupGetter__('h')]; }, [3, 4, 'function']);
t('accessors.__proto__ get/set', function () { var o = {}; o.__proto__ = { inherited: 1 }; return [o.inherited, Object.getPrototypeOf(o).inherited]; }, [1, 1]);
t('symbol.basics/registry/description', function () { var s = Symbol('d'); var o = {}; o[s] = 1; return [typeof s, s.description, Symbol.for('k') === Symbol.for('k'), Object.getOwnPropertySymbols(o).length, s.toString()]; }, ['symbol', 'd', true, 1, 'Symbol(d)']);
t('symbol.well-knowns', function () { return ['iterator', 'asyncIterator', 'hasInstance', 'toPrimitive', 'toStringTag', 'species', 'match', 'matchAll', 'replace', 'search', 'split', 'isConcatSpreadable', 'unscopables'].filter(function (k) { return typeof Symbol[k] !== 'symbol'; }); }, []);
t('symbol.toPrimitive/toStringTag/iterator honoured', function () { var o = { [Symbol.toPrimitive]: function () { return 42; }, [Symbol.toStringTag]: 'Tagged', [Symbol.iterator]: function* () { yield 1; yield 2; } }; return [+o, Object.prototype.toString.call(o), Array.from(o)]; }, [42, '[object Tagged]', [1, 2]]);
t('generators.yield/return/throw/delegation', function () {
  function* inner() { var x = yield 1; try { yield x * 2; } finally { yield 'cleanup'; } }
  function* outer() { yield* inner(); return 'done'; }
  var g = outer(); return [g.next().value, g.next(21).value, g.return('early').value, g.next().value, g.next().done];
}, [1, 42, 'cleanup', 'done', true]);
t('generators.spread/destructuring from generator', function () { function* r(n) { for (var i = 0; i < n; i++) yield i; } var [a, , ...rest] = r(5); return [a, rest, Math.max(...r(4))]; }, [0, [2, 3, 4], 3]);
t('async generators / for await (needs -Xasync-generators?)', function () { return typeof geval('(async function*(){ yield 1 })'); }, 'function');
t('classes.inheritance/static/super/getters', function () {
  class A { constructor(x) { this.x = x; } get dbl() { return this.x * 2; } static make(x) { return new this(x); } who() { return 'A'; } }
  class B extends A { who() { return 'B>' + super.who(); } }
  var b = B.make(4); return [b.dbl, b.who(), b instanceof A, typeof A];
}, [8, 'B>A', true, 'function']);
t('classes.private fields/methods/static/#x in', function () {
  return geval('(function(){ class C { #p = 1; static #s = 10; #m() { return this.#p + 1; } get v() { return this.#m() + C.#s; } static has(o) { return #p in o; } } return [new C().v, C.has(new C()), C.has({})]; })()');
}, [12, true, false]);
t('classes.public fields/static blocks', function () { return geval('(function(){ class D { a = 1; static b = 2; static { D.c = D.b + 1; } } return [new D().a, D.b, D.c]; })()'); }, [1, 2, 3]);
t('classes.extends builtins (Array/Error)', function () { class MyErr extends Error { constructor(m) { super(m); this.name = 'MyErr'; } } class MyArr extends Array { } var e = new MyErr('m'); var a = new MyArr(); a.push(1); return [e instanceof Error, e.name, typeof e.stack, a.length, a instanceof MyArr]; }, [true, 'MyErr', 'string', 1, true]);
t('scope.let TDZ throws ReferenceError', function () { try { return geval("(function(){ try { tdz; let tdz = 1; return 'no throw (undefined)'; } catch (e) { return e.name; } })()"); } catch (e) { return 'compile-time ' + e.name + ': ' + e.message; } }, 'ReferenceError');
t('scope.TDZ via closure', function () { function f() { var get = function () { return v; }; var r; try { r = get(); } catch (e) { r = e.name; } let v = 1; return r; } return f(); }, 'ReferenceError');
t('scope.const assignment throws TypeError', function () { try { geval('(function(){ const c = 1; c = 2; })()'); return 'no throw'; } catch (e) { return e.name; } }, 'TypeError');
t('scope.per-iteration let binding in for loop', function () { var fs = []; for (let i = 0; i < 3; i++) fs.push(function () { return i; }); return fs.map(function (f) { return f(); }); }, [0, 1, 2]);
t('scope.block shadowing', function () { let a = 1; { let a = 2; } return a; }, 1);
t('scope.typeof undeclared / block function', function () { { function blockFn() { return 1; } } return [typeof undeclaredXyz, typeof blockFn]; }, ['undefined', 'function']);
t('syntax.destructuring/spread/defaults/template/optional chaining/nullish', function () { var { a, b: { c = 5 } = {}, ...r } = { a: 1, d: 4 }; var o = null; return [a, c, r, `t${a + 1}`, o?.x?.y, o ?? 'dflt', [...'ab']]; }, [1, 5, { d: 4 }, 't2', undefined, 'dflt', ['a', 'b']]);
t('syntax.logical assignment/numeric separators/exponent', function () { return geval('(function(){ var a = null; a ??= 1_000; a ||= 5; a &&= a ** 2; return a; })()'); }, 1000000);
t('syntax.tagged templates raw', function () { function tag(s) { return s.raw[0]; } return tag`a\nb`; }, 'a\\nb');
t('syntax.arguments object aliasing (sloppy)', function () { return (function (a) { arguments[0] = 9; return a; })(1); }, 9);
t('syntax.getter on arguments.callee (sloppy)', function () { return (function () { return typeof arguments.callee; })(); }, 'function');
info('syntax.function.caller (sloppy; V8 gives function)', function () { function f() { try { return typeof f.caller; } catch (e) { return e.name; } } return f(); });
t('lib.Map/Set/WeakMap/WeakSet/WeakRef/FinalizationRegistry', function () { return [typeof Map, typeof Set, typeof WeakMap, typeof WeakSet, typeof WeakRef, typeof FinalizationRegistry]; }, ['function', 'function', 'function', 'function', 'function', 'function']);
t('lib.String misc (padStart/replaceAll/at/normalize/codePointAt/localeCompare)', function () { return ['5'.padStart(3, '0'), 'a-a'.replaceAll('a', 'b'), 'xyz'.at(-1), 'Å'.normalize('NFC').length, '\u{1F600}'.codePointAt(0), 'a'.localeCompare('b') < 0]; }, ['005', 'b-b', 'z', 1, 128512, true]);
t('lib.Array misc (flat/flatMap/includes/findLast/toSorted/at/copyWithin)', function () { return [[1, [2, [3]]].flat(Infinity), [1, 2].flatMap(function (x) { return [x, x]; }), [NaN].includes(NaN), [1, 2, 3].findLast(function (x) { return x < 3; }), [3, 1, 2].toSorted(), [1, 2, 3].at(-1)]; }, [[1, 2, 3], [1, 1, 2, 2], true, 2, [1, 2, 3], 3]);
t('lib.globalThis/structuredClone/atob/btoa/escape/unescape/URL', function () { return [typeof globalThis, typeof structuredClone, typeof atob, typeof btoa, typeof escape, typeof unescape, typeof encodeURIComponent, typeof URL]; }, ['object', 'function', 'function', 'function', 'function', 'function', 'function', 'function']);
t('lib.Error.stack / captureStackTrace / cause', function () { var e = new Error('m', { cause: 1 }); return [typeof e.stack, typeof Error.captureStackTrace, e.cause]; }, ['string', 'function', 1]);
t('lib.Array.sort stability + large', function () { var a = []; for (var i = 0; i < 2000; i++) a.push({ k: i % 7, i: i }); a.sort(function (x, y) { return x.k - y.k; }); for (i = 1; i < a.length; i++) if (a[i - 1].k === a[i].k && a[i - 1].i > a[i].i) return 'unstable'; return 'stable'; }, 'stable');
t('lib.String.fromCharCode.apply with 60000 args', function () { var a = new Array(60000).fill(65); return String.fromCharCode.apply(null, a).length; }, 60000);

// ---------- async / microtask ordering (checked after drain) ----------
var asyncOut = [];
(async function () {
  asyncOut.push('a1');
  var v = await new Promise(function (res) { res(5); });
  asyncOut.push('a2:' + v);
  try { await Promise.reject(new Error('rej')); } catch (e) { asyncOut.push('caught:' + e.message); }
  var all = await Promise.all([1, Promise.resolve(2)]);
  asyncOut.push('all:' + all.join(','));
  for await (var x of [Promise.resolve('fa')]) asyncOut.push(x);
})();
asyncOut.push('sync-after-call');
if (typeof queueMicrotask === 'function') queueMicrotask(function () { order.push('qm'); });

function finish() {
  t('promise.microtask order', function () { return order; }, ['sync', 'micro1', 'qm', 'micro2']);
  t('async.await sequence', function () { return asyncOut; }, ['a1', 'sync-after-call', 'a2:5', 'caught:rej', 'all:1,2', 'fa']);
  var pass = results.filter(function (l) { return l.indexOf('PASS') === 0; }).length;
  log('SUMMARY ' + pass + ' pass, ' + (results.length - pass) + ' fail, of ' + results.length);
}
// Run the final checks after the microtask queue has drained. In the hermes
// shell setTimeout exists; in a bare JSI host call __finish() after drainMicrotasks().
globalThis.__finish = finish;
if (typeof setTimeout === 'function') setTimeout(finish, 0);
