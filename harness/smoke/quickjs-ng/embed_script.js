// Evaluated from disk by embed_test.c (classic script, global scope).
var log = [];
host_log("script start, host_add(40,2) = " + host_add(40, 2));
Promise.resolve(1).then(v => { log.push("then1:" + v); return v + 1; })
                  .then(v => { log.push("then2:" + v); host_log("microtask ran: " + log.join(",")); });
(async () => { await null; log.push("await"); })();
log.push("sync");
function fib(n) { return n < 2 ? n : fib(n - 1) + fib(n - 2); }
"script result fib(20)=" + fib(20);
