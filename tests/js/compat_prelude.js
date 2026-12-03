// merOS Shield - web uyumluluk paketi (saf JS tamamlayicilar)
// js_dom.cpp kDomPreludeParts icine gomulur; bu dosya kaynak/test kopyasidir.
// Kural: yalnizca eksikse tanimla (yerel uygulama varsa ona dokunma).
(function () { try { (function () {
  'use strict';
  var g = globalThis;
  function def(o, k, v) { if (o && !(k in o)) Object.defineProperty(o, k, { value: v, writable: true, configurable: true }); }
  function acc(o, k, get, set) { if (o && !(k in o)) Object.defineProperty(o, k, { get: get, set: set, configurable: true }); }
  function ctor(name, fn) { if (typeof g[name] === 'undefined') Object.defineProperty(g, name, { value: fn, writable: true, configurable: true }); return g[name]; }

  // ---------------- ECMAScript 2023-2025 ----------------
  def(Object, 'groupBy', function (items, cb) {
    var r = Object.create(null), i = 0;
    for (var v of items) { var k = cb(v, i++); k = typeof k === 'symbol' ? k : String(k); (r[k] || (r[k] = [])).push(v); }
    return r;
  });
  def(Map, 'groupBy', function (items, cb) {
    var r = new Map(), i = 0;
    for (var v of items) { var k = cb(v, i++); if (!r.has(k)) r.set(k, []); r.get(k).push(v); }
    return r;
  });
  def(Array, 'fromAsync', async function (src, map, thisArg) {
    var out = [], i = 0;
    if (src != null && (typeof src[Symbol.asyncIterator] === 'function' || typeof src[Symbol.iterator] === 'function')) {
      for await (var v of src) out.push(map ? await map.call(thisArg, v, i++) : v);
    } else {
      var n = src.length >>> 0;
      for (; i < n; i++) { var w = await src[i]; out.push(map ? await map.call(thisArg, w, i) : w); }
    }
    return out;
  });
  def(String.prototype, 'isWellFormed', function () {
    var s = String(this);
    for (var i = 0; i < s.length; i++) {
      var c = s.charCodeAt(i);
      if (c >= 0xD800 && c <= 0xDBFF) { var d = s.charCodeAt(i + 1); if (d >= 0xDC00 && d <= 0xDFFF) { i++; continue; } return false; }
      if (c >= 0xDC00 && c <= 0xDFFF) return false;
    }
    return true;
  });
  def(String.prototype, 'toWellFormed', function () {
    var s = String(this), o = '';
    for (var i = 0; i < s.length; i++) {
      var c = s.charCodeAt(i);
      if (c >= 0xD800 && c <= 0xDBFF) { var d = s.charCodeAt(i + 1); if (d >= 0xDC00 && d <= 0xDFFF) { o += s[i] + s[i + 1]; i++; continue; } o += '�'; continue; }
      if (c >= 0xDC00 && c <= 0xDFFF) { o += '�'; continue; }
      o += s[i];
    }
    return o;
  });
  // Set yontemleri (ES2025)
  (function (SP) {
    function other(o) { if (o == null || typeof o.has !== 'function' || typeof o.keys !== 'function') throw new TypeError('Set-like object expected'); return o; }
    function keys(o) { var r = [], it = o.keys(), x; while (!(x = it.next()).done) r.push(x.value); return r; }
    def(SP, 'union', function (o) { var r = new Set(this); keys(other(o)).forEach(function (v) { r.add(v); }); return r; });
    def(SP, 'intersection', function (o) { other(o); var r = new Set(); this.forEach(function (v) { if (o.has(v)) r.add(v); }); return r; });
    def(SP, 'difference', function (o) { other(o); var r = new Set(); this.forEach(function (v) { if (!o.has(v)) r.add(v); }); return r; });
    def(SP, 'symmetricDifference', function (o) { var self = this, r = new Set(this); keys(other(o)).forEach(function (v) { if (self.has(v)) r.delete(v); else r.add(v); }); return r; });
    def(SP, 'isSubsetOf', function (o) { other(o); var ok = true; this.forEach(function (v) { if (!o.has(v)) ok = false; }); return ok; });
    def(SP, 'isSupersetOf', function (o) { var self = this; return keys(other(o)).every(function (v) { return self.has(v); }); });
    def(SP, 'isDisjointFrom', function (o) { other(o); var ok = true; this.forEach(function (v) { if (o.has(v)) ok = false; }); return ok; });
  })(Set.prototype);
  // Iterator yardimcilari (ES2025): Iterator.from, map/filter/take/drop/flatMap/reduce/toArray/forEach/some/every/find
  (function () {
    var A1 = Object.getPrototypeOf([][Symbol.iterator]()), A2 = A1 && Object.getPrototypeOf(A1);
    var IP = A2 && A2 !== Object.prototype ? A2 : A1;
    if (!IP || IP === Object.prototype) return;
    var I = ctor('Iterator', function Iterator() { if (new.target === undefined || new.target === Iterator) throw new TypeError('Abstract class Iterator not directly constructable'); });
    if (I.prototype !== IP) { try { Object.defineProperty(I, 'prototype', { value: IP }); } catch (e) {} }
    def(IP, 'constructor', I);
    function wrap(next, ret) {
      var it = Object.create(IP);
      it.next = next;
      it['return'] = function (v) { if (ret) ret(); return { value: v, done: true }; };
      return it;
    }
    function closer(src) { return function () { if (typeof src['return'] === 'function') src['return'](); }; }
    def(IP, 'map', function (fn) { var s = this, i = 0; return wrap(function () { var r = s.next(); return r.done ? r : { value: fn(r.value, i++), done: false }; }, closer(s)); });
    def(IP, 'filter', function (fn) { var s = this, i = 0; return wrap(function () { for (;;) { var r = s.next(); if (r.done || fn(r.value, i++)) return r; } }, closer(s)); });
    def(IP, 'take', function (n) { var s = this, left = Number(n); return wrap(function () { if (left-- <= 0) { closer(s)(); return { value: undefined, done: true }; } return s.next(); }, closer(s)); });
    def(IP, 'drop', function (n) { var s = this, skip = Number(n); return wrap(function () { while (skip > 0) { skip--; var r0 = s.next(); if (r0.done) return r0; } return s.next(); }, closer(s)); });
    def(IP, 'flatMap', function (fn) {
      var s = this, i = 0, inner = null;
      return wrap(function () {
        for (;;) {
          if (inner) { var r = inner.next(); if (!r.done) return r; inner = null; }
          var o = s.next(); if (o.done) return o;
          var m = fn(o.value, i++); inner = (typeof m === 'string' ? m : m)[Symbol.iterator]();
        }
      }, closer(s));
    });
    def(IP, 'reduce', function (fn, init) { var acc0 = init, i = 0, r; if (arguments.length < 2) { r = this.next(); if (r.done) throw new TypeError('Reduce of empty iterator with no initial value'); acc0 = r.value; i = 1; } while (!(r = this.next()).done) acc0 = fn(acc0, r.value, i++); return acc0; });
    def(IP, 'toArray', function () { var out = [], r; while (!(r = this.next()).done) out.push(r.value); return out; });
    def(IP, 'forEach', function (fn) { var r, i = 0; while (!(r = this.next()).done) fn(r.value, i++); });
    def(IP, 'some', function (fn) { var r, i = 0; while (!(r = this.next()).done) if (fn(r.value, i++)) { closer(this)(); return true; } return false; });
    def(IP, 'every', function (fn) { var r, i = 0; while (!(r = this.next()).done) if (!fn(r.value, i++)) { closer(this)(); return false; } return true; });
    def(IP, 'find', function (fn) { var r, i = 0; while (!(r = this.next()).done) if (fn(r.value, i++)) { closer(this)(); return r.value; } return undefined; });
    def(I, 'from', function (o) {
      var it = typeof o === 'string' || (o && typeof o[Symbol.iterator] === 'function') ? o[Symbol.iterator]() : o;
      if (it instanceof I) return it;
      return wrap(function () { return it.next(); }, function () { if (typeof it['return'] === 'function') it['return'](); });
    });
  })();
  if (typeof Promise.try !== 'function') def(Promise, 'try', function (fn) { var a = [].slice.call(arguments, 1); return new Promise(function (res) { res(fn.apply(undefined, a)); }); });
  def(g, 'reportError', function (e) {
    var ev = typeof ErrorEvent === 'function' ? new ErrorEvent('error', { error: e, message: e && e.message ? e.message : String(e) }) : new Event('error');
    if (!ev.error) { ev.error = e; ev.message = e && e.message ? e.message : String(e); }
    g.dispatchEvent(ev);
    if (!ev.defaultPrevented) console.error(e);
  });
  // Annex B: __defineGetter__ / __defineSetter__ / __lookupGetter__ / __lookupSetter__
  (function (OP) {
    function look(o, k, which) { for (var p = Object(o); p; p = Object.getPrototypeOf(p)) { var d = Object.getOwnPropertyDescriptor(p, k); if (d) return d[which]; } return undefined; }
    def(OP, '__defineGetter__', function (k, f) { Object.defineProperty(this, k, { get: f, enumerable: true, configurable: true }); });
    def(OP, '__defineSetter__', function (k, f) { Object.defineProperty(this, k, { set: f, enumerable: true, configurable: true }); });
    def(OP, '__lookupGetter__', function (k) { return look(this, k, 'get'); });
    def(OP, '__lookupSetter__', function (k) { return look(this, k, 'set'); });
  })(Object.prototype);
  def(URL, 'canParse', function (u, b) { try { new URL(u, b); return true; } catch (e) { return false; } });
  def(URL, 'parse', function (u, b) { try { return new URL(u, b); } catch (e) { return null; } });

}).call(this); } catch (e) { try { console.error('[merOS uyumluluk paketi] bolum hatasi: ' + (e && e.stack || e)); } catch (x) {} } })();
// ---------------- Olay turleri ----------------
(function () { try { (function () {
  'use strict';
  var g = globalThis;
  function def(o, k, v) { if (o && !(k in o)) Object.defineProperty(o, k, { value: v, writable: true, configurable: true }); }
  function ctor(name, fn) { if (typeof g[name] === 'undefined') Object.defineProperty(g, name, { value: fn, writable: true, configurable: true }); return g[name]; }
  function evClass(name, Base, fields) {
    if (typeof g[name] !== 'undefined' || typeof Base !== 'function') return;
    var C = function (type, init) {
      var e = new Base(type, init);
      Object.setPrototypeOf(e, new.target ? new.target.prototype : C.prototype);
      init = init || {};
      for (var k in fields) e[k] = k in init ? init[k] : fields[k];
      return e;
    };
    Object.defineProperty(C, 'name', { value: name });
    C.prototype = Object.create(Base.prototype, { constructor: { value: C, writable: true, configurable: true } });
    Object.setPrototypeOf(C, Base);
    ctor(name, C);
  }
  evClass('WheelEvent', g.MouseEvent || g.Event, { deltaX: 0, deltaY: 0, deltaZ: 0, deltaMode: 0 });
  if (g.WheelEvent) { WheelEvent.DOM_DELTA_PIXEL = 0; WheelEvent.DOM_DELTA_LINE = 1; WheelEvent.DOM_DELTA_PAGE = 2; }
  evClass('PromiseRejectionEvent', g.Event, { promise: null, reason: undefined });
  evClass('TransitionEvent', g.Event, { propertyName: '', elapsedTime: 0, pseudoElement: '' });
  evClass('AnimationEvent', g.Event, { animationName: '', elapsedTime: 0, pseudoElement: '' });
  evClass('ClipboardEvent', g.Event, { clipboardData: null });
  evClass('DragEvent', g.MouseEvent || g.Event, { dataTransfer: null });
  evClass('CompositionEvent', g.Event, { data: '' });
  evClass('CloseEvent', g.Event, { code: 0, reason: '', wasClean: false });
  evClass('HashChangeEvent', g.Event, { oldURL: '', newURL: '' });
  evClass('PopStateEvent', g.Event, { state: null });
  evClass('PageTransitionEvent', g.Event, { persisted: false });
  evClass('StorageEvent', g.Event, { key: null, oldValue: null, newValue: null, url: '', storageArea: null });
  evClass('ProgressEvent', g.Event, { lengthComputable: false, loaded: 0, total: 0 });
  evClass('SubmitEvent', g.Event, { submitter: null });
  evClass('BeforeUnloadEvent', g.Event, { returnValue: '' });
  evClass('SecurityPolicyViolationEvent', g.Event, { blockedURI: '', violatedDirective: '' });

}).call(this); } catch (e) { try { console.error('[merOS uyumluluk paketi] bolum hatasi: ' + (e && e.stack || e)); } catch (x) {} } })();
// ---------------- Geometri ----------------
(function () { try { (function () {
  'use strict';
  var g = globalThis;
  function def(o, k, v) { if (o && !(k in o)) Object.defineProperty(o, k, { value: v, writable: true, configurable: true }); }
  function ctor(name, fn) { if (typeof g[name] === 'undefined') Object.defineProperty(g, name, { value: fn, writable: true, configurable: true }); return g[name]; }
  if (typeof g.DOMRectReadOnly === 'undefined') {
    var DRR = function DOMRectReadOnly(x, y, w, h) { this.x = +x || 0; this.y = +y || 0; this.width = +w || 0; this.height = +h || 0; };
    ['top', 'left', 'right', 'bottom'].forEach(function (k) {
      Object.defineProperty(DRR.prototype, k, { configurable: true, get: function () {
        return k === 'top' ? Math.min(this.y, this.y + this.height) : k === 'left' ? Math.min(this.x, this.x + this.width)
          : k === 'right' ? Math.max(this.x, this.x + this.width) : Math.max(this.y, this.y + this.height); } });
    });
    DRR.prototype.toJSON = function () { return { x: this.x, y: this.y, width: this.width, height: this.height, top: this.top, right: this.right, bottom: this.bottom, left: this.left }; };
    DRR.fromRect = function (r) { r = r || {}; return new this(r.x, r.y, r.width, r.height); };
    ctor('DOMRectReadOnly', DRR);
    var DR = function DOMRect(x, y, w, h) { DRR.call(this, x, y, w, h); };
    DR.prototype = Object.create(DRR.prototype, { constructor: { value: DR, writable: true, configurable: true } });
    DR.fromRect = DRR.fromRect;
    ctor('DOMRect', DR);
    var DP = function DOMPoint(x, y, z, w) { this.x = +x || 0; this.y = +y || 0; this.z = +z || 0; this.w = w === undefined ? 1 : +w; };
    DP.fromPoint = function (p) { p = p || {}; return new DP(p.x, p.y, p.z, p.w); };
    DP.prototype.toJSON = function () { return { x: this.x, y: this.y, z: this.z, w: this.w }; };
    ctor('DOMPoint', DP); ctor('DOMPointReadOnly', DP);
  }
  if (typeof g.ImageData === 'undefined') {
    ctor('ImageData', function ImageData(a, b, c) {
      if (typeof a === 'number') { this.width = a; this.height = b; this.data = new Uint8ClampedArray(a * b * 4); }
      else { this.data = a; this.width = b; this.height = c === undefined ? a.length / 4 / b : c; }
      this.colorSpace = 'srgb';
    });
  }
}).call(this); } catch (e) { try { console.error('[merOS uyumluluk paketi] bolum hatasi: ' + (e && e.stack || e)); } catch (x) {} } })();
// ---------------- DOM tamamlayicilari ----------------
(function () { try { (function () {
  'use strict';
  var g = globalThis;
  if (!g.document || typeof Element === 'undefined') return;
  var EP = Element.prototype;
  function def(o, k, v) { if (o && !(k in o)) Object.defineProperty(o, k, { value: v, writable: true, configurable: true }); }
  function acc(o, k, get, set) { if (o && !(k in o)) Object.defineProperty(o, k, { get: get, set: set, configurable: true }); }
  function ctor(name, fn) { if (typeof g[name] === 'undefined') Object.defineProperty(g, name, { value: fn, writable: true, configurable: true }); return g[name]; }
  function P(name) { return g[name] && g[name].prototype; }
  function copy(from, to, keys) { keys.forEach(function (k) { var d = Object.getOwnPropertyDescriptor(from, k); if (d && to && !Object.prototype.hasOwnProperty.call(to, k)) Object.defineProperty(to, k, d); }); }
  // Form ogelerinde 'value' ozelligi kendi prototipinde de bulunsun (React/test kutuphaneleri descriptor okur)
  copy(EP, P('HTMLInputElement'), ['value', 'checked', 'defaultValue', 'type', 'name', 'disabled']);
  copy(EP, P('HTMLTextAreaElement'), ['value', 'defaultValue', 'name', 'disabled']);
  copy(EP, P('HTMLSelectElement'), ['value', 'name', 'disabled']);

  // <a> / <area>: URL parcalari (HTMLHyperlinkElementUtils)
  ['HTMLAnchorElement', 'HTMLAreaElement'].forEach(function (cn) {
    var pr = P(cn); if (!pr) return;
    function u(el) { try { return new URL(el.href); } catch (e) { return null; } }
    ['protocol', 'host', 'hostname', 'port', 'pathname', 'search', 'hash', 'username', 'password', 'origin'].forEach(function (k) {
      acc(pr, k, function () { var x = u(this); return x ? (x[k] === undefined ? '' : x[k]) : ''; },
        k === 'origin' ? undefined : function (v) {
          var x = u(this); if (!x) return;
          var q = { protocol: x.protocol, username: x.username || '', password: x.password || '', hostname: x.hostname, port: x.port, pathname: x.pathname, search: x.search, hash: x.hash };
          v = String(v);
          if (k === 'protocol') q.protocol = v.replace(/:?$/, ':');
          else if (k === 'host') { var hp = v.split(':'); q.hostname = hp[0]; q.port = hp[1] || ''; }
          else if (k === 'pathname') q.pathname = v.charAt(0) === '/' ? v : '/' + v;
          else if (k === 'search') q.search = v === '' || v === '?' ? '' : (v.charAt(0) === '?' ? v : '?' + v);
          else if (k === 'hash') q.hash = v === '' || v === '#' ? '' : (v.charAt(0) === '#' ? v : '#' + v);
          else q[k] = v;
          var auth = q.username ? q.username + (q.password ? ':' + q.password : '') + '@' : '';
          this.setAttribute('href', q.protocol + '//' + auth + q.hostname + (q.port ? ':' + q.port : '') + q.pathname + q.search + q.hash);
        });
    });
    def(pr, 'toString', function () { return this.href; });
    acc(pr, 'target', function () { return this.getAttribute('target') || ''; }, function (v) { this.setAttribute('target', v); });
    acc(pr, 'rel', function () { return this.getAttribute('rel') || ''; }, function (v) { this.setAttribute('rel', v); });
    acc(pr, 'download', function () { return this.getAttribute('download') || ''; }, function (v) { this.setAttribute('download', v); });
  });

  // Yansitilan (reflected) basit nitelikler
  function strAttr(o, prop, attr) { acc(o, prop, function () { var v = this.getAttribute(attr); return v === null ? '' : v; }, function (v) { this.setAttribute(attr, String(v)); }); }
  function boolAttr(o, prop, attr) { acc(o, prop, function () { return this.hasAttribute(attr); }, function (v) { if (v) this.setAttribute(attr, ''); else this.removeAttribute(attr); }); }
  strAttr(EP, 'accessKey', 'accesskey');
  // Ogeye ozgu yansitilan nitelikler (yoksa): link.rel/media yansimazsa JS ile eklenen CSS hic yuklenmez
  // (Vite/webpack CSS parcalari, loadCSS, onload="this.media='all'")
  (function () {
    var R = [
      ['HTMLLinkElement', ['rel', 'media', 'as', 'type', 'integrity', 'hreflang', 'sizes', 'imageSizes:imagesizes', 'imageSrcset:imagesrcset', 'fetchPriority:fetchpriority', 'referrerPolicy:referrerpolicy', 'crossOrigin:crossorigin'], ['disabled']],
      ['HTMLStyleElement', ['media', 'type'], ['disabled']],
      ['HTMLScriptElement', ['type', 'integrity', 'charset', 'fetchPriority:fetchpriority', 'referrerPolicy:referrerpolicy', 'crossOrigin:crossorigin'], ['noModule:nomodule', 'defer']],
      ['HTMLImageElement', ['alt', 'srcset', 'sizes', 'loading', 'decoding', 'useMap:usemap', 'fetchPriority:fetchpriority', 'referrerPolicy:referrerpolicy', 'crossOrigin:crossorigin'], ['isMap:ismap']],
      ['HTMLSourceElement', ['srcset', 'sizes', 'media', 'type'], []],
      ['HTMLMetaElement', ['name', 'content', 'httpEquiv:http-equiv', 'charset', 'media'], []],
      ['HTMLIFrameElement', ['name', 'allow', 'loading', 'referrerPolicy:referrerpolicy', 'srcdoc', 'width', 'height'], ['allowFullscreen:allowfullscreen']],
      ['HTMLAnchorElement', ['hreflang', 'type', 'referrerPolicy:referrerpolicy', 'ping'], []],
      ['HTMLButtonElement', ['formAction:formaction', 'formMethod:formmethod', 'formTarget:formtarget'], ['formNoValidate:formnovalidate']],
      ['HTMLVideoElement', ['poster', 'preload'], ['playsInline:playsinline']],
      ['HTMLMediaElement', ['preload'], []],
      ['HTMLTableCellElement', ['headers', 'abbr', 'scope'], []],
      ['HTMLLabelElement', ['htmlFor:for'], []],
      ['HTMLOutputElement', ['htmlFor:for'], []]
    ];
    R.forEach(function (r) {
      var pr = P(r[0]);
      if (!pr) return;
      var has = function (n) { for (var o = pr; o && o !== EP; o = Object.getPrototypeOf(o)) if (Object.getOwnPropertyDescriptor(o, n)) return true; return false; };
      r[1].forEach(function (s) { var a = s.split(':'), prop = a[0], attr = a[1] || a[0]; if (!has(prop)) strAttr(pr, prop, attr); });
      r[2].forEach(function (s) { var a = s.split(':'), prop = a[0], attr = a[1] || a[0].toLowerCase(); if (!has(prop)) boolAttr(pr, prop, attr); });
    });
  })();
  boolAttr(EP, 'autofocus', 'autofocus');
  acc(EP, 'draggable', function () { var v = this.getAttribute('draggable'); return v === 'true' || (v === null && (this.localName === 'img' || (this.localName === 'a' && this.hasAttribute('href')))); }, function (v) { this.setAttribute('draggable', v ? 'true' : 'false'); });
  acc(EP, 'spellcheck', function () { return this.getAttribute('spellcheck') !== 'false'; }, function (v) { this.setAttribute('spellcheck', v ? 'true' : 'false'); });
  acc(EP, 'translate', function () { return this.getAttribute('translate') !== 'no'; }, function (v) { this.setAttribute('translate', v ? 'yes' : 'no'); });
  acc(EP, 'role', function () { return this.getAttribute('role'); }, function (v) { if (v === null) this.removeAttribute('role'); else this.setAttribute('role', v); });
  ['Atomic', 'AutoComplete', 'Busy', 'Checked', 'ColCount', 'ColIndex', 'ColSpan', 'Current', 'Description', 'Disabled', 'Expanded', 'HasPopup', 'Hidden',
   'KeyShortcuts', 'Label', 'Level', 'Live', 'Modal', 'MultiLine', 'MultiSelectable', 'Orientation', 'Placeholder', 'PosInSet', 'Pressed', 'ReadOnly',
   'Required', 'RoleDescription', 'RowCount', 'RowIndex', 'RowSpan', 'Selected', 'SetSize', 'Sort', 'ValueMax', 'ValueMin', 'ValueNow', 'ValueText'].forEach(function (n) {
    var a = 'aria-' + n.toLowerCase();
    acc(EP, 'aria' + n, function () { return this.getAttribute(a); }, function (v) { if (v === null || v === undefined) this.removeAttribute(a); else this.setAttribute(a, String(v)); });
  });
  def(EP, 'checkVisibility', function () {
    for (var e = this; e && e.nodeType === 1; e = e.parentElement) {
      if (e.hidden) return false;
      var cs = getComputedStyle(e);
      if (cs && cs.display === 'none') return false;
    }
    return this.isConnected;
  });
  // popover
  def(EP, 'showPopover', function () { this.setAttribute('data-popover-open', ''); this.style.display = 'block'; this.dispatchEvent(new Event('toggle')); });
  def(EP, 'hidePopover', function () { this.removeAttribute('data-popover-open'); this.style.display = ''; this.dispatchEvent(new Event('toggle')); });
  def(EP, 'togglePopover', function (f) { var open = this.hasAttribute('data-popover-open'); if (f === undefined ? !open : f) this.showPopover(); else this.hidePopover(); return !open; });
  // <dialog>
  var DLG = P('HTMLDialogElement');
  if (DLG) {
    boolAttr(DLG, 'open', 'open');
    def(DLG, 'returnValue', '');
    def(DLG, 'show', function () { this.setAttribute('open', ''); });
    def(DLG, 'showModal', function () { this.setAttribute('open', ''); this.setAttribute('data-modal', ''); });
    def(DLG, 'close', function (rv) {
      if (!this.hasAttribute('open')) return;
      if (rv !== undefined) this.returnValue = String(rv);
      this.removeAttribute('open'); this.removeAttribute('data-modal');
      this.dispatchEvent(new Event('close'));
    });
    def(DLG, 'requestClose', function (rv) { var e = new Event('cancel', { cancelable: true }); if (this.dispatchEvent(e)) this.close(rv); });
  }
  var DET = P('HTMLDetailsElement');
  if (DET) boolAttr(DET, 'open', 'open');

  // <input> / <textarea> / <select> ek API'leri
  [P('HTMLInputElement'), P('HTMLTextAreaElement')].forEach(function (pr) {
    if (!pr) return;
    acc(pr, 'selectionStart', function () { return this._selS === undefined ? String(this.value).length : Math.min(this._selS, String(this.value).length); }, function (v) { this._selS = v >>> 0; });
    acc(pr, 'selectionEnd', function () { return this._selE === undefined ? String(this.value).length : Math.min(this._selE, String(this.value).length); }, function (v) { this._selE = v >>> 0; });
    def(pr, 'selectionDirection', 'none');
    Object.defineProperty(pr, 'setSelectionRange', { writable: true, configurable: true, value: function (s, e, d) { this._selS = s >>> 0; this._selE = e >>> 0; this.selectionDirection = d || 'none'; } });
    def(pr, 'setRangeText', function (r, s, e) { var v = String(this.value); s = s === undefined ? this.selectionStart : s; e = e === undefined ? this.selectionEnd : e; this.value = v.slice(0, s) + r + v.slice(e); });
    Object.defineProperty(pr, 'select', { writable: true, configurable: true, value: function () { this._selS = 0; this._selE = String(this.value).length; this.dispatchEvent(new Event('select')); } });
    strAttr(pr, 'placeholder', 'placeholder');
    boolAttr(pr, 'readOnly', 'readonly');
    boolAttr(pr, 'required', 'required');
    acc(pr, 'maxLength', function () { var v = this.getAttribute('maxlength'); return v === null ? -1 : parseInt(v, 10); }, function (v) { this.setAttribute('maxlength', String(v)); });
  });
  var FORM_CTRL = [P('HTMLInputElement'), P('HTMLTextAreaElement'), P('HTMLSelectElement'), P('HTMLButtonElement'), P('HTMLFieldSetElement'), P('HTMLOutputElement')];
  function validity(el) {
    var v = el.value === undefined ? '' : String(el.value), t = (el.getAttribute('type') || '').toLowerCase();
    var st = { valueMissing: false, typeMismatch: false, patternMismatch: false, tooLong: false, tooShort: false, rangeUnderflow: false,
      rangeOverflow: false, stepMismatch: false, badInput: false, customError: !!el._customValidity, valid: true };
    if (el.hasAttribute('required') && (t === 'checkbox' || t === 'radio' ? !el.checked : v === '')) st.valueMissing = true;
    if (v !== '') {
      if (t === 'email' && !/^[^\s@]+@[^\s@]+$/.test(v)) st.typeMismatch = true;
      if (t === 'url') { try { new URL(v); } catch (e) { st.typeMismatch = true; } }
      var pat = el.getAttribute('pattern');
      if (pat) { try { if (!new RegExp('^(?:' + pat + ')$', 'u').test(v)) st.patternMismatch = true; } catch (e) {} }
      var mx = el.getAttribute('maxlength'), mn = el.getAttribute('minlength');
      if (mx !== null && v.length > +mx) st.tooLong = true;
      if (mn !== null && v.length < +mn) st.tooShort = true;
      if (t === 'number' || t === 'range') {
        var n = +v;
        if (isNaN(n)) st.badInput = true;
        if (el.hasAttribute('min') && n < +el.getAttribute('min')) st.rangeUnderflow = true;
        if (el.hasAttribute('max') && n > +el.getAttribute('max')) st.rangeOverflow = true;
      }
    }
    for (var k in st) if (k !== 'valid' && st[k]) st.valid = false;
    return st;
  }
  function fdef(o, k, v) { if (o) Object.defineProperty(o, k, { value: v, writable: true, configurable: true }); }
  FORM_CTRL.forEach(function (pr) {
    if (!pr) return;
    acc(pr, 'validity', function () { return validity(this); });
    acc(pr, 'validationMessage', function () { return this._customValidity || (validity(this).valid ? '' : 'Lütfen bu alanı doldurun.'); });
    acc(pr, 'willValidate', function () { return !this.disabled && !this.hasAttribute('readonly') && this.type !== 'hidden'; });
    fdef(pr, 'setCustomValidity', function (m) { this._customValidity = String(m); });
    fdef(pr, 'checkValidity', function () { var ok = validity(this).valid; if (!ok) this.dispatchEvent(new Event('invalid', { cancelable: true })); return ok; });
    fdef(pr, 'reportValidity', function () { return this.checkValidity(); });
    acc(pr, 'form', function () { var id = this.getAttribute('form'); if (id) return document.getElementById(id); return this.closest ? this.closest('form') : null; });
    acc(pr, 'labels', function () {
      var out = [], id = this.id, self = this;
      if (id) document.querySelectorAll('label[for]').forEach(function (l) { if (l.getAttribute('for') === id) out.push(l); });
      var p = this.closest && this.closest('label'); if (p && out.indexOf(p) < 0) out.push(p);
      return out;
    });
  });
  var IP = P('HTMLInputElement');
  if (IP) {
    acc(IP, 'valueAsNumber', function () { var t = this.type; if (t === 'date' || t === 'datetime-local' || t === 'month' || t === 'time') { var d = this.valueAsDate; return d ? d.getTime() : NaN; } return this.value === '' ? NaN : +this.value; },
      function (n) { this.value = isNaN(n) ? '' : String(n); });
    acc(IP, 'valueAsDate', function () { var t = this.type, v = this.value; if (!v) return null; if (t === 'date') return new Date(v + 'T00:00:00Z'); if (t === 'datetime-local') return new Date(v + 'Z'); return null; },
      function (d) { this.value = d ? d.toISOString().slice(0, 10) : ''; });
    acc(IP, 'files', function () { return this.type === 'file' ? (this._files || Object.assign([], { item: function (i) { return this[i] || null; } })) : null; }, function (f) { this._files = f; });
    boolAttr(IP, 'multiple', 'multiple');
    acc(IP, 'indeterminate', function () { return !!this._ind; }, function (v) { this._ind = !!v; });
    strAttr(IP, 'min', 'min'); strAttr(IP, 'max', 'max'); strAttr(IP, 'step', 'step'); strAttr(IP, 'pattern', 'pattern'); strAttr(IP, 'accept', 'accept'); strAttr(IP, 'autocomplete', 'autocomplete');
    def(IP, 'stepUp', function (n) { this.valueAsNumber = (this.valueAsNumber || 0) + (+(this.step) || 1) * (n === undefined ? 1 : n); });
    def(IP, 'stepDown', function (n) { this.valueAsNumber = (this.valueAsNumber || 0) - (+(this.step) || 1) * (n === undefined ? 1 : n); });
    def(IP, 'showPicker', function () {});
  }
  var FP = P('HTMLFormElement');
  if (FP) {
    Object.defineProperty(FP, 'checkValidity', { writable: true, configurable: true, value: function () { var ok = true; this.querySelectorAll('input,select,textarea').forEach(function (e) { if (e.checkValidity && !e.checkValidity()) ok = false; }); return ok; } });
    Object.defineProperty(FP, 'reportValidity', { writable: true, configurable: true, value: function () { return this.checkValidity(); } });
    def(FP, 'requestSubmit', function (sub) {
      if (!this.hasAttribute('novalidate') && !this.checkValidity()) return;
      var e = typeof SubmitEvent === 'function' ? new SubmitEvent('submit', { bubbles: true, cancelable: true, submitter: sub || null }) : new Event('submit', { bubbles: true, cancelable: true });
      if (this.dispatchEvent(e)) this.submit();
    });
    acc(FP, 'elements', function () { var l = this.querySelectorAll('input,select,textarea,button,fieldset,output,object'); var a = Array.prototype.slice.call(l); a.namedItem = function (n) { for (var i = 0; i < a.length; i++) if (a[i].name === n || a[i].id === n) return a[i]; return null; }; a.forEach(function (e) { if (e.name && !(e.name in a)) a[e.name] = e; }); return a; });
    acc(FP, 'length', function () { return this.elements.length; });
    strAttr(FP, 'method', 'method'); strAttr(FP, 'enctype', 'enctype'); strAttr(FP, 'target', 'target');
    acc(FP, 'action', function () { var a = this.getAttribute('action'); try { return new URL(a === null ? '' : a, document.baseURI || location.href).href; } catch (e) { return location.href; } }, function (v) { this.setAttribute('action', v); });
  }
  var SP2 = P('HTMLSelectElement');
  if (SP2) {
    acc(SP2, 'options', function () { var a = Array.prototype.slice.call(this.querySelectorAll('option')); var sel = this; a.add = function (o, b) { sel.add(o, b); }; a.remove = function (i) { sel.remove(i); }; a.item = function (i) { return a[i] || null; }; a.namedItem = function (n) { return a.filter(function (o) { return o.id === n || o.getAttribute('name') === n; })[0] || null; }; Object.defineProperty(a, 'selectedIndex', { get: function () { return sel.selectedIndex; } }); return a; });
    acc(SP2, 'selectedOptions', function () { return Array.prototype.filter.call(this.querySelectorAll('option'), function (o) { return o.selected; }); });
    def(SP2, 'add', function (o, before) { var ref = typeof before === 'number' ? this.options[before] : before; if (ref) ref.parentNode.insertBefore(o, ref); else this.appendChild(o); });
    def(SP2, 'item', function (i) { return this.options[i] || null; });
    acc(SP2, 'length', function () { return this.querySelectorAll('option').length; });
    boolAttr(SP2, 'multiple', 'multiple');
  }
  var OP = P('HTMLOptionElement');
  if (OP) {
    acc(OP, 'index', function () { var s = this.closest && this.closest('select'); return s ? Array.prototype.indexOf.call(s.querySelectorAll('option'), this) : 0; });
    acc(OP, 'label', function () { return this.getAttribute('label') || this.textContent; }, function (v) { this.setAttribute('label', v); });
    boolAttr(OP, 'defaultSelected', 'selected');
    acc(OP, 'selected', function () {
      var s = this.closest && this.closest('select');
      if (s && !s.multiple) return s.value === this.value && Array.prototype.filter.call(s.querySelectorAll('option'), function (o) { return o.value === s.value; })[0] === this;
      return this.hasAttribute('selected');
    }, function (v) {
      var s = this.closest && this.closest('select');
      if (v && s && !s.multiple) { s.querySelectorAll('option').forEach(function (o) { o.removeAttribute('selected'); }); s.value = this.value; }
      if (v) this.setAttribute('selected', ''); else this.removeAttribute('selected');
    });
  }
  if (typeof g.Option === 'undefined') {
    var Opt = function Option(text, value, defSel, sel) {
      var o = document.createElement('option');
      if (text !== undefined) o.textContent = String(text);
      if (value !== undefined) o.setAttribute('value', String(value));
      if (defSel) o.setAttribute('selected', '');
      if (sel) o.selected = true;
      return o;
    };
    Opt.prototype = P('HTMLOptionElement') || EP;
    ctor('Option', Opt);
  }
  var IMG = P('HTMLImageElement');
  if (IMG) {
    acc(IMG, 'complete', function () { return true; });
    acc(IMG, 'currentSrc', function () { return this.src; });
    strAttr(IMG, 'alt', 'alt'); strAttr(IMG, 'srcset', 'srcset'); strAttr(IMG, 'sizes', 'sizes'); strAttr(IMG, 'loading', 'loading'); strAttr(IMG, 'decoding', 'decoding');
    acc(IMG, 'crossOrigin', function () { return this.getAttribute('crossorigin'); }, function (v) { if (v === null) this.removeAttribute('crossorigin'); else this.setAttribute('crossorigin', v); });
    def(IMG, 'decode', function () { return Promise.resolve(); });
  }
}).call(this); } catch (e) { try { console.error('[merOS uyumluluk paketi] bolum hatasi: ' + (e && e.stack || e)); } catch (x) {} } })();
// ---------------- FormData, File, FileReader, DOMParser, XMLSerializer ----------------
(function () { try { (function () {
  'use strict';
  var NATIVE_ON = (function () { try { var t = new EventTarget(), n = 0; t.onmerx = function () { n++; }; t.dispatchEvent(new Event('merx')); return n > 0; } catch (e) { return false; } })();   // yerel dispatchEvent on<olay>'i kendisi cagiriyor mu
  var g = globalThis;
  function ctor(name, fn) { if (typeof g[name] === 'undefined') Object.defineProperty(g, name, { value: fn, writable: true, configurable: true }); return g[name]; }
  var hasBlob = typeof Blob === 'function';
  // File
  if (hasBlob && typeof g.File === 'undefined') {
    var F = function File(bits, name, opts) {
      if (!(this instanceof F) && new.target === undefined) throw new TypeError("Failed to construct 'File': Please use the 'new' operator");
      var b = new Blob(bits || [], opts || {});
      Object.setPrototypeOf(b, F.prototype);
      b.name = String(name);
      b.lastModified = opts && opts.lastModified !== undefined ? +opts.lastModified : Date.now();
      b.webkitRelativePath = '';
      return b;
    };
    F.prototype = Object.create(Blob.prototype, { constructor: { value: F, writable: true, configurable: true } });
    Object.defineProperty(F.prototype, Symbol.toStringTag, { value: 'File', configurable: true });
    ctor('File', F);
  }
  // FileReader
  if (hasBlob && typeof g.FileReader === 'undefined') {
    var FR = function FileReader() {
      var t = new EventTarget(); Object.setPrototypeOf(t, FR.prototype);
      t.readyState = 0; t.result = null; t.error = null;
      ['onload', 'onloadstart', 'onloadend', 'onprogress', 'onerror', 'onabort'].forEach(function (k) { t[k] = null; });
      return t;
    };
    FR.prototype = Object.create(EventTarget.prototype, { constructor: { value: FR, writable: true, configurable: true } });
    FR.EMPTY = 0; FR.LOADING = 1; FR.DONE = 2;
    function fire(r, type) { var e = typeof ProgressEvent === 'function' ? new ProgressEvent(type) : new Event(type); r.dispatchEvent(e); if (!NATIVE_ON && typeof r['on' + type] === 'function') r['on' + type](e); }
    function run(r, blob, conv) {
      r.readyState = 1; r._abort = false;
      fire(r, 'loadstart');
      blob.arrayBuffer().then(function (buf) {
        if (r._abort) return;
        r.result = conv(buf); r.readyState = 2;
        fire(r, 'load'); fire(r, 'loadend');
      }, function (err) { r.error = err; r.readyState = 2; fire(r, 'error'); fire(r, 'loadend'); });
    }
    FR.prototype.readAsArrayBuffer = function (b) { run(this, b, function (buf) { return buf; }); };
    FR.prototype.readAsText = function (b, enc) { run(this, b, function (buf) { return new TextDecoder(enc || 'utf-8').decode(buf); }); };
    FR.prototype.readAsBinaryString = function (b) { run(this, b, function (buf) { var u = new Uint8Array(buf), s = ''; for (var i = 0; i < u.length; i++) s += String.fromCharCode(u[i]); return s; }); };
    FR.prototype.readAsDataURL = function (b) {
      var type = b.type || 'application/octet-stream';
      run(this, b, function (buf) { var u = new Uint8Array(buf), s = ''; for (var i = 0; i < u.length; i += 8192) s += String.fromCharCode.apply(null, u.subarray(i, i + 8192)); return 'data:' + type + ';base64,' + btoa(s); });
    };
    FR.prototype.abort = function () { this._abort = true; this.readyState = 2; fire(this, 'abort'); fire(this, 'loadend'); };
    ctor('FileReader', FR);
  }
  // FormData
  if (typeof g.FormData === 'undefined') {
    var FD = function FormData(form, submitter) {
      if (!(this instanceof FD)) throw new TypeError("Failed to construct 'FormData': Please use the 'new' operator");
      Object.defineProperty(this, '_e', { value: [], writable: true });
      if (form) {
        if (typeof form.querySelectorAll !== 'function') throw new TypeError("Failed to construct 'FormData': parameter 1 is not of type 'HTMLFormElement'.");
        var self = this;
        form.querySelectorAll('input,select,textarea,button').forEach(function (el) {
          var name = el.getAttribute('name');
          if (!name || el.disabled || (el.closest && el.closest('fieldset[disabled]'))) return;
          var tag = el.localName, type = (el.getAttribute('type') || '').toLowerCase();
          if (tag === 'button' || type === 'submit' || type === 'button' || type === 'reset' || type === 'image') { if (el !== submitter) return; }
          if ((type === 'checkbox' || type === 'radio') && !el.checked) return;
          if (type === 'file') { var fl = el.files || []; if (!fl.length && typeof File === 'function') self.append(name, new File([], '', { type: 'application/octet-stream' })); for (var i = 0; i < fl.length; i++) self.append(name, fl[i]); return; }
          if (tag === 'select') {
            var opts = el.querySelectorAll('option'), any = false;
            opts.forEach(function (o) { if (o.selected) { self.append(name, o.value); any = true; } });
            if (!any && !el.multiple && opts.length) self.append(name, opts[0].value);
            return;
          }
          self.append(name, (type === 'checkbox' || type === 'radio') && !el.hasAttribute('value') ? 'on' : el.value);
        });
      }
    };
    function norm(v, fn) {
      if (hasBlob && v instanceof Blob) { if (typeof File === 'function' && !(v instanceof File)) return new File([v], fn === undefined ? 'blob' : fn, { type: v.type }); if (fn !== undefined && typeof File === 'function') return new File([v], fn, { type: v.type }); return v; }
      return String(v);
    }
    FD.prototype.append = function (n, v, fn) { this._e.push([String(n), norm(v, fn)]); };
    FD.prototype.set = function (n, v, fn) { n = String(n); var e = this._e, i = 0, done = false; var nv = norm(v, fn); this._e = e.filter(function (x) { if (x[0] !== n) return true; if (!done) { x[1] = nv; done = true; return true; } return false; }); if (!done) this._e.push([n, nv]); };
    FD.prototype.get = function (n) { n = String(n); for (var i = 0; i < this._e.length; i++) if (this._e[i][0] === n) return this._e[i][1]; return null; };
    FD.prototype.getAll = function (n) { n = String(n); return this._e.filter(function (x) { return x[0] === n; }).map(function (x) { return x[1]; }); };
    FD.prototype.has = function (n) { n = String(n); return this._e.some(function (x) { return x[0] === n; }); };
    FD.prototype['delete'] = function (n) { n = String(n); this._e = this._e.filter(function (x) { return x[0] !== n; }); };
    FD.prototype.entries = function () { return this._e.map(function (x) { return [x[0], x[1]]; })[Symbol.iterator](); };
    FD.prototype.keys = function () { return this._e.map(function (x) { return x[0]; })[Symbol.iterator](); };
    FD.prototype.values = function () { return this._e.map(function (x) { return x[1]; })[Symbol.iterator](); };
    FD.prototype.forEach = function (cb, t) { var self = this; this._e.slice().forEach(function (x) { cb.call(t, x[1], x[0], self); }); };
    FD.prototype[Symbol.iterator] = FD.prototype.entries;
    Object.defineProperty(FD.prototype, Symbol.toStringTag, { value: 'FormData', configurable: true });
    // fetch / XHR icin cok parcali govde (yerel taraf \x02multipart'i cagirir)
    Object.defineProperty(FD.prototype, '\u0002multipart', { value: function () {
      var b = '----merOSFormBoundary' + Math.random().toString(36).slice(2) + Date.now().toString(36), parts = [];
      function esc(s) { return String(s).replace(/\r/g, '%0D').replace(/\n/g, '%0A').replace(/"/g, '%22'); }
      this._e.forEach(function (x) {
        if (hasBlob && x[1] instanceof Blob) {
          parts.push('--' + b + '\r\nContent-Disposition: form-data; name="' + esc(x[0]) + '"; filename="' + esc(x[1].name || 'blob') + '"\r\nContent-Type: ' + (x[1].type || 'application/octet-stream') + '\r\n\r\n', x[1], '\r\n');
        } else {
          parts.push('--' + b + '\r\nContent-Disposition: form-data; name="' + esc(x[0]) + '"\r\n\r\n' + String(x[1]).replace(/\r?\n|\r/g, '\r\n') + '\r\n');
        }
      });
      parts.push('--' + b + '--\r\n');
      return { blob: new Blob(parts), type: 'multipart/form-data; boundary=' + b };
    } });
    ctor('FormData', FD);
  }
  // DOMParser / XMLSerializer
  if (typeof g.DOMParser === 'undefined' && g.document && document.implementation) {
    var DPr = function DOMParser() {};
    DPr.prototype.parseFromString = function (str, type) {
      type = String(type || 'text/html').toLowerCase();
      var d = document.implementation.createHTMLDocument('');
      var s = String(str), html = d.documentElement;
      if (type === 'text/html') {
        var m = /<html[\s>]/i.test(s);
        if (m) { s = s.replace(/^[\s\S]*?<html[^>]*>/i, '').replace(/<\/html>[\s\S]*$/i, ''); }
        var hm = /<head[^>]*>([\s\S]*?)<\/head>/i.exec(s);
        var bm = /<body[^>]*>([\s\S]*?)(<\/body>|$)/i.exec(s);
        if (hm || bm) { d.head.innerHTML = hm ? hm[1] : ''; d.body.innerHTML = bm ? bm[1] : s.replace(/<head[^>]*>[\s\S]*?<\/head>/i, ''); }
        else d.body.innerHTML = s;
        var tm = d.querySelector('title'); if (tm) try { d.title = tm.textContent; } catch (e) {}
        return d;
      }
      // XML / SVG: HTML ayristirici ile yaklasik; kok oge documentElement olarak sunulur
      s = s.replace(/^\s*<\?xml[^>]*\?>/, '').replace(/<!DOCTYPE[^>]*>/i, '');
      var holder = d.createElement('div');
      holder.innerHTML = s;
      var root = holder.firstElementChild;
      while (html.firstChild) html.removeChild(html.firstChild);
      if (root) {
        Object.defineProperty(d, 'documentElement', { value: root, configurable: true });
        d.appendChild ? (function () { try { d.removeChild(html); d.appendChild(root); } catch (e) { html.appendChild(root); } })() : html.appendChild(root);
      } else {
        var pe = d.createElement('parsererror'); pe.textContent = 'XML Parsing Error'; html.appendChild(pe);
        Object.defineProperty(d, 'documentElement', { value: pe, configurable: true });
      }
      Object.defineProperty(d, 'contentType', { value: type, configurable: true });
      return d;
    };
    ctor('DOMParser', DPr);
  }
  if (typeof g.XMLSerializer === 'undefined') {
    var XS = function XMLSerializer() {};
    XS.prototype.serializeToString = function (n) {
      if (!n) return '';
      if (n.nodeType === 9) return n.documentElement ? n.documentElement.outerHTML : '';
      if (n.nodeType === 11) { var s = ''; n.childNodes.forEach(function (c) { s += XS.prototype.serializeToString(c); }); return s; }
      if (n.nodeType === 3) return String(n.textContent).replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;');
      if (n.nodeType === 8) return '<!--' + n.textContent + '-->';
      var h = n.outerHTML || '';
      if (n.localName === 'svg' && !/^<svg[^>]*\sxmlns=/.test(h)) h = h.replace(/^<svg/, '<svg xmlns="http://www.w3.org/2000/svg"');
      return h;
    };
    ctor('XMLSerializer', XS);
  }
  if (g.document && document.implementation) {
    var impl = document.implementation;
    if (!impl.createDocumentType) impl.createDocumentType = function (q, p, s) { return { nodeType: 10, name: String(q), publicId: String(p || ''), systemId: String(s || ''), nodeName: String(q) }; };
    if (!impl.createDocument) impl.createDocument = function (ns, q) {
      var d = impl.createHTMLDocument('');
      var h = d.documentElement;
      while (h.firstChild) h.removeChild(h.firstChild);
      if (q) { var el = d.createElement(String(q)); try { d.removeChild(h); d.appendChild(el); } catch (e) { h.appendChild(el); } try { Object.defineProperty(d, 'documentElement', { value: el, configurable: true }); } catch (e) {} }
      return d;
    };
    var origImpl = Object.getOwnPropertyDescriptor(Object.getPrototypeOf(document), 'implementation');
    if (origImpl && origImpl.get) Object.defineProperty(document, 'implementation', { value: impl, configurable: true });
  }
}).call(this); } catch (e) { try { console.error('[merOS uyumluluk paketi] bolum hatasi: ' + (e && e.stack || e)); } catch (x) {} } })();
// ---------------- navigator, ag yer tutuculari, cesitli globaller ----------------
(function () { try { (function () {
  'use strict';
  var NATIVE_ON = (function () { try { var t = new EventTarget(), n = 0; t.onmerx = function () { n++; }; t.dispatchEvent(new Event('merx')); return n > 0; } catch (e) { return false; } })();   // yerel dispatchEvent on<olay>'i kendisi cagiriyor mu
  var g = globalThis;
  function def(o, k, v) { if (o && !(k in o)) Object.defineProperty(o, k, { value: v, writable: true, configurable: true }); }
  function ctor(name, fn) { if (typeof g[name] === 'undefined') Object.defineProperty(g, name, { value: fn, writable: true, configurable: true }); return g[name]; }
  function et(proto) { var t = new EventTarget(); if (proto) Object.setPrototypeOf(t, proto); return t; }
  var nav = g.navigator;
  if (nav) {
    var cv = (/Chrome\/(\d+)/.exec(nav.userAgent || '') || [0, '130'])[1];
    def(nav, 'userAgentData', {
      brands: [{ brand: 'Chromium', version: cv }, { brand: 'Not?A_Brand', version: '99' }], mobile: false, platform: 'Windows',
      getHighEntropyValues: function (h) { return Promise.resolve({ brands: this.brands, mobile: false, platform: 'Windows', platformVersion: '15.0.0', architecture: 'x86', bitness: '64', model: '', uaFullVersion: cv + '.0.0.0', fullVersionList: this.brands }); },
      toJSON: function () { return { brands: this.brands, mobile: false, platform: 'Windows' }; }
    });
    if (!('connection' in nav)) { var c = et(); c.effectiveType = '4g'; c.downlink = 10; c.rtt = 50; c.saveData = false; c.type = 'wifi'; def(nav, 'connection', c); }
    def(nav, 'permissions', { query: function (d) { var s = et(); s.state = d && (d.name === 'notifications' || d.name === 'geolocation' || d.name === 'camera' || d.name === 'microphone') ? 'prompt' : 'granted'; s.name = d && d.name; s.onchange = null; return Promise.resolve(s); } });
    def(nav, 'mediaDevices', (function () { var m = et(); m.enumerateDevices = function () { return Promise.resolve([]); }; m.getUserMedia = function () { return Promise.reject(new DOMException('Permission denied', 'NotAllowedError')); }; m.getDisplayMedia = m.getUserMedia; m.getSupportedConstraints = function () { return {}; }; return m; })());
    def(nav, 'getGamepads', function () { return []; });
    def(nav, 'vibrate', function () { return false; });
    def(nav, 'share', function () { return Promise.reject(new DOMException('Share canceled', 'AbortError')); });
    def(nav, 'canShare', function () { return false; });
    def(nav, 'deviceMemory', 8);
    def(nav, 'pdfViewerEnabled', false);
    def(nav, 'webdriver', false);
    def(nav, 'doNotTrack', '1');
    def(nav, 'globalPrivacyControl', true);
    def(nav, 'locks', { request: function (name, a, b) { var fn = typeof a === 'function' ? a : b; return Promise.resolve().then(function () { return fn({ name: name, mode: 'exclusive' }); }); }, query: function () { return Promise.resolve({ held: [], pending: [] }); } });
    def(nav, 'storage', { estimate: function () { return Promise.resolve({ quota: 1073741824, usage: 0 }); }, persist: function () { return Promise.resolve(false); }, persisted: function () { return Promise.resolve(false); } });
    def(nav, 'scheduling', { isInputPending: function () { return false; } });
  }
  // Ag baglantisi gerektiren API'ler: hata ile kapanan yer tutucular (betik ReferenceError ile cokmesin)
  function failingSocket(name, extra) {
    var C = function (url) {
      if (!new.target) throw new TypeError("Failed to construct '" + name + "': Please use the 'new' operator");
      var s = et(C.prototype);
      s.url = String(url); s.readyState = 0; s.bufferedAmount = 0; s.protocol = ''; s.extensions = ''; s.binaryType = 'blob'; s.withCredentials = false;
      ['onopen', 'onmessage', 'onerror', 'onclose'].forEach(function (k) { s[k] = null; });
      setTimeout(function () {
        if (s.readyState === 3) return;
        s.readyState = 3;
        var e = new Event('error'); s.dispatchEvent(e); if (!NATIVE_ON && typeof s.onerror === 'function') s.onerror(e);
        if (extra === 'ws') { var c = new Event('close'); c.code = 1006; c.reason = ''; c.wasClean = false; s.dispatchEvent(c); if (!NATIVE_ON && typeof s.onclose === 'function') s.onclose(c); }
      }, 0);
      return s;
    };
    C.prototype = Object.create(EventTarget.prototype, { constructor: { value: C, writable: true, configurable: true } });
    C.prototype.close = function () { this.readyState = 3; };
    C.prototype.send = function () { if (this.readyState !== 1) throw new DOMException("Failed to execute 'send': Still in CONNECTING state.", 'InvalidStateError'); };
    C.CONNECTING = 0; C.OPEN = 1; C.CLOSING = 2; C.CLOSED = 3;
    if (extra !== 'ws') { C.CONNECTING = 0; C.OPEN = 1; C.CLOSED = 2; }
    Object.defineProperty(C, 'name', { value: name });
    return C;
  }
  // WebSocket: yerel kopru varsa gercek baglanti (WinHTTP), yoksa hata ile kapanan yer tutucu
  (function () {
    var wsOpen = g['\u0002wsOpen'], wsSend = g['\u0002wsSend'], wsClose = g['\u0002wsClose'], wsAbort = g['\u0002wsAbort'];
    if (typeof wsOpen !== 'function') { ctor('WebSocket', failingSocket('WebSocket', 'ws')); return; }
    var ST = new WeakMap();
    function dex(msg, name) { return typeof DOMException === 'function' ? new DOMException(msg, name) : new Error(name + ': ' + msg); }
    function u8len(s) { var n = 0; for (var i = 0; i < s.length; i++) { var c = s.charCodeAt(i); n += c < 0x80 ? 1 : c < 0x800 ? 2 : (c >= 0xD800 && c < 0xDC00) ? (i++, 4) : 3; } return n; }
    function sizeOf(d) { return typeof d === 'string' ? u8len(d) : d && (d.byteLength != null ? d.byteLength : d.size != null ? d.size : 0) || 0; }
    function fireW(w, e) { w.dispatchEvent(e); if (!NATIVE_ON && typeof w['on' + e.type] === 'function') { try { w['on' + e.type](e); } catch (x) { console.error(x); } } }
    var TOKEN = /^[!#$%&'*+\-.^_`|~0-9A-Za-z]+$/;
    var WS = function WebSocket(url, protocols) {
      if (!new.target) throw new TypeError("Failed to construct 'WebSocket': Please use the 'new' operator, this DOM object constructor cannot be called as a function.");
      if (arguments.length < 1) throw new TypeError("Failed to construct 'WebSocket': 1 argument required, but only 0 present.");
      var raw = String(url), u;
      // URL ayristiricisi ws/wss'yi ozel sema olarak tanimiyor: http(s) uzerinden ayristir
      try { u = new URL(raw.replace(/^\s*ws(s?):/i, 'http$1:'), (g.document && document.baseURI) || (g.location && g.location.href)); }
      catch (e) { throw dex("Failed to construct 'WebSocket': The URL '" + raw + "' is invalid.", 'SyntaxError'); }
      var href = u.href.replace(/^http(s?):/i, 'ws$1:');
      var scheme = href.slice(0, href.indexOf(':') + 1).toLowerCase();
      if (scheme !== 'ws:' && scheme !== 'wss:') throw dex("Failed to construct 'WebSocket': The URL's scheme must be either 'http', 'https', 'ws', or 'wss'. '" + u.protocol + "' is not allowed.", 'SyntaxError');
      if (u.hash) href = href.slice(0, href.indexOf('#'));
      if (u.hash) throw dex("Failed to construct 'WebSocket': The URL contains a fragment identifier ('" + u.hash + "'). Fragment identifiers are not allowed in WebSocket URLs.", 'SyntaxError');
      if (scheme === 'ws:' && g.location && g.location.protocol === 'https:' && !/^(localhost|127\.0\.0\.1|\[::1\])$/.test(u.hostname))
        throw dex("Failed to construct 'WebSocket': An insecure WebSocket connection may not be initiated from a page loaded over HTTPS.", 'SecurityError');
      var list = protocols === undefined ? [] : (typeof protocols === 'object' && protocols !== null && typeof protocols[Symbol.iterator] === 'function') ? Array.from(protocols, String) : [String(protocols)];
      for (var i = 0; i < list.length; i++) {
        if (!TOKEN.test(list[i]) || list.indexOf(list[i]) !== i)
          throw dex("Failed to construct 'WebSocket': The subprotocol '" + list[i] + "' is invalid.", 'SyntaxError');
      }
      var w = new EventTarget(); Object.setPrototypeOf(w, new.target.prototype);
      ['onopen', 'onmessage', 'onerror', 'onclose'].forEach(function (k) { w[k] = null; });
      var st = { url: href, readyState: 0, bufferedAmount: 0, protocol: '', extensions: '', binaryType: 'blob', id: 0, origin: u.origin || '' };
      ST.set(w, st);
      st.id = wsOpen(w, href, list.join(', '));
      if (!st.id) setTimeout(function () { w['\u0002ev']('error'); w['\u0002ev']('close', 1006, '', false); }, 0);
      return w;
    };
    var P = WS.prototype = Object.create(EventTarget.prototype, { constructor: { value: WS, writable: true, configurable: true } });
    ['url', 'readyState', 'bufferedAmount', 'protocol', 'extensions'].forEach(function (k) {
      Object.defineProperty(P, k, { get: function () { var s = ST.get(this); return s ? s[k] : undefined; }, configurable: true, enumerable: true });
    });
    Object.defineProperty(P, 'binaryType', {
      get: function () { var s = ST.get(this); return s ? s.binaryType : undefined; },
      set: function (v) { var s = ST.get(this); if (s && (v === 'blob' || v === 'arraybuffer')) s.binaryType = v; },
      configurable: true, enumerable: true
    });
    P.send = function (data) {
      var s = ST.get(this);
      if (!s) throw new TypeError('Illegal invocation');
      if (s.readyState === 0) throw dex("Failed to execute 'send' on 'WebSocket': Still in CONNECTING state.", 'InvalidStateError');
      if (s.readyState !== 1) { s.bufferedAmount += sizeOf(data); return; }
      if (typeof data !== 'string' && !(data instanceof ArrayBuffer) && !ArrayBuffer.isView(data) && !(g.Blob && data instanceof Blob)) data = String(data);
      wsSend(s.id, data);
    };
    P.close = function (code, reason) {
      var s = ST.get(this);
      if (!s) throw new TypeError('Illegal invocation');
      if (code !== undefined) {
        code = Number(code) | 0;
        if (code !== 1000 && (code < 3000 || code > 4999)) throw dex("Failed to execute 'close' on 'WebSocket': The close code must be either 1000, or between 3000 and 4999. " + code + ' is neither.', 'InvalidAccessError');
      }
      reason = reason === undefined ? '' : String(reason);
      if (u8len(reason) > 123) throw dex("Failed to execute 'close' on 'WebSocket': The close reason must not be greater than 123 UTF-8 bytes.", 'SyntaxError');
      if (s.readyState >= 2) return;
      var self = this, wasOpen = s.readyState === 1;
      s.readyState = 2;
      wsClose(s.id, code === undefined ? 1000 : code, reason);
      // karsi taraf kapatma cercevesini yanitlamazsa 5 sn sonra baglantiyi kes
      if (wasOpen) setTimeout(function () { if (s.readyState !== 3) { wsAbort(s.id); self['\u0002ev']('close', 1006, '', false); } }, 5000);
    };
    Object.defineProperty(P, '\u0002ev', {
      value: function (type, a, b, c) {
        var s = ST.get(this);
        if (!s || s.readyState === 3) return;
        try {
          if (type === 'open') {
            if (s.readyState !== 0) return;
            s.readyState = 1; s.protocol = a || '';
            fireW(this, new Event('open'));
          } else if (type === 'message') {
            if (s.readyState !== 1) return;
            var data = typeof a === 'string' ? a : (s.binaryType === 'arraybuffer' ? a : new Blob([a]));
            var e;
            try { e = new MessageEvent('message', { data: data, origin: s.origin }); } catch (x) { e = new Event('message'); }
            if (e.data !== data) { try { Object.defineProperty(e, 'data', { value: data }); } catch (x) {} }
            if (e.origin !== s.origin) { try { Object.defineProperty(e, 'origin', { value: s.origin }); } catch (x) {} }
            fireW(this, e);
          } else if (type === 'error') {
            fireW(this, new Event('error'));
          } else if (type === 'close') {
            s.readyState = 3;
            var ce;
            try { ce = new CloseEvent('close', { code: a, reason: b || '', wasClean: !!c }); } catch (x) { ce = new Event('close'); ce.code = a; ce.reason = b || ''; ce.wasClean = !!c; }
            fireW(this, ce);
          }
        } catch (x) { console.error(x); }
      },
      configurable: true
    });
    WS.CONNECTING = P.CONNECTING = 0; WS.OPEN = P.OPEN = 1; WS.CLOSING = P.CLOSING = 2; WS.CLOSED = P.CLOSED = 3;
    Object.defineProperty(P, Symbol.toStringTag, { value: 'WebSocket', configurable: true });
    ctor('WebSocket', WS);
  })();
  ctor('EventSource', failingSocket('EventSource', 'es'));
  // Gorsel alan (visualViewport)
  if (typeof g.visualViewport === 'undefined') {
    var vv = et();
    Object.defineProperties(vv, {
      width: { get: function () { return g.innerWidth; } }, height: { get: function () { return g.innerHeight; } },
      offsetLeft: { value: 0 }, offsetTop: { value: 0 }, pageLeft: { get: function () { return g.scrollX || 0; } }, pageTop: { get: function () { return g.scrollY || 0; } }, scale: { value: 1 }
    });
    vv.onresize = null; vv.onscroll = null;
    ctor('visualViewport', vv);
  }
  // Ilkel kurucular (instanceof kontrolleri icin)
  if (g.document) {
    try { if (typeof g.CSSStyleDeclaration === 'undefined') { var sp = Object.getPrototypeOf(document.createElement('div').style); var CSD = function CSSStyleDeclaration() { throw new TypeError('Illegal constructor'); }; CSD.prototype = sp; ctor('CSSStyleDeclaration', CSD); } } catch (e) {}
    try { if (typeof g.TreeWalker === 'undefined' && document.createTreeWalker) { var tw = document.createTreeWalker(document); var TW = function TreeWalker() { throw new TypeError('Illegal constructor'); }; TW.prototype = Object.getPrototypeOf(tw); ctor('TreeWalker', TW); } } catch (e) {}
    try { if (typeof g.NodeIterator === 'undefined' && document.createNodeIterator) { var ni = document.createNodeIterator(document); var NI = function NodeIterator() { throw new TypeError('Illegal constructor'); }; NI.prototype = Object.getPrototypeOf(ni); ctor('NodeIterator', NI); } } catch (e) {}
    if (typeof document.startViewTransition !== 'function') {
      def(document, 'startViewTransition', function (cb) {
        var p = Promise.resolve().then(function () { return typeof cb === 'function' ? cb() : (cb && cb.update ? cb.update() : undefined); });
        return { updateCallbackDone: p, ready: p, finished: p, skipTransition: function () {}, types: new Set() };
      });
    }
  }
  if (typeof g.Notification === 'undefined') {
    var N = function Notification() { throw new TypeError('Notifications are disabled in merOS Shield'); };
    N.permission = 'denied';
    N.requestPermission = function (cb) { if (typeof cb === 'function') cb('denied'); return Promise.resolve('denied'); };
    ctor('Notification', N);
  }
  def(g, 'trustedTypes', { createPolicy: function (n, r) { return { name: n, createHTML: function (s) { return r && r.createHTML ? r.createHTML(s) : s; }, createScript: function (s) { return r && r.createScript ? r.createScript(s) : s; }, createScriptURL: function (s) { return r && r.createScriptURL ? r.createScriptURL(s) : s; } }; },
    isHTML: function () { return false; }, isScript: function () { return false; }, isScriptURL: function () { return false; }, emptyHTML: '', emptyScript: '', defaultPolicy: null, getAttributeType: function () { return null; } });
  if (typeof g.SharedArrayBuffer === 'undefined') { /* yalitilmis koken olmadan tarayicilarda da yoktur */ }
}).call(this); } catch (e) { try { console.error('[merOS uyumluluk paketi] bolum hatasi: ' + (e && e.stack || e)); } catch (x) {} } })();
// ---------------- IndexedDB (bellek ici; sekme omru boyunca) ----------------
(function () { try { (function () {
  'use strict';
  var NATIVE_ON = (function () { try { var t = new EventTarget(), n = 0; t.onmerx = function () { n++; }; t.dispatchEvent(new Event('merx')); return n > 0; } catch (e) { return false; } })();   // yerel dispatchEvent on<olay>'i kendisi cagiriyor mu
  var g = globalThis;
  if (typeof g.indexedDB !== 'undefined') return;
  function ctor(name, fn) { if (typeof g[name] === 'undefined') Object.defineProperty(g, name, { value: fn, writable: true, configurable: true }); return g[name]; }
  function later(fn) { setTimeout(fn, 0); }
  function domErr(name, msg) { return typeof DOMException === 'function' ? new DOMException(msg || name, name) : Object.assign(new Error(msg || name), { name: name }); }
  function clone(v) { try { return typeof structuredClone === 'function' ? structuredClone(v) : JSON.parse(JSON.stringify(v)); } catch (e) { throw domErr('DataCloneError', String(e && e.message || e)); } }
  // anahtar karsilastirma (sayi < tarih < dize < ikili < dizi)
  function ktype(k) { return typeof k === 'number' ? 1 : k instanceof Date ? 2 : typeof k === 'string' ? 3 : (k instanceof ArrayBuffer || ArrayBuffer.isView(k)) ? 4 : Array.isArray(k) ? 5 : 0; }
  function validKey(k) { var t = ktype(k); if (!t || (t === 1 && isNaN(k)) || (t === 2 && isNaN(k.getTime()))) return false; if (t === 5) return k.every(validKey); return true; }
  function cmp(a, b) {
    var ta = ktype(a), tb = ktype(b);
    if (ta !== tb) return ta < tb ? -1 : 1;
    if (ta === 2) { a = a.getTime(); b = b.getTime(); }
    if (ta === 5) { for (var i = 0; i < Math.min(a.length, b.length); i++) { var c = cmp(a[i], b[i]); if (c) return c; } return a.length === b.length ? 0 : a.length < b.length ? -1 : 1; }
    if (ta === 4) { var ua = new Uint8Array(a.buffer || a), ub = new Uint8Array(b.buffer || b); for (var j = 0; j < Math.min(ua.length, ub.length); j++) if (ua[j] !== ub[j]) return ua[j] < ub[j] ? -1 : 1; return ua.length === ub.length ? 0 : ua.length < ub.length ? -1 : 1; }
    return a < b ? -1 : a > b ? 1 : 0;
  }
  function getPath(v, p) {
    if (Array.isArray(p)) return p.map(function (x) { return getPath(v, x); });
    if (p === '') return v;
    var parts = String(p).split('.'), o = v;
    for (var i = 0; i < parts.length; i++) { if (o == null) return undefined; o = o[parts[i]]; }
    return o;
  }
  function setPath(v, p, k) { var parts = String(p).split('.'), o = v; for (var i = 0; i < parts.length - 1; i++) { if (o[parts[i]] == null) o[parts[i]] = {}; o = o[parts[i]]; } o[parts[parts.length - 1]] = k; }
  // IDBKeyRange
  function KR(lower, upper, lo, uo) { this.lower = lower; this.upper = upper; this.lowerOpen = !!lo; this.upperOpen = !!uo; }
  KR.prototype.includes = function (k) {
    if (this.lower !== undefined) { var c = cmp(k, this.lower); if (c < 0 || (c === 0 && this.lowerOpen)) return false; }
    if (this.upper !== undefined) { var d = cmp(k, this.upper); if (d > 0 || (d === 0 && this.upperOpen)) return false; }
    return true;
  };
  KR.only = function (k) { return new KR(k, k, false, false); };
  KR.lowerBound = function (k, o) { return new KR(k, undefined, o, false); };
  KR.upperBound = function (k, o) { return new KR(undefined, k, false, o); };
  KR.bound = function (a, b, lo, uo) { if (cmp(a, b) > 0) throw domErr('DataError'); return new KR(a, b, lo, uo); };
  ctor('IDBKeyRange', KR);
  function toRange(q) { return q == null ? null : q instanceof KR ? q : KR.only(q); }
  // olay hedefi tabanli istek
  function Req(source, tx) { var r = new EventTarget(); Object.setPrototypeOf(r, Req.prototype); r.readyState = 'pending'; r.result = undefined; r.error = null; r.source = source || null; r.transaction = tx || null; r.onsuccess = r.onerror = null; return r; }
  Req.prototype = Object.create(EventTarget.prototype, { constructor: { value: Req, writable: true, configurable: true } });
  ctor('IDBRequest', Req);
  function fire(t, type, extra) {
    var e = new Event(type, { bubbles: type === 'error', cancelable: type === 'error' });
    if (extra) for (var k in extra) e[k] = extra[k];
    t.dispatchEvent(e);
    var h = t['on' + type];
    if (!NATIVE_ON && typeof h === 'function') h.call(t, e);
    return e;
  }
  function succeed(r, v) { r.readyState = 'done'; r.result = v; fire(r, 'success'); }
  function fail(r, err) { r.readyState = 'done'; r.error = err; var e = fire(r, 'error'); if (r.transaction && !e.defaultPrevented) r.transaction.abort(err); }
  var DBS = Object.create(null);   // ad -> { version, stores: { ad -> {keyPath, autoIncrement, next, recs:[[k,v]], indexes:{}} } }
  // nesne deposu verisi uzerinde islemler
  function sortedIndex(recs, k) { var lo = 0, hi = recs.length; while (lo < hi) { var m = (lo + hi) >> 1; if (cmp(recs[m][0], k) < 0) lo = m + 1; else hi = m; } return lo; }
  function Store(tx, name, meta) { this.transaction = tx; this.name = name; this._m = meta; this.keyPath = meta.keyPath === undefined ? null : meta.keyPath; this.autoIncrement = !!meta.autoIncrement; }
  Object.defineProperty(Store.prototype, 'indexNames', { get: function () { return domList(Object.keys(this._m.indexes)); } });
  function domList(a) { a = a.slice().sort(); a.contains = function (n) { return a.indexOf(n) >= 0; }; a.item = function (i) { return a[i] === undefined ? null : a[i]; }; return a; }
  Store.prototype._req = function (fn) {
    var tx = this.transaction, r = Req(this, tx);
    if (tx._done) throw domErr('TransactionInactiveError', 'The transaction has finished.');
    tx._pending++;
    later(function () {
      tx._pending--;
      if (tx._aborted) { r.readyState = 'done'; r.error = domErr('AbortError'); return tx._check(); }
      try { succeed(r, fn()); } catch (e) { fail(r, e); }
      tx._check();
    });
    return r;
  };
  Store.prototype._write = function (v, key, noOverwrite) {
    if (this.transaction.mode === 'readonly') throw domErr('ReadOnlyError', 'The transaction is read-only.');
    var m = this._m, self = this;
    v = clone(v);
    return this._req(function () {
      var k = key;
      if (m.keyPath != null) {
        if (key !== undefined) throw domErr('DataError', 'An object store that uses in-line keys cannot have a key argument.');
        k = getPath(v, m.keyPath);
        if (k === undefined && m.autoIncrement) { k = m.next++; setPath(v, m.keyPath, k); }
      } else if (k === undefined && m.autoIncrement) k = m.next++;
      if (!validKey(k)) throw domErr('DataError', 'Data provided to an operation does not meet requirements.');
      if (typeof k === 'number' && m.autoIncrement && k >= m.next) m.next = Math.floor(k) + 1;
      var i = sortedIndex(m.recs, k);
      var exists = i < m.recs.length && cmp(m.recs[i][0], k) === 0;
      if (exists && noOverwrite) throw domErr('ConstraintError', 'Key already exists in the object store.');
      for (var iname in m.indexes) {
        var ix = m.indexes[iname];
        if (!ix.unique) continue;
        var ik = getPath(v, ix.keyPath);
        if (ik !== undefined && m.recs.some(function (r) { return cmp(r[0], k) !== 0 && validKey(getPath(r[1], ix.keyPath)) && cmp(getPath(r[1], ix.keyPath), ik) === 0; })) throw domErr('ConstraintError', 'Unable to add key to index: at least one key does not satisfy the uniqueness requirements.');
      }
      if (exists) m.recs[i][1] = v; else m.recs.splice(i, 0, [k, v]);
      return k;
    });
  };
  Store.prototype.put = function (v, k) { return this._write(v, k, false); };
  Store.prototype.add = function (v, k) { return this._write(v, k, true); };
  Store.prototype._match = function (q) { var rg = toRange(q); return this._m.recs.filter(function (r) { return !rg || rg.includes(r[0]); }); };
  Store.prototype.get = function (q) { var self = this; return this._req(function () { var r = self._match(q)[0]; return r ? clone(r[1]) : undefined; }); };
  Store.prototype.getKey = function (q) { var self = this; return this._req(function () { var r = self._match(q)[0]; return r ? r[0] : undefined; }); };
  Store.prototype.getAll = function (q, n) { var self = this; return this._req(function () { return self._match(q).slice(0, n || undefined).map(function (r) { return clone(r[1]); }); }); };
  Store.prototype.getAllKeys = function (q, n) { var self = this; return this._req(function () { return self._match(q).slice(0, n || undefined).map(function (r) { return r[0]; }); }); };
  Store.prototype.count = function (q) { var self = this; return this._req(function () { return self._match(q).length; }); };
  Store.prototype['delete'] = function (q) {
    if (this.transaction.mode === 'readonly') throw domErr('ReadOnlyError', 'The transaction is read-only.');
    var m = this._m, rg = toRange(q);
    return this._req(function () { m.recs = m.recs.filter(function (r) { return !rg.includes(r[0]); }); return undefined; });
  };
  Store.prototype.clear = function () {
    if (this.transaction.mode === 'readonly') throw domErr('ReadOnlyError', 'The transaction is read-only.');
    var m = this._m; return this._req(function () { m.recs = []; return undefined; });
  };
  function openCursor(src, list, dir, keysOnly, primary) {
    var r = Req(src, src.transaction || src.objectStore.transaction), tx = r.transaction;
    if (dir === 'prev' || dir === 'prevunique') list = list.slice().reverse();
    var pos = -1;
    var cur = { source: src, direction: dir || 'next', key: undefined, primaryKey: undefined, value: undefined, request: r };
    function step() {
      tx._pending++;
      later(function () {
        tx._pending--;
        pos++;
        if (pos >= list.length) { succeed(r, null); return tx._check(); }
        cur.key = list[pos][0]; cur.primaryKey = list[pos][2] !== undefined ? list[pos][2] : list[pos][0];
        if (!keysOnly) cur.value = clone(list[pos][1]);
        succeed(r, cur);
        tx._check();
      });
    }
    cur['continue'] = function (k) { if (k !== undefined) { while (pos + 1 < list.length && cmp(list[pos + 1][0], k) < 0) pos++; } r.readyState = 'pending'; step(); };
    cur.advance = function (n) { pos += (n | 0) - 1; r.readyState = 'pending'; step(); };
    cur.update = function (v) { return (primary || src).put(src.keyPath != null || (primary && primary.keyPath != null) ? v : v, (primary || src).keyPath != null ? undefined : cur.primaryKey); };
    cur['delete'] = function () { return (primary || src)['delete'](cur.primaryKey); };
    step();
    return r;
  }
  Store.prototype.openCursor = function (q, dir) { return openCursor(this, this._match(q), dir, false); };
  Store.prototype.openKeyCursor = function (q, dir) { return openCursor(this, this._match(q), dir, true); };
  Store.prototype.createIndex = function (name, keyPath, opt) {
    var db = this.transaction.db;
    if (!db._upgrading) throw domErr('InvalidStateError', 'Indexes can only be created during a version change.');
    this._m.indexes[name] = { keyPath: keyPath, unique: !!(opt && opt.unique), multiEntry: !!(opt && opt.multiEntry) };
    return this.index(name);
  };
  Store.prototype.deleteIndex = function (name) { delete this._m.indexes[name]; };
  Store.prototype.index = function (name) {
    var ix = this._m.indexes[name];
    if (!ix) throw domErr('NotFoundError', "Index '" + name + "' not found");
    return new Index(this, name, ix);
  };
  ctor('IDBObjectStore', Store);
  function Index(store, name, ix) { this.objectStore = store; this.name = name; this.keyPath = ix.keyPath; this.unique = ix.unique; this.multiEntry = ix.multiEntry; this._ix = ix; }
  Index.prototype._entries = function (q) {
    var rg = toRange(q), ix = this._ix, out = [];
    this.objectStore._m.recs.forEach(function (r) {
      var k = getPath(r[1], ix.keyPath);
      var ks = ix.multiEntry && Array.isArray(k) ? k : [k];
      ks.forEach(function (kk) { if (validKey(kk) && (!rg || rg.includes(kk))) out.push([kk, r[1], r[0]]); });
    });
    out.sort(function (a, b) { return cmp(a[0], b[0]) || cmp(a[2], b[2]); });
    return out;
  };
  Index.prototype._req = function (fn) { return Store.prototype._req.call(this.objectStore, fn); };
  Index.prototype.get = function (q) { var s = this; return this._req(function () { var e = s._entries(q)[0]; return e ? clone(e[1]) : undefined; }); };
  Index.prototype.getKey = function (q) { var s = this; return this._req(function () { var e = s._entries(q)[0]; return e ? e[2] : undefined; }); };
  Index.prototype.getAll = function (q, n) { var s = this; return this._req(function () { return s._entries(q).slice(0, n || undefined).map(function (e) { return clone(e[1]); }); }); };
  Index.prototype.getAllKeys = function (q, n) { var s = this; return this._req(function () { return s._entries(q).slice(0, n || undefined).map(function (e) { return e[2]; }); }); };
  Index.prototype.count = function (q) { var s = this; return this._req(function () { return s._entries(q).length; }); };
  Index.prototype.openCursor = function (q, dir) { this.transaction = this.objectStore.transaction; return openCursor(this, this._entries(q), dir, false, this.objectStore); };
  Index.prototype.openKeyCursor = function (q, dir) { this.transaction = this.objectStore.transaction; return openCursor(this, this._entries(q), dir, true, this.objectStore); };
  ctor('IDBIndex', Index);
  // islem (transaction)
  function Tx(db, names, mode) {
    var t = new EventTarget(); Object.setPrototypeOf(t, Tx.prototype);
    t.db = db; t.mode = mode || 'readonly'; t.error = null; t.durability = 'default';
    t.objectStoreNames = domList(names); t._pending = 0; t._done = false; t._aborted = false; t._stores = {};
    t.oncomplete = t.onerror = t.onabort = null;
    t._snap = null;
    if (t.mode !== 'readonly') { t._snap = JSON.stringify(Object.keys(db._d.stores)); t._backup = {}; names.forEach(function (n) { var m = db._d.stores[n]; if (m) t._backup[n] = { recs: m.recs.map(function (r) { return [r[0], r[1]]; }), next: m.next }; }); }
    later(function () { t._check(); });
    return t;
  }
  Tx.prototype = Object.create(EventTarget.prototype, { constructor: { value: Tx, writable: true, configurable: true } });
  Tx.prototype.objectStore = function (n) {
    if (this.objectStoreNames.indexOf(n) < 0 || !this.db._d.stores[n]) throw domErr('NotFoundError', "One of the specified object stores was not found.");
    return this._stores[n] || (this._stores[n] = new Store(this, n, this.db._d.stores[n]));
  };
  Tx.prototype._check = function () {
    var t = this;
    if (t._done || t._pending > 0) return;
    later(function () {
      if (t._done || t._pending > 0) return;
      t._done = true;
      if (t._aborted) return;
      fire(t, 'complete');
      if (t._onfinish) t._onfinish();
    });
  };
  Tx.prototype.abort = function (err) {
    if (this._done && !this._aborted) return;
    var t = this;
    t._aborted = true; t._done = true; t.error = err || null;
    if (t._backup) for (var n in t._backup) { var m = t.db._d.stores[n]; if (m) { m.recs = t._backup[n].recs; m.next = t._backup[n].next; } }
    later(function () { fire(t, 'abort'); if (t._onfinish) t._onfinish(); });
  };
  Tx.prototype.commit = function () { this._check(); };
  ctor('IDBTransaction', Tx);
  // veritabani
  function DB(name, d) {
    var db = new EventTarget(); Object.setPrototypeOf(db, DB.prototype);
    db.name = name; db._d = d; db._closed = false; db._upgrading = false;
    db.onversionchange = db.onclose = db.onabort = db.onerror = null;
    return db;
  }
  DB.prototype = Object.create(EventTarget.prototype, { constructor: { value: DB, writable: true, configurable: true } });
  Object.defineProperty(DB.prototype, 'version', { get: function () { return this._d.version; } });
  Object.defineProperty(DB.prototype, 'objectStoreNames', { get: function () { return domList(Object.keys(this._d.stores)); } });
  DB.prototype.createObjectStore = function (name, opt) {
    if (!this._upgrading) throw domErr('InvalidStateError', 'Object stores can only be created during a version change.');
    if (this._d.stores[name]) throw domErr('ConstraintError', 'An object store with the specified name already exists.');
    this._d.stores[name] = { keyPath: opt && opt.keyPath != null ? opt.keyPath : undefined, autoIncrement: !!(opt && opt.autoIncrement), next: 1, recs: [], indexes: {} };
    var tx = this._vtx;
    if (tx && tx.objectStoreNames.indexOf(name) < 0) tx.objectStoreNames.push(name);
    return tx ? tx.objectStore(name) : new Store(null, name, this._d.stores[name]);
  };
  DB.prototype.deleteObjectStore = function (name) { if (!this._upgrading) throw domErr('InvalidStateError'); delete this._d.stores[name]; };
  DB.prototype.transaction = function (names, mode) {
    if (this._closed) throw domErr('InvalidStateError', 'The database connection is closing.');
    names = typeof names === 'string' ? [names] : Array.prototype.slice.call(names);
    for (var i = 0; i < names.length; i++) if (!this._d.stores[names[i]]) throw domErr('NotFoundError', 'One of the specified object stores was not found.');
    return Tx(this, names, mode);
  };
  DB.prototype.close = function () { this._closed = true; };
  ctor('IDBDatabase', DB);
  function OpenReq() { var r = Req(null, null); Object.setPrototypeOf(r, OpenReq.prototype); r.onupgradeneeded = r.onblocked = null; return r; }
  OpenReq.prototype = Object.create(Req.prototype, { constructor: { value: OpenReq, writable: true, configurable: true } });
  ctor('IDBOpenDBRequest', OpenReq);
  var factory = {
    open: function (name, version) {
      name = String(name);
      if (version !== undefined && (!(version >= 1) || version !== Math.floor(version))) throw new TypeError("Failed to execute 'open' on 'IDBFactory': The version provided must not be 0.");
      var r = OpenReq();
      later(function () {
        var d = DBS[name], isNew = !d;
        if (!d) d = DBS[name] = { version: 0, stores: Object.create(null) };
        var want = version === undefined ? (d.version || 1) : version;
        if (want < d.version) { if (isNew) delete DBS[name]; return fail(r, domErr('VersionError', 'The requested version (' + want + ') is less than the existing version (' + d.version + ').')); }
        var db = DB(name, d);
        if (want > d.version) {
          var old = d.version;
          d.version = want;
          db._upgrading = true;
          var tx = Tx(db, Object.keys(d.stores), 'versionchange');
          db._vtx = tx;
          r.transaction = tx; r.result = db; r.readyState = 'done';
          tx._pending++;
          try { fire(r, 'upgradeneeded', { oldVersion: old, newVersion: want }); } catch (e) { setTimeout(function () { throw e; }); }
          tx._pending--;
          tx._onfinish = function () {
            db._upgrading = false; db._vtx = null; r.transaction = null;
            if (tx._aborted) { d.version = old; if (isNew) delete DBS[name]; return fail(r, domErr('AbortError', 'Version change transaction was aborted.')); }
            succeed(r, db);
          };
          tx._check();
        } else succeed(r, db);
      });
      return r;
    },
    deleteDatabase: function (name) { var r = OpenReq(); later(function () { var old = DBS[name] ? DBS[name].version : 0; delete DBS[name]; r.readyState = 'done'; r.result = undefined; fire(r, 'success', { oldVersion: old, newVersion: null }); }); return r; },
    databases: function () { return Promise.resolve(Object.keys(DBS).map(function (n) { return { name: n, version: DBS[n].version }; })); },
    cmp: function (a, b) { if (!validKey(a) || !validKey(b)) throw domErr('DataError'); return cmp(a, b); }
  };
  ctor('IDBFactory', function IDBFactory() { throw new TypeError('Illegal constructor'); });
  Object.setPrototypeOf(factory, IDBFactory.prototype);
  ctor('indexedDB', factory);
}).call(this); } catch (e) { try { console.error('[merOS uyumluluk paketi] bolum hatasi: ' + (e && e.stack || e)); } catch (x) {} } })();
// ---------------- crypto.subtle.digest (SHA-1 / SHA-256 / SHA-384 / SHA-512) ----------------
(function () { try { (function () {
  'use strict';
  var g = globalThis;
  if (!g.crypto || g.crypto.subtle) return;
  function bytes(d) {
    if (d instanceof ArrayBuffer) return new Uint8Array(d);
    if (ArrayBuffer.isView(d)) return new Uint8Array(d.buffer, d.byteOffset, d.byteLength);
    throw new TypeError("Failed to execute 'digest' on 'SubtleCrypto': parameter 2 is not of type 'ArrayBuffer or ArrayBufferView'.");
  }
  function pad(m, lenBytes, big) {
    var bl = m.length * 8, n = m.length + 1 + lenBytes;
    var total = Math.ceil(n / (lenBytes * 4)) * (lenBytes * 4);
    var p = new Uint8Array(total); p.set(m); p[m.length] = 0x80;
    var hi = Math.floor(bl / 4294967296), lo = bl >>> 0, e = total;
    p[e - 1] = lo & 255; p[e - 2] = (lo >>> 8) & 255; p[e - 3] = (lo >>> 16) & 255; p[e - 4] = lo >>> 24;
    p[e - 5] = hi & 255; p[e - 6] = (hi >>> 8) & 255; p[e - 7] = (hi >>> 16) & 255; p[e - 8] = hi >>> 24;
    return p;
  }
  function words(p) { var w = new Uint32Array(p.length / 4); for (var i = 0; i < w.length; i++) w[i] = (p[4 * i] << 24 | p[4 * i + 1] << 16 | p[4 * i + 2] << 8 | p[4 * i + 3]) >>> 0; return w; }
  function out32(h) { var o = new Uint8Array(h.length * 4); for (var i = 0; i < h.length; i++) { o[4 * i] = h[i] >>> 24; o[4 * i + 1] = (h[i] >>> 16) & 255; o[4 * i + 2] = (h[i] >>> 8) & 255; o[4 * i + 3] = h[i] & 255; } return o.buffer; }
  function rotl(x, n) { return (x << n | x >>> (32 - n)) >>> 0; }
  function rotr(x, n) { return (x >>> n | x << (32 - n)) >>> 0; }
  function sha1(m) {
    var w = words(pad(m, 8)), h = [0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0], W = new Uint32Array(80);
    for (var b = 0; b < w.length; b += 16) {
      for (var t = 0; t < 80; t++) W[t] = t < 16 ? w[b + t] : rotl(W[t - 3] ^ W[t - 8] ^ W[t - 14] ^ W[t - 16], 1);
      var A = h[0], B = h[1], C = h[2], D = h[3], E = h[4];
      for (t = 0; t < 80; t++) {
        var f = t < 20 ? (B & C) | (~B & D) : t < 40 ? B ^ C ^ D : t < 60 ? (B & C) | (B & D) | (C & D) : B ^ C ^ D;
        var k = t < 20 ? 0x5A827999 : t < 40 ? 0x6ED9EBA1 : t < 60 ? 0x8F1BBCDC : 0xCA62C1D6;
        var T = (rotl(A, 5) + f + E + k + W[t]) >>> 0; E = D; D = C; C = rotl(B, 30); B = A; A = T;
      }
      h[0] = (h[0] + A) >>> 0; h[1] = (h[1] + B) >>> 0; h[2] = (h[2] + C) >>> 0; h[3] = (h[3] + D) >>> 0; h[4] = (h[4] + E) >>> 0;
    }
    return out32(h);
  }
  var K256 = [0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2];
  function sha256(m) {
    var w = words(pad(m, 8)), h = [0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19], W = new Uint32Array(64);
    for (var b = 0; b < w.length; b += 16) {
      for (var t = 0; t < 64; t++) {
        if (t < 16) W[t] = w[b + t];
        else { var s0 = rotr(W[t - 15], 7) ^ rotr(W[t - 15], 18) ^ (W[t - 15] >>> 3), s1 = rotr(W[t - 2], 17) ^ rotr(W[t - 2], 19) ^ (W[t - 2] >>> 10); W[t] = (W[t - 16] + s0 + W[t - 7] + s1) >>> 0; }
      }
      var a = h[0], bb = h[1], c = h[2], d = h[3], e = h[4], f = h[5], gg = h[6], hh = h[7];
      for (t = 0; t < 64; t++) {
        var S1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25), ch = (e & f) ^ (~e & gg), T1 = (hh + S1 + ch + K256[t] + W[t]) >>> 0;
        var S0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22), mj = (a & bb) ^ (a & c) ^ (bb & c), T2 = (S0 + mj) >>> 0;
        hh = gg; gg = f; f = e; e = (d + T1) >>> 0; d = c; c = bb; bb = a; a = (T1 + T2) >>> 0;
      }
      h[0] = (h[0] + a) >>> 0; h[1] = (h[1] + bb) >>> 0; h[2] = (h[2] + c) >>> 0; h[3] = (h[3] + d) >>> 0;
      h[4] = (h[4] + e) >>> 0; h[5] = (h[5] + f) >>> 0; h[6] = (h[6] + gg) >>> 0; h[7] = (h[7] + hh) >>> 0;
    }
    return out32(h);
  }
  // SHA-512 / 384: 64 bit sozcukler [yuksek, dusuk] 32 bit ciftleri
  var K512 = ['428a2f98d728ae22', '7137449123ef65cd', 'b5c0fbcfec4d3b2f', 'e9b5dba58189dbbc', '3956c25bf348b538', '59f111f1b605d019', '923f82a4af194f9b', 'ab1c5ed5da6d8118', 'd807aa98a3030242', '12835b0145706fbe', '243185be4ee4b28c', '550c7dc3d5ffb4e2', '72be5d74f27b896f', '80deb1fe3b1696b1', '9bdc06a725c71235', 'c19bf174cf692694', 'e49b69c19ef14ad2', 'efbe4786384f25e3', '0fc19dc68b8cd5b5', '240ca1cc77ac9c65', '2de92c6f592b0275', '4a7484aa6ea6e483', '5cb0a9dcbd41fbd4', '76f988da831153b5', '983e5152ee66dfab', 'a831c66d2db43210', 'b00327c898fb213f', 'bf597fc7beef0ee4', 'c6e00bf33da88fc2', 'd5a79147930aa725', '06ca6351e003826f', '142929670a0e6e70', '27b70a8546d22ffc', '2e1b21385c26c926', '4d2c6dfc5ac42aed', '53380d139d95b3df', '650a73548baf63de', '766a0abb3c77b2a8', '81c2c92e47edaee6', '92722c851482353b', 'a2bfe8a14cf10364', 'a81a664bbc423001', 'c24b8b70d0f89791', 'c76c51a30654be30', 'd192e819d6ef5218', 'd69906245565a910', 'f40e35855771202a', '106aa07032bbd1b8', '19a4c116b8d2d0c8', '1e376c085141ab53', '2748774cdf8eeb99', '34b0bcb5e19b48a8', '391c0cb3c5c95a63', '4ed8aa4ae3418acb', '5b9cca4f7763e373', '682e6ff3d6b2b8a3', '748f82ee5defb2fc', '78a5636f43172f60', '84c87814a1f0ab72', '8cc702081a6439ec', '90befffa23631e28', 'a4506cebde82bde9', 'bef9a3f7b2c67915', 'c67178f2e372532b', 'ca273eceea26619c', 'd186b8c721c0c207', 'eada7dd6cde0eb1e', 'f57d4f7fee6ed178', '06f067aa72176fba', '0a637dc5a2c898a6', '113f9804bef90dae', '1b710b35131c471b', '28db77f523047d84', '32caab7b40c72493', '3c9ebe0a15c9bebc', '431d67c49c100d4c', '4cc5d4becb3e42b6', '597f299cfc657e2a', '5fcb6fab3ad6faec', '6c44198c4a475817'];
  function hx(s) { return [parseInt(s.slice(0, 8), 16) >>> 0, parseInt(s.slice(8), 16) >>> 0]; }
  var K5 = K512.map(hx);
  function add(a, b) { var lo = (a[1] + b[1]) >>> 0, c = lo < a[1] ? 1 : 0; return [(a[0] + b[0] + c) >>> 0, lo]; }
  function add5(a, b, c, d, e) { return add(add(add(a, b), add(c, d)), e); }
  function rr(x, n) { if (n === 0) return x; if (n < 32) return [((x[0] >>> n) | (x[1] << (32 - n))) >>> 0, ((x[1] >>> n) | (x[0] << (32 - n))) >>> 0]; n -= 32; return n === 0 ? [x[1], x[0]] : [((x[1] >>> n) | (x[0] << (32 - n))) >>> 0, ((x[0] >>> n) | (x[1] << (32 - n))) >>> 0]; }
  function sr(x, n) { return n < 32 ? [x[0] >>> n, ((x[1] >>> n) | (x[0] << (32 - n))) >>> 0] : [0, x[0] >>> (n - 32)]; }
  function xr(a, b, c) { return [(a[0] ^ b[0] ^ (c ? c[0] : 0)) >>> 0, (a[1] ^ b[1] ^ (c ? c[1] : 0)) >>> 0]; }
  function sha512(m, init, outWords) {
    var p = pad(m, 16), w32 = words(p), h = init.map(hx), W = new Array(80);
    for (var b = 0; b < w32.length; b += 32) {
      for (var t = 0; t < 80; t++) {
        if (t < 16) W[t] = [w32[b + 2 * t], w32[b + 2 * t + 1]];
        else { var s0 = xr(rr(W[t - 15], 1), rr(W[t - 15], 8), sr(W[t - 15], 7)), s1 = xr(rr(W[t - 2], 19), rr(W[t - 2], 61), sr(W[t - 2], 6)); W[t] = add(add(W[t - 16], s0), add(W[t - 7], s1)); }
      }
      var a = h[0], bb = h[1], c = h[2], d = h[3], e = h[4], f = h[5], gg = h[6], hh = h[7];
      for (t = 0; t < 80; t++) {
        var S1 = xr(rr(e, 14), rr(e, 18), rr(e, 41)), ch = [((e[0] & f[0]) ^ (~e[0] & gg[0])) >>> 0, ((e[1] & f[1]) ^ (~e[1] & gg[1])) >>> 0];
        var T1 = add5(hh, S1, ch, K5[t], W[t]);
        var S0 = xr(rr(a, 28), rr(a, 34), rr(a, 39)), mj = [((a[0] & bb[0]) ^ (a[0] & c[0]) ^ (bb[0] & c[0])) >>> 0, ((a[1] & bb[1]) ^ (a[1] & c[1]) ^ (bb[1] & c[1])) >>> 0];
        var T2 = add(S0, mj);
        hh = gg; gg = f; f = e; e = add(d, T1); d = c; c = bb; bb = a; a = add(T1, T2);
      }
      h = [add(h[0], a), add(h[1], bb), add(h[2], c), add(h[3], d), add(h[4], e), add(h[5], f), add(h[6], gg), add(h[7], hh)];
    }
    var flat = []; for (var i = 0; i < outWords; i++) { flat.push(h[i][0], h[i][1]); }
    return out32(flat);
  }
  var I512 = ['6a09e667f3bcc908', 'bb67ae8584caa73b', '3c6ef372fe94f82b', 'a54ff53a5f1d36f1', '510e527fade682d1', '9b05688c2b3e6c1f', '1f83d9abfb41bd6b', '5be0cd19137e2179'];
  var I384 = ['cbbb9d5dc1059ed8', '629a292a367cd507', '9159015a3070dd17', '152fecd8f70e5939', '67332667ffc00b31', '8eb44a8768581511', 'db0c2e0d64f98fa7', '47b5481dbefa4fa4'];
  var subtle = {
    digest: function (alg, data) {
      return new Promise(function (res) {
        var n = String(typeof alg === 'string' ? alg : alg && alg.name).toUpperCase().replace('SHA', 'SHA-').replace('SHA--', 'SHA-');
        var m = bytes(data);
        if (n === 'SHA-1') return res(sha1(m));
        if (n === 'SHA-256') return res(sha256(m));
        if (n === 'SHA-384') return res(sha512(m, I384, 6));
        if (n === 'SHA-512') return res(sha512(m, I512, 8));
        throw typeof DOMException === 'function' ? new DOMException('Algorithm: Unrecognized name', 'NotSupportedError') : new Error('NotSupportedError');
      });
    }
  };
  ['encrypt', 'decrypt', 'sign', 'verify', 'generateKey', 'deriveKey', 'deriveBits', 'importKey', 'exportKey', 'wrapKey', 'unwrapKey'].forEach(function (k) {
    subtle[k] = function () { return Promise.reject(typeof DOMException === 'function' ? new DOMException('merOS Shield: SubtleCrypto.' + k + ' henuz desteklenmiyor', 'NotSupportedError') : new Error('NotSupportedError')); };
  });
  try { Object.defineProperty(g.crypto, 'subtle', { value: subtle, configurable: true, enumerable: true }); } catch (e) { g.crypto.subtle = subtle; }
  if (typeof g.SubtleCrypto === 'undefined') { var SC = function SubtleCrypto() { throw new TypeError('Illegal constructor'); }; SC.prototype = subtle; Object.defineProperty(g, 'SubtleCrypto', { value: SC, writable: true, configurable: true }); }
}).call(this); } catch (e) { try { console.error('[merOS uyumluluk paketi] bolum hatasi: ' + (e && e.stack || e)); } catch (x) {} } })();
// ---------------- Web Worker / SharedWorker (ayni is parcacigi, yalitilmis kapsam) ----------------
// Worker betigi sayfayla ayni merJS calisma ortaminda, kendi "self" kapsami icinde calisir:
// klasik betik with(self) + islev kapsami (ust duzey var'lar sayfaya sizmaz), importScripts global
// kapsamda (kutuphane var'lari ana betikten gorunur), modul worker'lar onek bildirimleriyle.
// Mesajlar her zaman eszamansiz (gorev) teslim edilir; terminate() sonrasi zamanlayicilar iptal.
(function () { try { (function () {
  'use strict';
  var NATIVE_ON = (function () { try { var t = new EventTarget(), n = 0; t.onmerx = function () { n++; }; t.dispatchEvent(new Event('merx')); return n > 0; } catch (e) { return false; } })();
  var g = globalThis;
  var loadText = g['\u0002loadScriptText'], runModule = g['\u0002runModuleSource'];
  if (typeof loadText !== 'function' || typeof g.EventTarget !== 'function') return;
  var MWKEY = '\u0002mw', reg = {}, nextId = 1;
  Object.defineProperty(g, MWKEY, { value: reg, configurable: true });
  var gSetTimeout = g.setTimeout, gClearTimeout = g.clearTimeout, gSetInterval = g.setInterval, gClearInterval = g.clearInterval;
  function later(fn) { gSetTimeout.call(g, fn, 0); }
  function fire(t, e) { t.dispatchEvent(e); if (!NATIVE_ON && typeof t['on' + e.type] === 'function') { try { t['on' + e.type](e); } catch (x) { console.error(x); } } }
  function setp(e, k, v) { if (e[k] !== v) { try { Object.defineProperty(e, k, { value: v, configurable: true, enumerable: true }); } catch (x) {} } }
  function msgEvent(data, ports, type) {
    var e;
    try { e = new MessageEvent(type || 'message', { data: data, ports: ports || [] }); } catch (x) { e = new Event(type || 'message'); }
    setp(e, 'data', data); setp(e, 'ports', ports || []); setp(e, 'origin', ''); setp(e, 'lastEventId', '');
    return e;
  }
  function errEvent(msg, file, err) {
    var line = 0, col = 0, m = err && err.stack && /:(\d+):(\d+)\)?\s*$/m.exec(String(err.stack).split('\n')[1] || '');
    if (m) { line = +m[1]; col = +m[2]; }
    var e;
    try { e = new ErrorEvent('error', { message: msg, filename: file, lineno: line, colno: col, error: err, cancelable: true }); } catch (x) { e = new Event('error', { cancelable: true }); }
    setp(e, 'message', msg); setp(e, 'filename', file); setp(e, 'lineno', line); setp(e, 'colno', col); setp(e, 'error', err);
    return e;
  }
  function cloneErr(msg) { return typeof DOMException === 'function' ? new DOMException(msg, 'DataCloneError') : new Error('DataCloneError: ' + msg); }
  // Yapilandirilmis kopya: MessagePort/Blob/File kimlikleri korunur (aktarim), donguler desteklenir
  function wclone(v, memo) {
    if (v === null || (typeof v !== 'object' && typeof v !== 'function')) {
      if (typeof v === 'symbol') throw cloneErr('Symbol could not be cloned.');
      return v;
    }
    if (typeof v === 'function') throw cloneErr((v.name || 'function') + ' could not be cloned.');
    if (memo.has(v)) return memo.get(v);
    var out, i, k;
    if ((g.MessagePort && v instanceof g.MessagePort) || (g.Blob && v instanceof g.Blob) || (g.ImageBitmap && v instanceof g.ImageBitmap)) return v;
    if (Array.isArray(v)) { out = new Array(v.length); memo.set(v, out); for (i = 0; i < v.length; i++) if (i in v) out[i] = wclone(v[i], memo); return out; }
    if (v instanceof Date) { out = new Date(v.getTime()); memo.set(v, out); return out; }
    if (v instanceof RegExp) { out = new RegExp(v.source, v.flags); memo.set(v, out); return out; }
    if (v instanceof Map) { out = new Map(); memo.set(v, out); v.forEach(function (val, key) { out.set(wclone(key, memo), wclone(val, memo)); }); return out; }
    if (v instanceof Set) { out = new Set(); memo.set(v, out); v.forEach(function (val) { out.add(wclone(val, memo)); }); return out; }
    if (v instanceof ArrayBuffer || ArrayBuffer.isView(v) || v instanceof Error || (typeof ImageData === 'function' && v instanceof ImageData)) {
      out = typeof structuredClone === 'function' ? structuredClone(v) : v; memo.set(v, out); return out;
    }
    if (v instanceof Boolean || v instanceof Number || v instanceof String) { out = Object(v.valueOf()); memo.set(v, out); return out; }
    if (typeof Node === 'function' && v instanceof Node) throw cloneErr('Node object could not be cloned.');
    out = {}; memo.set(v, out);
    var ks = Object.keys(v);
    for (i = 0; i < ks.length; i++) { k = ks[i]; out[k] = wclone(v[k], memo); }
    return out;
  }
  function portsOf(transfer) {
    var t = Array.isArray(transfer) ? transfer : (transfer && Array.isArray(transfer.transfer) ? transfer.transfer : []);
    return t.filter(function (p) { return g.MessagePort && p instanceof g.MessagePort; });
  }
  function absUrl(u, base) {
    u = String(u);
    if (/^(blob|data):/i.test(u)) return u;
    try { return new URL(u, base && !/^(blob|data):/i.test(base) ? base : (g.document && document.baseURI) || g.location.href).href; } catch (e) { return u; }
  }
  function wLocation(href) {
    try { var u = new URL(href); return { href: u.href, origin: u.origin, protocol: u.protocol, host: u.host, hostname: u.hostname, port: u.port, pathname: u.pathname, search: u.search, hash: u.hash, toString: function () { return u.href; } }; }
    catch (e) { return { href: href, origin: (g.location && g.location.origin) || '', protocol: String(href).split(':')[0] + ':', host: '', hostname: '', port: '', pathname: '', search: '', hash: '', toString: function () { return href; } }; }
  }

  // Kapsam (WorkerGlobalScope) kurucu/prototipleri: self instanceof WorkerGlobalScope
  var WGS = function WorkerGlobalScope() { throw new TypeError('Illegal constructor'); };
  var wproto = Object.create(g);
  WGS.prototype = wproto;
  var DWGS = function DedicatedWorkerGlobalScope() { throw new TypeError('Illegal constructor'); };
  DWGS.prototype = wproto;
  var SWGS = function SharedWorkerGlobalScope() { throw new TypeError('Illegal constructor'); };
  SWGS.prototype = wproto;

  function report(st, e) {
    var msg = e && typeof e === 'object' && 'message' in e ? (e.name || 'Error') + ': ' + e.message : String(e);
    // once worker icindeki self.onerror / 'error' dinleyicileri
    var se = errEvent(msg, st.href, e);
    try { fire(st.scope, se); } catch (x) {}
    if (se.defaultPrevented) return;
    later(function () {
      if (st.terminated) return;
      var we = errEvent('Uncaught ' + msg, st.href, e);
      var targets = st.clients ? st.clients : [st.worker];
      targets.forEach(function (t) { fire(t, we); });
      if (!we.defaultPrevented) console.error('[Worker ' + st.href + '] Uncaught ' + ((e && e.stack) || msg));
    });
  }
  function guard(st, fn, self, args) {
    if (st.terminated || st.scopeClosed) return;
    try { return fn.apply(self, args); } catch (e) { report(st, e); }
  }

  function makeScope(st, shared) {
    var s = new EventTarget();
    Object.setPrototypeOf(s, wproto);
    var on = { message: null, messageerror: null, error: null, connect: null };
    function D(k, v) { Object.defineProperty(s, k, { value: v, writable: true, configurable: true, enumerable: false }); }
    D('self', s); D('globalThis', s);
    ['window', 'document', 'top', 'parent', 'frames', 'opener', 'frameElement'].forEach(function (k) { D(k, undefined); });
    D('location', wLocation(st.href)); D('name', st.name);
    D('WorkerGlobalScope', WGS); D(shared ? 'SharedWorkerGlobalScope' : 'DedicatedWorkerGlobalScope', shared ? SWGS : DWGS);
    D('isSecureContext', !!g.isSecureContext); D('origin', (g.location && g.location.origin) || '');
    ['message', 'messageerror', 'error', 'connect'].forEach(function (t) {
      Object.defineProperty(s, 'on' + t, {
        get: function () { var v = on[t]; if (v == null && st.modGet) v = st.modGet(t); return v === undefined ? null : v; },
        set: function (v) { on[t] = typeof v === 'function' || (v && typeof v === 'object') ? v : null; },
        configurable: true, enumerable: true
      });
    });
    var timers = st.timers;
    D('setTimeout', function (fn, ms) {
      var args = Array.prototype.slice.call(arguments, 2), id;
      if (typeof fn !== 'function') { var code = String(fn); fn = function () { (0, eval)(code); }; }
      id = gSetTimeout.call(g, function () { timers.delete(id); guard(st, fn, s, args); }, ms);
      timers.add(id); return id;
    });
    D('setInterval', function (fn, ms) {
      var args = Array.prototype.slice.call(arguments, 2), id;
      if (typeof fn !== 'function') return 0;
      id = gSetInterval.call(g, function () { guard(st, fn, s, args); }, ms);
      timers.add(id); return id;
    });
    D('clearTimeout', function (id) { timers.delete(id); gClearTimeout.call(g, id); });
    D('clearInterval', function (id) { timers.delete(id); gClearInterval.call(g, id); });
    D('requestAnimationFrame', function (fn) { return s.setTimeout(function () { fn(performance.now()); }, 16); });
    D('cancelAnimationFrame', function (id) { s.clearTimeout(id); });
    D('close', function () { st.scopeClosed = true; stopTimers(st); });
    if (!shared) {
      D('postMessage', function (data, transfer) {
        if (st.terminated) return;
        var c = wclone(data, new Map()), ports = portsOf(transfer);
        later(function () { if (!st.terminated) fire(st.worker, msgEvent(c, ports)); });
      });
    }
    D('importScripts', function () {
      if (st.type === 'module') throw new TypeError("Failed to execute 'importScripts' on 'WorkerGlobalScope': Module scripts don't support importScripts().");
      for (var i = 0; i < arguments.length; i++) {
        var u = absUrl(arguments[i], st.href), src;
        try { src = loadText(u); }
        catch (e) { throw typeof DOMException === 'function' ? new DOMException("Failed to execute 'importScripts' on 'WorkerGlobalScope': The script at '" + u + "' failed to load.", 'NetworkError') : e; }
        // global kapsamda: kutuphanelerin ust duzey var/function bildirimleri ana betikten gorunur
        (0, eval)('with (globalThis[' + JSON.stringify(MWKEY) + '][' + st.id + ']) {\n' + src + '\n}');
      }
    });
    return s;
  }
  function stopTimers(st) { st.timers.forEach(function (id) { gClearTimeout.call(g, id); gClearInterval.call(g, id); }); st.timers.clear(); }

  var DECL = ['self', 'globalThis', 'window', 'document', 'location', 'name', 'postMessage', 'close', 'importScripts', 'addEventListener',
    'removeEventListener', 'dispatchEvent', 'setTimeout', 'setInterval', 'clearTimeout', 'clearInterval', 'requestAnimationFrame',
    'cancelAnimationFrame', 'WorkerGlobalScope', 'DedicatedWorkerGlobalScope', 'SharedWorkerGlobalScope'];
  function declaredIn(src, n) {
    return new RegExp('(?:\\b(?:var|let|const|class|function\\*?)\\s+' + n + '\\b)|(?:\\bimport\\b[^;]*?[\\s{,]' + n + '[\\s},])').test(src);
  }
  function runScript(st, src) {
    var s = st.scope;
    if (st.type === 'module') {
      if (typeof runModule !== 'function') throw new TypeError('module workers unavailable');
      var K = 'globalThis[' + JSON.stringify(MWKEY) + '][' + st.id + ']', pre = '';
      DECL.forEach(function (n) {
        if (declaredIn(src, n)) return;
        var v = n === 'window' || n === 'document' ? 'undefined' : (typeof s[n] === 'function' && n !== 'WorkerGlobalScope' && !/GlobalScope$/.test(n)) ? K + '.' + n + '.bind(' + K + ')' : K + '.' + n;
        pre += 'const ' + n + ' = ' + v + '; ';
      });
      var lets = ['onmessage', 'onmessageerror', 'onerror', 'onconnect'].filter(function (n) { return !declaredIn(src, n); });
      if (lets.length) {
        pre += 'let ' + lets.join(' = null, ') + ' = null; ';
        pre += K + "['\\u0002reg'](function (t) { switch (t) { " + lets.map(function (n) { return "case '" + n.slice(2) + "': return " + n + ';'; }).join(' ') + ' } }); ';
      }
      Object.defineProperty(s, '\u0002reg', { value: function (f) { st.modGet = f; }, configurable: true });
      if (!runModule(pre + src, st.href)) throw new SyntaxError('Worker module failed to load: ' + st.href);
      return;
    }
    var fn = new Function('__merS', 'with (__merS) {\n' + src +
      '\n;try { if (typeof onmessage === "function" && __merS.onmessage !== onmessage) __merS.onmessage = onmessage; } catch (__e) {}' +
      '\n;try { if (typeof onconnect === "function" && __merS.onconnect !== onconnect) __merS.onconnect = onconnect; } catch (__e) {}\n}');
    fn.call(s, s);
  }
  function boot(st, after) {
    function go(src) {
      if (st.terminated) return;
      st.scope = makeScope(st, !!st.clients);
      reg[st.id] = st.scope;
      try { runScript(st, src); } catch (e) { report(st, e); }
      st.ready = true;
      var q = st.queue; st.queue = [];
      q.forEach(function (f) { f(); });
      if (after) after();
    }
    function fail(e) {
      if (st.terminated) return;
      var ev = new Event('error', { cancelable: true });
      (st.clients || [st.worker]).forEach(function (t) { fire(t, ev); });
      console.error('[Worker] betik yuklenemedi: ' + st.href + (e && e.message ? ' (' + e.message + ')' : ''));
    }
    if (/^(blob|data):/i.test(st.href)) later(function () { var src; try { src = loadText(st.href); } catch (e) { fail(e); return; } go(src); });
    else g.fetch(st.href).then(function (r) { if (!r.ok) throw new Error('HTTP ' + r.status); return r.text(); }).then(go, fail);
  }
  function deliver(st, target, data, ports, type) {
    var f = function () { later(function () { if (!st.terminated && !st.scopeClosed) fire(target(), msgEvent(data, ports, type)); }); };
    if (st.ready) f(); else st.queue.push(f);
  }
  function newState(href, opts, shared) {
    var type = opts && typeof opts === 'object' && opts.type === 'module' ? 'module' : 'classic';
    var name = typeof opts === 'string' ? opts : (opts && opts.name != null ? String(opts.name) : '');
    return { id: nextId++, href: href, type: type, name: name, timers: new Set(), queue: [], ready: false, terminated: false, scopeClosed: false, scope: null, worker: null, clients: shared ? [] : null, modGet: null };
  }

  var states = new WeakMap();
  var W = function Worker(url, opts) {
    if (!new.target) throw new TypeError("Failed to construct 'Worker': Please use the 'new' operator, this DOM object constructor cannot be called as a function.");
    if (arguments.length < 1) throw new TypeError("Failed to construct 'Worker': 1 argument required, but only 0 present.");
    var href = absUrl(url);
    var w = new EventTarget(); Object.setPrototypeOf(w, new.target.prototype);
    w.onmessage = null; w.onmessageerror = null; w.onerror = null;
    var st = newState(href, opts, false);
    st.worker = w; states.set(w, st);
    boot(st);
    return w;
  };
  W.prototype = Object.create(EventTarget.prototype, { constructor: { value: W, writable: true, configurable: true } });
  W.prototype.postMessage = function (data, transfer) {
    var st = states.get(this);
    if (!st) throw new TypeError('Illegal invocation');
    if (st.terminated) return;
    var c = wclone(data, new Map()), ports = portsOf(transfer);
    deliver(st, function () { return st.scope; }, c, ports);
  };
  W.prototype.terminate = function () {
    var st = states.get(this);
    if (!st || st.terminated) return;
    st.terminated = true; st.queue = []; stopTimers(st); delete reg[st.id];
  };
  Object.defineProperty(W.prototype, Symbol.toStringTag, { value: 'Worker', configurable: true });
  Object.defineProperty(g, 'Worker', { value: W, writable: true, configurable: true });

  // SharedWorker: ayni adres+ad icin tek kapsam; her istemciye MessageChannel portu
  var sharedMap = {};
  var SW = function SharedWorker(url, opts) {
    if (!new.target) throw new TypeError("Failed to construct 'SharedWorker': Please use the 'new' operator, this DOM object constructor cannot be called as a function.");
    if (typeof MessageChannel !== 'function') throw new TypeError('SharedWorker unavailable');
    var href = absUrl(url), st0 = newState(href, opts, true), key = href + '\u0001' + st0.name;
    var st = sharedMap[key];
    if (!st || st.terminated || st.scopeClosed) { st = sharedMap[key] = st0; boot(st); }
    var w = new EventTarget(); Object.setPrototypeOf(w, new.target.prototype);
    w.onerror = null;
    var ch = new MessageChannel();
    Object.defineProperty(w, 'port', { value: ch.port1, enumerable: true });
    st.clients.push(w);
    deliver(st, function () { return st.scope; }, null, [ch.port2], 'connect');
    return w;
  };
  SW.prototype = Object.create(EventTarget.prototype, { constructor: { value: SW, writable: true, configurable: true } });
  Object.defineProperty(SW.prototype, Symbol.toStringTag, { value: 'SharedWorker', configurable: true });
  Object.defineProperty(g, 'SharedWorker', { value: SW, writable: true, configurable: true });
}).call(this); } catch (e) { try { console.error('[merOS uyumluluk paketi] bolum hatasi: ' + (e && e.stack || e)); } catch (x) {} } })();
// ---------------- CSSOM: <style>.sheet, document.styleSheets, insertRule/deleteRule ----------------
// emotion / styled-components / JSS (MUI, cogu React sitesi) uretimde stilleri style.sheet.insertRule ile ekler;
// .sheet olmadan uygulama hata verip bos kalir ya da stilsiz acilir. Kurallar yerel tarafa (\x02cssom) yansitilir.
(function () { try { (function () {
  'use strict';
  var g = globalThis, cssom = g['\u0002cssom'];
  if (typeof cssom !== 'function' || typeof document === 'undefined') return;
  var SS = typeof g.CSSStyleSheet === 'function' ? g.CSSStyleSheet : function CSSStyleSheet() {};
  function dex(m, n) { return typeof DOMException === 'function' ? new DOMException(m, n) : new Error(n + ': ' + m); }
  // Ust duzey kurallari ayir (yorum/dize/ayrac farkinda)
  function split(text) {
    var out = [], i = 0, n = text.length, st = -1, depth = 0;
    while (i < n) {
      var c = text[i];
      if (c === '/' && text[i + 1] === '*') { var e = text.indexOf('*/', i + 2); i = e < 0 ? n : e + 2; continue; }
      if (c === '"' || c === "'") { var j = i + 1; while (j < n && text[j] !== c) { if (text[j] === '\\') j++; j++; } i = j + 1; continue; }
      if (st < 0) { if (/\s/.test(c) || c === ';' || c === '}') { i++; continue; } st = i; }
      if (c === '{') depth++;
      else if (c === '}') { depth--; if (depth <= 0) { out.push(text.slice(st, i + 1).trim()); st = -1; depth = 0; } }
      else if (c === ';' && depth === 0) { out.push(text.slice(st, i + 1).trim()); st = -1; }
      i++;
    }
    if (st >= 0 && text.slice(st).trim()) out.push(text.slice(st).trim());
    return out;
  }
  function body(t) { var a = t.indexOf('{'), b = t.lastIndexOf('}'); return a < 0 || b < a ? '' : t.slice(a + 1, b); }
  function head(t) { var a = t.indexOf('{'); return (a < 0 ? t : t.slice(0, a)).trim(); }
  function kindOf(t) {
    if (t[0] !== '@') return 1;
    var k = t.slice(1).split(/[\s({;]/)[0].toLowerCase();
    return { charset: 2, 'import': 3, media: 4, 'font-face': 5, page: 6, keyframes: 7, '-webkit-keyframes': 7, namespace: 10, supports: 12, layer: t.indexOf('{') < 0 ? 19 : 18, container: 0 }[k] || 0;
  }
  // --- CSSStyleDeclaration (kural.style) ---
  function decls(text) {
    var out = [], parts = text.split(';');
    for (var i = 0; i < parts.length; i++) {
      var p = parts[i], c = p.indexOf(':');
      if (c < 0) continue;
      var name = p.slice(0, c).trim(), val = p.slice(c + 1).trim(), pr = '';
      if (!name) continue;
      var im = /!\s*important\s*$/i.exec(val);
      if (im) { val = val.slice(0, im.index).trim(); pr = 'important'; }
      out.push([name.indexOf('--') === 0 ? name : name.toLowerCase(), val, pr]);
    }
    return out;
  }
  function Decl(rule) { this._r = rule; }
  Decl.prototype = {
    _list: function () { return decls(body(this._r._t)); },
    _write: function (l) { this._r._setText(head(this._r._t) + ' { ' + l.map(function (d) { return d[0] + ': ' + d[1] + (d[2] ? ' !important' : '') + ';'; }).join(' ') + ' }'); },
    getPropertyValue: function (n) { n = String(n); var l = this._list(); for (var i = l.length - 1; i >= 0; i--) if (l[i][0] === n || l[i][0] === n.toLowerCase()) return l[i][1]; return ''; },
    getPropertyPriority: function (n) { var l = this._list(); for (var i = l.length - 1; i >= 0; i--) if (l[i][0] === n) return l[i][2]; return ''; },
    setProperty: function (n, v, p) {
      n = String(n); if (n.indexOf('--') !== 0) n = n.toLowerCase();
      var l = this._list().filter(function (d) { return d[0] !== n; });
      if (v !== null && v !== undefined && String(v) !== '') l.push([n, String(v), p === 'important' ? 'important' : '']);
      this._write(l);
    },
    removeProperty: function (n) { var old = this.getPropertyValue(n); var l = this._list().filter(function (d) { return d[0] !== n; }); this._write(l); return old; },
    item: function (i) { var l = this._list(); return l[i] ? l[i][0] : ''; },
    get length() { return this._list().length; },
    get cssText() { return body(this._r._t).trim(); },
    set cssText(v) { this._r._setText(head(this._r._t) + ' { ' + String(v) + ' }'); }
  };
  // --- CSSRule ---
  function Rule(text, parent, sheet) { this._t = text; this._parent = parent; this._sheet = sheet; this.type = kindOf(text); }
  Rule.prototype = {
    get cssText() { return this._t; },
    set cssText(v) {},
    get parentStyleSheet() { return this._sheet; },
    get parentRule() { return this._parent && this._parent instanceof Rule ? this._parent : null; },
    get selectorText() { return this.type === 1 ? head(this._t) : undefined; },
    set selectorText(v) { if (this.type === 1) this._setText(String(v) + ' {' + body(this._t) + '}'); },
    get style() { return this.type === 1 || this.type === 5 || this.type === 6 ? (this._d || (this._d = new Decl(this))) : undefined; },
    get conditionText() { return this.type === 4 || this.type === 12 || this.type === 0 ? head(this._t).replace(/^@\S+\s*/, '') : undefined; },
    get media() { if (this.type !== 4) return undefined; var t = this.conditionText; return { mediaText: t, length: 1, item: function () { return t; }, toString: function () { return t; } }; },
    get name() { return this.type === 7 || this.type === 18 ? head(this._t).replace(/^@\S+\s*/, '') : undefined; },
    get cssRules() {
      if (this.type !== 4 && this.type !== 12 && this.type !== 18 && this.type !== 0 && this.type !== 7) return undefined;
      var self = this;
      if (!this._kids || this._kidsSrc !== this._t) { this._kidsSrc = this._t; this._kids = split(body(this._t)).map(function (t) { return new Rule(t, self, self._sheet); }); }
      return list(this._kids);
    },
    insertRule: function (t, i) { var k = this.cssRules; i = i === undefined ? 0 : i >>> 0; if (i > k.length) throw dex('Index out of range', 'IndexSizeError'); this._kids.splice(i, 0, new Rule(String(t).trim(), this, this._sheet)); this._rebuild(); return i; },
    deleteRule: function (i) { var k = this.cssRules; if (i >= k.length) throw dex('Index out of range', 'IndexSizeError'); this._kids.splice(i, 1); this._rebuild(); },
    appendRule: function (t) { this.insertRule(t, this.cssRules.length); },
    _rebuild: function () { this._setText(head(this._t) + ' {\n' + this._kids.map(function (k) { return k._t; }).join('\n') + '\n}'); this._kidsSrc = this._t; },
    _setText: function (t) {
      this._t = t;
      if (this._parent instanceof Rule) { this._parent._rebuild(); return; }
      if (this._sheet) this._sheet._changed(this);
    }
  };
  function list(arr) { var l = arr.slice(); l.item = function (i) { return arr[i] || null; }; return l; }
  ['CSSRule', 'CSSStyleRule', 'CSSMediaRule', 'CSSSupportsRule', 'CSSKeyframesRule', 'CSSImportRule', 'CSSFontFaceRule', 'CSSGroupingRule', 'CSSLayerBlockRule'].forEach(function (n) {
    if (typeof g[n] !== 'function') { var F = function () { throw new TypeError('Illegal constructor'); }; F.prototype = Rule.prototype; try { Object.defineProperty(F, 'name', { value: n }); } catch (e) {} g[n] = F; }
  });
  if (!g.CSSRule.STYLE_RULE) { g.CSSRule.STYLE_RULE = 1; g.CSSRule.IMPORT_RULE = 3; g.CSSRule.MEDIA_RULE = 4; g.CSSRule.FONT_FACE_RULE = 5; g.CSSRule.KEYFRAMES_RULE = 7; g.CSSRule.SUPPORTS_RULE = 12; }
  // --- Ogeye bagli stil sayfasi ---
  var SHEETS = new WeakMap();
  function OwnedSheet(owner) {
    var s = Object.create(SS.prototype);
    Object.defineProperties(s, {
      ownerNode: { value: owner }, _rules: { value: null, writable: true }, _src: { value: null, writable: true }, _cssom: { value: false, writable: true }
    });
    return s;
  }
  function ensure(s) {
    var owner = s.ownerNode;
    if (owner.localName === 'link') { if (!s._rules) s._rules = []; return s._rules; }
    var src = owner.textContent;
    if (s._rules && s._src === src) return s._rules;
    // metin degisti (ya da ilk erisim): kurallar metinden yeniden olusur, CSSOM degisiklikleri atilir
    s._src = src;
    s._rules = split(src).map(function (t) { return new Rule(t, s, s); });
    if (s._cssom) { s._cssom = false; cssom(owner, 'reset'); }
    return s._rules;
  }
  function native(s) {
    // ilk CSSOM degisikligi: tum kurallari yerel tarafa aktar (sonrakiler tekil islem)
    if (!s._cssom) { s._cssom = true; cssom(s.ownerNode, 'init', s._rules.map(function (r) { return r._t; })); return false; }
    return true;
  }
  var SP = {
    cssRules: { get: function () { return list(ensure(this)); }, configurable: true },
    rules: { get: function () { return list(ensure(this)); }, configurable: true },
    href: { get: function () { var o = this.ownerNode; return o && o.localName === 'link' ? o.href : null; }, configurable: true },
    title: { get: function () { var o = this.ownerNode; return o ? o.getAttribute('title') : null; }, configurable: true },
    type: { value: 'text/css', configurable: true },
    parentStyleSheet: { value: null, configurable: true },
    ownerRule: { value: null, configurable: true },
    media: { get: function () { var o = this.ownerNode, t = o && o.getAttribute('media') || ''; return { mediaText: t, length: t ? 1 : 0, item: function () { return t; }, toString: function () { return t; } }; }, configurable: true },
    disabled: { get: function () { return !!this._dis; }, set: function (v) { this._dis = !!v; }, configurable: true }
  };
  var SM = {
    insertRule: function (text, index) {
      var r = ensure(this);
      index = index === undefined ? 0 : index >>> 0;
      if (index > r.length) throw dex("Failed to execute 'insertRule' on 'CSSStyleSheet': The index provided (" + index + ') is larger than the maximum index (' + r.length + ').', 'IndexSizeError');
      text = String(text).trim();
      if (!text || (text.indexOf('{') < 0 && !/^@(import|namespace|layer|charset)/i.test(text))) throw dex("Failed to execute 'insertRule' on 'CSSStyleSheet': Failed to parse the rule '" + text + "'.", 'SyntaxError');
      var rule = new Rule(text, this, this);
      r.splice(index, 0, rule);
      if (this.ownerNode.localName === 'style' && native(this)) cssom(this.ownerNode, 'ins', index, text);
      return index;
    },
    deleteRule: function (index) {
      var r = ensure(this);
      index = index >>> 0;
      if (index >= r.length) throw dex("Failed to execute 'deleteRule' on 'CSSStyleSheet': The index provided (" + index + ') is larger than the maximum index (' + (r.length - 1) + ').', 'IndexSizeError');
      r.splice(index, 1);
      if (this.ownerNode.localName === 'style' && native(this)) cssom(this.ownerNode, 'del', index);
    },
    addRule: function (sel, st, i) { return this.insertRule(sel + ' { ' + st + ' }', i === undefined ? this.cssRules.length : i), -1; },
    removeRule: function (i) { this.deleteRule(i === undefined ? 0 : i); },
    replaceSync: function (t) { var r = ensure(this); r.length = 0; var self = this; split(String(t)).forEach(function (x) { r.push(new Rule(x, self, self)); }); this._cssom = false; native(this); },
    replace: function (t) { this.replaceSync(t); return Promise.resolve(this); },
    _changed: function (rule) {
      var r = ensure(this), i = r.indexOf(rule);
      if (i < 0 || this.ownerNode.localName !== 'style') return;
      if (native(this)) cssom(this.ownerNode, 'set', i, rule._t);
    }
  };
  function sheetOf(el) {
    if (!el.isConnected) return null;
    if (el.localName === 'link') {
      var rel = (el.getAttribute('rel') || '').toLowerCase();
      if (rel.split(/\s+/).indexOf('stylesheet') < 0) return null;
    }
    var s = SHEETS.get(el);
    if (!s) {
      s = OwnedSheet(el);
      Object.defineProperties(s, SP);
      for (var k in SM) Object.defineProperty(s, k, { value: SM[k], writable: true, configurable: true });
      SHEETS.set(el, s);
    }
    return s;
  }
  ['HTMLStyleElement', 'HTMLLinkElement'].forEach(function (n) {
    var C = g[n];
    if (C && C.prototype && !Object.getOwnPropertyDescriptor(C.prototype, 'sheet'))
      Object.defineProperty(C.prototype, 'sheet', { get: function () { return sheetOf(this); }, configurable: true, enumerable: true });
  });
  // document.styleSheets: belge sirasiyla <style> ve <link rel=stylesheet>
  var DP = (g.Document && g.Document.prototype) || Object.getPrototypeOf(document);
  {
    // eski yer tutucu (bos dizi) belge nesnesinin kendisinde: onu da degistir
    try { delete document.styleSheets; } catch (e) {}
    Object.defineProperty(DP, 'styleSheets', {
      get: function () {
        var out = [], els = this.querySelectorAll ? this.querySelectorAll('style, link[rel~="stylesheet" i]') : [];
        for (var i = 0; i < els.length; i++) { var s = sheetOf(els[i]); if (s) out.push(s); }
        out.item = function (i) { return out[i] || null; };
        return out;
      }, configurable: true, enumerable: true
    });
  }
  if (typeof g.StyleSheetList !== 'function') g.StyleSheetList = function StyleSheetList() { throw new TypeError('Illegal constructor'); };
}).call(this); } catch (e) { try { console.error('[merOS uyumluluk paketi] bolum hatasi: ' + (e && e.stack || e)); } catch (x) {} } })();
