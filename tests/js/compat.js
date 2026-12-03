// Web uyumluluk paketi + Proxy + regex motoru testleri: js_runner --dom tests/js/compat.js
var fails = [], n = 0;
function ok(name, c) { n++; if (!c) fails.push(name); }
function eq(name, a, b) { n++; if (a !== b) fails.push(name + ' (' + a + ' !== ' + b + ')'); }
// --- etiket prototipleri
var a = document.createElement('a'), inp = document.createElement('input'), dv = document.createElement('div');
ok('a instanceof HTMLAnchorElement', a instanceof HTMLAnchorElement);
ok('div !instanceof HTMLInputElement', !(dv instanceof HTMLInputElement));
ok('input instanceof HTMLElement', inp instanceof HTMLElement && inp instanceof Element && inp instanceof Node);
ok('svg', document.createElement('svg') instanceof SVGElement);
eq('constructor', document.createElement('ul').constructor, HTMLUListElement);
ok('video media', document.createElement('video') instanceof HTMLMediaElement);
ok('value descriptor', typeof Object.getOwnPropertyDescriptor(HTMLInputElement.prototype, 'value').set === 'function');
// --- <a> URL parcalari
a.href = 'https://ex.com:8080/p/q?x=1#h';
eq('hostname', a.hostname, 'ex.com'); eq('pathname', a.pathname, '/p/q'); eq('port', a.port, '8080'); eq('search', a.search, '?x=1'); eq('hash', a.hash, '#h');
a.pathname = '/yeni'; eq('pathname set', a.getAttribute('href'), 'https://ex.com:8080/yeni?x=1#h');
// --- FormData
var f = document.createElement('form');
f.innerHTML = '<input name=a value=1><input name=b type=checkbox checked><input name=c type=checkbox><select name=s><option value=x>X<option value=y selected>Y</select><textarea name=t>metin</textarea><input name=d disabled value=z><button name=btn value=v>b</button>';
document.body.appendChild(f);
var fd = new FormData(f);
eq('fd a', fd.get('a'), '1'); eq('fd b', fd.get('b'), 'on'); eq('fd c', fd.has('c'), false); eq('fd s', fd.get('s'), 'y'); eq('fd t', fd.get('t'), 'metin'); eq('fd d', fd.has('d'), false); eq('fd btn', fd.has('btn'), false);
fd.append('a', '2'); eq('getAll', fd.getAll('a').join(), '1,2'); fd.set('a', '3'); eq('set', fd.getAll('a').join(), '3');
eq('entries', [...fd].map(function (e) { return e[0]; }).join(), 'a,b,s,t');
var mp = fd['\u0002multipart'](); ok('multipart', /^multipart\/form-data; boundary=/.test(mp.type) && mp.blob.size > 50);
// --- DOMParser / XMLSerializer
var doc = new DOMParser().parseFromString('<html><head><title>T</title></head><body><p class=x>Merhaba</p></body></html>', 'text/html');
eq('domparser', doc.querySelector('p.x').textContent, 'Merhaba');
var sv = new DOMParser().parseFromString('<svg><circle r="2"/></svg>', 'image/svg+xml');
eq('svg parse', sv.documentElement.localName, 'svg');
ok('xmlserializer', /<svg xmlns=/.test(new XMLSerializer().serializeToString(document.createElement('svg'))));
// --- form dogrulama
var em = document.createElement('input'); em.type = 'email'; em.value = 'yanlis'; eq('email gecersiz', em.validity.valid, false); em.value = 'a@b.c'; eq('email gecerli', em.validity.valid, true);
var rq = document.createElement('input'); rq.required = true; eq('required', rq.checkValidity(), false);
// --- ES2023+
eq('groupBy', JSON.stringify(Object.groupBy([1, 2, 3, 4], function (x) { return x % 2 ? 'tek' : 'cift'; })), '{"tek":[1,3],"cift":[2,4]}');
eq('set union', [...new Set([1, 2]).union(new Set([2, 3]))].join(), '1,2,3');
eq('iterator map', [1, 2, 3].values().map(function (x) { return x * 2; }).toArray().join(), '2,4,6');
eq('toExponential', (123.456).toExponential(2), '1.23e+2'); eq('toExponential bos', (0.00015).toExponential(), '1.5e-4');
eq('AsyncFunction', Object.getPrototypeOf(async function () {}).constructor.name, 'AsyncFunction');
ok('AsyncFunction ctor', new (Object.getPrototypeOf(async function () {}).constructor)('return 1')() instanceof Promise);
var gf = new (Object.getPrototypeOf(function* () {}).constructor)('yield 5'); eq('GeneratorFunction', gf().next().value, 5);
// --- yorumlayici: s += x ifade degeri
var q = 'ab', r2 = q += 'c'; eq('+= deger', r2, 'abc');
// --- defineProperty(fn, 'prototype')
function K() {} Object.defineProperty(K, 'prototype', { writable: false }); ok('prototype korunur', typeof K.prototype === 'object' && new K() instanceof K);
// --- Proxy
var log = [], p = new Proxy({ x: 1 }, { get: function (t, k, rc) { log.push(String(k)); return Reflect.get(t, k, rc); } });
eq('proxy get', p.x, 1); eq('proxy log', log.join(), 'x');
var arr = new Proxy([], {}); arr.push(1, 2); eq('proxy push', arr.length, 2); ok('proxy isArray', Array.isArray(arr));
// --- regex motoru
eq('lookbehind', '$42 ve $7'.match(/(?<=\$)\d+/g).join(), '42,7');
eq('neg lookbehind', 'a1 b2'.replace(/(?<!a)\d/g, '#'), 'a1 b#');
eq('multiline', 'a\nb'.match(/^\w$/gm).join(), 'a,b');
eq('dotAll', /a.b/s.test('a\nb'), true);
eq('sticky', (function () { var re = /a/y; re.lastIndex = 1; return re.test('ba'); })(), true);
eq('named', 'ali veli'.replace(/(?<x>\w+) (?<y>\w+)/, '$<y> $<x>'), 'veli ali');
eq('indices', JSON.stringify(/b(c)/d.exec('abc').indices), '[[1,3],[2,3]]');
eq('unicode prop', 'Şeker 42'.match(/\p{L}+/gu).join(), 'Şeker');
eq('icase tr', /ş/i.test('Ş'), true);
eq('icase neg class', 'aB1'.match(/[^a-z]/gi).join(), '1');
var big = 'x'.repeat(300000); eq('uzun girdi', /^(x)*$/.test(big), true);
eq('bos dongu', /(a*)*b/.exec('aab')[0], 'aab');
eq('flags', /a/gimsuyd.flags, 'dgimsuy');
// --- sinif ozel uyeleri (#)
class PA { #x = 'a'; #m() { return 1; } get #g() { return 2; } static #s = 3; ax() { return this.#x + this.#m() + this.#g; } static s() { return PA.#s; } static has(o) { return #x in o; } static r(o) { return o.#x; } }
class PB extends PA { #x = 'b'; bx() { return this.#x; } }
var pb = new PB();
eq('ozel kalitim', pb.ax() + pb.bx(), 'a12b');
eq('ozel statik', PA.s(), 3);
eq('ozel in', PA.has(pb) + ',' + PA.has({}), 'true,false');
eq('ozel JSON', JSON.stringify(pb) + Object.keys(pb).length + Object.getOwnPropertyNames(pb).length, '{}00');
ok('ozel marka', (function () { try { PA.r({}); return false; } catch (e) { return e instanceof TypeError; } })());
eq('fn name own', (function f() {}).hasOwnProperty('name'), true);
var result = fails.length ? 'HATALAR (' + fails.length + '/' + n + '): ' + fails.join('; ') : 'TUM ' + n + ' TEST GECTI';
