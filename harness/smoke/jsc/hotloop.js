function hot(n) { var s = 0; for (var i = 0; i < n; i++) { s = (s + (i * 7) % 13) | 0; } return s; }
var t = Date.now(); var r = 0; for (var k = 0; k < 20; k++) r += hot(5000000); print("result " + r + " ms " + (Date.now() - t));
