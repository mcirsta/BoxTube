// evaluated from disk by embed.exe basic
var fromFile = { loaded: true, sum: hostAdd(1, 2) };
var order = ['sync'];
Promise.resolve().then(function () { order.push('micro1'); return 1; }).then(function () { order.push('micro2'); print('microtasks ran, order=' + order.join(',')); });
(async function () { await null; order.push('async'); })();
print('file evaluated: fromFile.sum=' + fromFile.sum + ' order so far=' + order.join(','));
