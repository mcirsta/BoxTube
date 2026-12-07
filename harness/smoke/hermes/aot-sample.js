function fib(n){ return n < 2 ? n : fib(n-1) + fib(n-2); }
var t=Date.now(); var r=fib(32); print('fib(32)=', r, 'ms', Date.now()-t);
try { print('eval in AOT:', (0,eval)('1+2')); } catch(e) { print('eval throws', e.name, e.message); }
try { print('new Function in AOT:', new Function('return 5')()); } catch(e) { print('Function throws', e.name, e.message); }
