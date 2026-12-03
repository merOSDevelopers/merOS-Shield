// CSSOM: js_runner --dom tests/js/cssom.js
var fails = [], n = 0;
function ok(name, c) { n++; if (!c) fails.push(name); }
function eq(name, a, b) { n++; if (a !== b) fails.push(name + ' (' + a + ' !== ' + b + ')'); }
var st = document.createElement('style');
ok('bagli degilken null', st.sheet === null);
document.head.appendChild(st);
var sh = st.sheet;
ok('sheet var', sh && typeof sh.insertRule === 'function');
ok('instanceof CSSStyleSheet', sh instanceof CSSStyleSheet);
eq('ownerNode', sh.ownerNode, st);
// emotion kalibi
sh.insertRule('.css-1 { color: red; }', sh.cssRules.length);
sh.insertRule('.css-2 { width: 100px; }', sh.cssRules.length);
sh.insertRule('@media (min-width: 600px) { .css-2 { width: 200px; } }', sh.cssRules.length);
eq('kural sayisi', sh.cssRules.length, 3);
eq('selectorText', sh.cssRules[0].selectorText, '.css-1');
eq('type', sh.cssRules[2].type, 4);
eq('media ic kural', sh.cssRules[2].cssRules.length, 1);
eq('style.getPropertyValue', sh.cssRules[1].style.getPropertyValue('width'), '100px');
sh.cssRules[1].style.setProperty('width', '150px');
eq('setProperty', sh.cssRules[1].style.getPropertyValue('width'), '150px');
sh.deleteRule(0);
eq('deleteRule', sh.cssRules.length, 2);
var err = ''; try { sh.insertRule('.x{}', 99); } catch (e) { err = e.name; }
eq('IndexSizeError', err, 'IndexSizeError');
err = ''; try { sh.insertRule('bozuk', 0); } catch (e) { err = e.name; }
eq('SyntaxError', err, 'SyntaxError');
// metinli <style>
var s2 = document.createElement('style'); s2.textContent = 'a{color:blue} b{color:green}'; document.head.appendChild(s2);
eq('metin kurallari', s2.sheet.cssRules.length, 2);
ok('document.styleSheets', document.styleSheets.length >= 2 && document.styleSheets[0] === st.sheet);
// stil gercekten uygulanmali
var d = document.createElement('div'); d.className = 'css-2'; document.body.appendChild(d);
var w = getComputedStyle(d).width;
ok('uygulanan stil (' + w + ')', w === '150px' || w === '200px');
var result = fails.length ? 'HATALAR (' + fails.length + '/' + n + '): ' + fails.join('; ') : 'TUM ' + n + ' TEST GECTI';
