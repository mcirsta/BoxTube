// Probes Unicode-dependent RegExp/String features (results differ between no-ICU and ICU builds).
var out = (typeof print === 'function') ? print : console.log;
var tests = [
  ['\\p{Lu}', 'u', 'A'], ['\\p{L}', 'u', 'é'], ['\\p{Script=Greek}', 'u', 'α'], ['\\p{Emoji}', 'u', '😀'],
  ['\\P{ASCII}', 'u', 'é'], ['\\p{General_Category=Decimal_Number}', 'u', '5'],
  ['[\\p{L}--\\p{Lu}]', 'v', 'a'], ['[[a-z]&&[^b]]', 'v', 'c'], ['\\p{RGI_Emoji}', 'v', '😀'],
  ['é', 'i', 'É'], ['\\u017f', 'iu', 's'], ['\\w', 'iu', 'ſ'], ['[а-я]', 'i', 'Ж'], ['(?i:a)b', '', 'Ab'], ['(?<год>\\d+)', 'u', '2026']
];
tests.forEach(function (t) {
  try { out('/' + t[0] + '/' + t[1] + '.test(' + JSON.stringify(t[2]) + ') -> ' + new RegExp(t[0], t[1]).test(t[2])); }
  catch (e) { out('/' + t[0] + '/' + t[1] + ' -> THREW ' + e.name + ': ' + e.message); }
});
var s = {
  normalize: function () { return 'é'.normalize('NFD').length; },
  toUpperCase_sharp_s: function () { return 'ß'.toUpperCase(); },
  toLowerCase_dotted_I: function () { return 'İ'.toLowerCase().length; },
  toUpperCase_greek: function () { return 'άσος'.toUpperCase(); },
  localeCompare: function () { return ['z', 'ä', 'a'].sort(function (a, b) { return a.localeCompare(b); }).join(''); },
  toLocaleString: function () { return (1234567.891).toLocaleString(); },
  tzOffsetJanJul: function () { return new Date(2026, 0, 1).getTimezoneOffset() + ',' + new Date(2026, 6, 1).getTimezoneOffset(); },
  intl: function () { return typeof Intl + ',' + typeof Temporal; },
};
for (var k in s) { try { out(k + ': ' + s[k]()); } catch (e) { out(k + ': THREW ' + e); } }
