// Tracing only: which functions and objects does the program stringify?
(function (g) {
  var orig = Function.prototype.toString, busy = false, vmFns = 0;
  Function.prototype.toString = function () {
    var r = orig.call(this);
    if (!busy) { busy = true; try { if (/\[native code\]/.test(r)) __touch("FTS " + r); else vmFns++; } catch (e) {} busy = false; }
    return r;
  };
  var o = Object.prototype.toString;
  Object.prototype.toString = function () { var r = o.call(this); if (!busy) { busy = true; try { __touch("OTS " + r + (r === "[object Object]" ? " keys=" + Object.keys(this).slice(0, 8) + " ctor=" + (this.constructor && this.constructor.name) : "")); } catch (e) {} busy = false; } return r; };
})(globalThis);
