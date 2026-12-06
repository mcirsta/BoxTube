function f(){ var loc = 5; try { print('read:', eval('loc+1')); } catch(e){ print('read throws', e.name, e.message); }
  try { eval('loc = 99'); print('after write loc =', loc, 'global loc =', typeof globalThis.loc, globalThis.loc); } catch(e){ print('write throws', e.name, e.message); } }
f();
let topLet = 1; var topVar = 2;
try { print('top-level direct eval let:', eval('topLet')); } catch(e){ print('top-level let via direct eval throws', e.name, e.message); }
try { print('top-level indirect eval var:', (0,eval)('topVar')); } catch(e){ print('throws', e.name); }
try { print('top-level indirect eval let:', (0,eval)('topLet')); } catch(e){ print('top-level let via indirect eval throws', e.name, e.message); }
