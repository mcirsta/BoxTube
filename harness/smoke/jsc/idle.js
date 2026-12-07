// keeps the shell alive ~4s so an external tool can sample its memory
var t = Date.now(); while (Date.now() - t < 4000) { if (typeof sleepSeconds === "function") sleepSeconds(0.2); }
