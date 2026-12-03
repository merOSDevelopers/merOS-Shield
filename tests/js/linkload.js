// <link> 'load' olayi (async CSS kaliplari): js_runner --dom tests/js/linkload.js
var result = 'BITMEDI', log = [];
var h = document.head || document.documentElement;
var a = document.createElement('link'); a.rel = 'preload'; a.setAttribute('as', 'style'); a.href = 'a.css';
a.onload = function () { this.rel = 'stylesheet'; log.push('preload'); };
var b = document.createElement('link'); b.rel = 'stylesheet'; b.href = 'b.css'; b.media = 'print';
b.setAttribute('onload', "this.media='all'");
var c = document.createElement('link'); c.rel = 'icon'; c.href = 'x.ico'; c.onload = function () { log.push('icon-yanlis'); };
h.appendChild(a); h.appendChild(b); h.appendChild(c);
window.addEventListener('load', function () {
  log.push('window');
  result = (log.join(',') === 'preload,window' && a.rel === 'stylesheet' && b.media === 'all') ? 'TUM 1 TEST GECTI' : 'HATA: ' + log.join(',') + ' rel=' + a.rel + ' media=' + b.media;
});
