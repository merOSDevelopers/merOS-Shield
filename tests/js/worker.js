// Web Worker testleri: js_runner --dom tests/js/worker.js (sanal zamanla sonuna kadar calisir)
var fails = [], n = 0, done = 0, want = 0, result = 'BITMEDI';
function ok(name, c) { n++; if (!c) fails.push(name); }
function eq(name, a, b) { n++; if (a !== b) fails.push(name + ' (' + a + ' !== ' + b + ')'); }
function blobUrl(src) { return URL.createObjectURL(new Blob([src], { type: 'text/javascript' })); }
function step() { if (++done === want) result = fails.length ? 'HATALAR (' + fails.length + '/' + n + '): ' + fails.join('; ') : 'TUM ' + n + ' TEST GECTI'; }

// 1) temel ping-pong, kapsam yalitimi, ozellik algilama
want++;
var w1 = new Worker(blobUrl(
  "var gizli = 42;\n" +
  "onmessage = function (e) { postMessage({ geri: e.data.x * 2, tw: typeof window, td: typeof document, sw: self instanceof WorkerGlobalScope," +
  " st: self === this || this === undefined, gt: globalThis === self, loc: typeof location.href, math: typeof Math.max, fetch: typeof fetch }); };"));
w1.onmessage = function (e) {
  var d = e.data;
  eq('pingpong', d.geri, 14); eq('window yok', d.tw, 'undefined'); eq('document yok', d.td, 'undefined');
  ok('WorkerGlobalScope', d.sw); ok('globalThis', d.gt); eq('location', d.loc, 'string'); eq('Math', d.math, 'function'); eq('fetch', d.fetch, 'function');
  eq('sizinti yok', typeof gizli, 'undefined');
  eq('window.onmessage bos', window.onmessage, null);
  w1.terminate(); step();
};
w1.postMessage({ x: 7 });   // betik yuklenmeden gonderilen mesaj kuyrukta beklemeli

// 2) addEventListener + yapilandirilmis kopya (Map, Date, dongu, TypedArray)
want++;
var w2 = new Worker(blobUrl("self.addEventListener('message', function (e) { var d = e.data; d.ek = d.m.get('a') + d.t.getFullYear() + d.u[2]; d.ayni = d.kendi === d; self.postMessage(d); });"));
var veri = { m: new Map([['a', 1]]), t: new Date(2020, 1, 1), u: new Uint8Array([1, 2, 3]) }; veri.kendi = veri;
w2.addEventListener('message', function (e) {
  eq('kopya', e.data.ek, 1 + 2020 + 3); ok('dongu', e.data.ayni); ok('kopya ayri nesne', e.data !== veri && !('ek' in veri));
  w2.terminate(); step();
});
w2.postMessage(veri);

// 3) hata olayi
want++;
var w3 = new Worker(blobUrl("setTimeout(function () { throw new Error('patladi'); }, 5);"));
w3.onerror = function (e) { ok('hata mesaji', /patladi/.test(e.message)); e.preventDefault(); w3.terminate(); step(); };

// 4) importScripts: kutuphane var'lari ana betikten gorunur, self.X de serbest ad olarak gorunur
want++;
var lib = blobUrl("var Kutup = { kare: function (x) { return x * x; } }; self.Umd = { iki: 2 };");
var w4 = new Worker(blobUrl("importScripts(" + JSON.stringify(lib) + ");\nonmessage = function (e) { postMessage(Kutup.kare(e.data) + Umd.iki); };"));
w4.onmessage = function (e) { eq('importScripts', e.data, 83); w4.terminate(); step(); };
w4.postMessage(9);

// 5) terminate sonrasi mesaj gelmez; setInterval durur
want++;
var sayac = 0;
var w5 = new Worker(blobUrl("setInterval(function () { postMessage(1); }, 10);"));
w5.onmessage = function () { if (++sayac === 2) { w5.terminate(); setTimeout(function () { eq('terminate', sayac, 2); step(); }, 200); } };

// 6) function onmessage bildirimi + close()
want++;
var w6 = new Worker(blobUrl("function onmessage(e) { postMessage('f:' + e.data); close(); }"));
var w6n = 0;
w6.onmessage = function (e) { w6n++; eq('fn bildirim', e.data, 'f:a'); w6.postMessage('b'); setTimeout(function () { eq('close', w6n, 1); step(); }, 100); };
w6.postMessage('a');

// 7) MessageChannel portu aktarimi (Comlink tarzi)
want++;
var w7 = new Worker(blobUrl("onmessage = function (e) { var p = e.ports[0] || e.data.port; p.onmessage = function (m) { p.postMessage(m.data + '!'); }; };"));
var mc = new MessageChannel();
mc.port1.onmessage = function (e) { eq('port', e.data, 'selam!'); w7.terminate(); step(); };
w7.postMessage({ port: mc.port2 }, [mc.port2]);
mc.port1.postMessage('selam');

// 8) fonksiyon kopyalanamaz -> DataCloneError
var dce = false; try { w7.postMessage({ f: function () {} }); } catch (e) { dce = e.name === 'DataCloneError'; }
ok('DataCloneError', dce);

// 9) data: adresi (fetch + worker)
want++;
var w9 = new Worker('data:text/javascript,' + encodeURIComponent("postMessage('veri-adres')"));
w9.onmessage = function (e) { eq('data worker', e.data, 'veri-adres'); w9.terminate(); step(); };
want++;
fetch('data:text/plain;base64,TWVyaGFiYQ==').then(function (r) { return r.text(); }).then(function (t) { eq('data fetch', t, 'Merhaba'); step(); });

// 10) SharedWorker
want++;
var sw = new SharedWorker(blobUrl("var n = 0; onconnect = function (e) { var p = e.ports[0]; p.onmessage = function (m) { p.postMessage(m.data + (++n)); }; };"));
sw.port.onmessage = function (e) { eq('shared', e.data, 'x1'); step(); };
sw.port.postMessage('x');

// 11) modul worker
want++;
var w11 = new Worker(blobUrl("const kat = 3; self.onmessage = (e) => postMessage(e.data * kat);"), { type: 'module' });
w11.onmessage = function (e) { eq('modul', e.data, 15); w11.terminate(); step(); };
w11.postMessage(5);
