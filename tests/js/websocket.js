// WebSocket testleri (Linux duzenegi: net_stub yanki sunucusu ws://echo.test): js_runner --dom tests/js/websocket.js
var fails = [], n = 0, done = 0, want = 0, result = 'BITMEDI';
function ok(name, c) { n++; if (!c) fails.push(name); }
function eq(name, a, b) { n++; if (a !== b) fails.push(name + ' (' + a + ' !== ' + b + ')'); }
function step() { if (++done === want) result = fails.length ? 'HATALAR (' + fails.length + '/' + n + '): ' + fails.join('; ') : 'TUM ' + n + ' TEST GECTI'; }
// 1) metin yanki + alt protokol + temiz kapatma
want++;
var ws = new WebSocket('wss://echo.test/sohbet', ['v2.sohbet', 'v1']);
eq('readyState 0', ws.readyState, WebSocket.CONNECTING);
var sendErr = ''; try { ws.send('x'); } catch (e) { sendErr = e.name; }
eq('CONNECTING send', sendErr, 'InvalidStateError');
var log = [];
ws.onopen = function () { log.push('open'); eq('protocol', ws.protocol, 'v2.sohbet'); ws.send('merhaba'); ws.send('çğüş'); };
ws.addEventListener('message', function (e) { log.push(e.data); if (log.length === 3) ws.close(1000, 'bitti'); });
ws.onclose = function (e) { eq('kapat olay', log.join('|'), 'open|merhaba|çğüş'); eq('kod', e.code, 1000); eq('neden', e.reason, 'bitti'); ok('temiz', e.wasClean); eq('CLOSED', ws.readyState, 3); ok('CloseEvent', e instanceof CloseEvent); step(); };
// 2) ikili: arraybuffer ve blob
want++;
var wb = new WebSocket('wss://echo.test/ikili');
wb.binaryType = 'arraybuffer';
wb.onopen = function () { wb.send(new Uint8Array([1, 2, 255]).buffer); };
wb.onmessage = function (e) {
  ok('arraybuffer', e.data instanceof ArrayBuffer); eq('bayt', Array.from(new Uint8Array(e.data)).join(), '1,2,255');
  wb.binaryType = 'blob'; wb.onmessage = function (e2) { ok('blob', e2.data instanceof Blob && e2.data.size === 2); wb.close(); }; wb.send(new Uint16Array([7]));
};
wb.onclose = function () { step(); };
// 3) sunucu kapatmasi
want++;
var wk = new WebSocket('wss://echo.test/k');
wk.onopen = function () { wk.send('kapat'); };
wk.onclose = function (e) { eq('sunucu kodu', e.code, 4001); eq('sunucu neden', e.reason, 'sunucu'); step(); };
// 4) reddedilen baglanti: error + close 1006
want++;
var wr = new WebSocket('wss://red.test/');
var ev = [];
wr.onerror = function () { ev.push('error'); };
wr.onclose = function (e) { ev.push('close' + e.code); eq('red', ev.join(), 'error,close1006'); ok('temiz degil', !e.wasClean); step(); };
// 5) dogrulama hatalari
var err = function (f) { try { f(); return 'yok'; } catch (e) { return e.name; } };
eq('sema', err(function () { new WebSocket('ftp://x/'); }), 'SyntaxError');
eq('parca', err(function () { new WebSocket('wss://x/#a'); }), 'SyntaxError');
eq('protokol tekrar', err(function () { new WebSocket('wss://x/', ['a', 'a']); }), 'SyntaxError');
eq('karisik icerik', err(function () { new WebSocket('ws://x.com/'); }), 'SecurityError');
var t1 = new WebSocket('wss://echo.test/');
eq('close kodu', err(function () { t1.close(1001); }), 'InvalidAccessError');
t1.close();
var t2 = new WebSocket('https://echo.test/a');
eq('http->ws', t2.url, 'wss://echo.test/a');
t2.close();
// 6) baglanirken close(): open gelmez, close 1006
want++;
var wc = new WebSocket('wss://echo.test/erken');
var opened = false;
wc.onopen = function () { opened = true; };
wc.close();
eq('CLOSING', wc.readyState, 2);
wc.onclose = function (e) { ok('erken kapat open yok', !opened); eq('erken kod', e.code, 1006); step(); };
