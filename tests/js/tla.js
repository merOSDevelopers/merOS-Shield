// Ust duzey await + blob:/data: modulleri: js_runner --dom tests/js/tla.js
var fails = [], n = 0, result = 'BITMEDI';
function ok(name, c) { n++; if (!c) fails.push(name); }
function eq(name, a, b) { n++; if (a !== b) fails.push(name + ' (' + a + ' !== ' + b + ')'); }
function mod(src) { return URL.createObjectURL(new Blob([src], { type: 'text/javascript' })); }
var dep = mod("export const once = 'o'; export const sonra = await new Promise(function (r) { setTimeout(function () { r(41 + 1); }, 30); });\nexport function f() { return 'f'; }\nexport let sayac = 0; for await (const x of [1, 2, 3]) sayac += x;");
var bozuk = mod("await Promise.resolve(); throw new Error('modul hatasi');");
(async function () {
  var t0 = Date.now();
  var m = await import(dep);
  eq('tla deger', m.sonra, 42); eq('tla once', m.once, 'o'); eq('tla fn', m.f(), 'f'); eq('for await ust', m.sayac, 6);
  var m2 = await import(dep); ok('ayni ad alani', m2 === m);
  var d = await import('data:text/javascript,export default 7;'); eq('data modul', d.default, 7);
  var hata = null; try { await import(bozuk); } catch (e) { hata = e; }
  ok('modul hatasi reddeder', hata && /modul hatasi/.test(hata.message));
  eq('await tanimlayici (betik)', (function () { var await = 3; return await; })(), 3);
})().catch(function (e) { fails.push('istisna: ' + e); }).then(function () {
  result = fails.length ? 'HATALAR (' + fails.length + '/' + n + '): ' + fails.join('; ') : 'TUM ' + n + ' TEST GECTI';
});
