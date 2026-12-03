#!/usr/bin/env python3
"""MerEngine <-> Chrome yerlesim karsilastirmasi.
Kullanim: diff.py sayfa.html [--w 1280] [--png cikti_oneki] [--top 25]
Chrome (Playwright, JS kapali) ve layout_dump ayni sayfayi ayni yazi tipleriyle (Liberation) yerlestirir;
eleman kutulari DOM yoluyla eslenir. 'Kok' hatalar: kutusu >4px sapan ama ebeveyni dogru olan elemanlar."""
import json, os, subprocess, sys, argparse
from playwright.sync_api import sync_playwright

DUMP = os.environ.get('LAYOUT_DUMP', '/home/claude/ld/layout_dump')

CHROME_JS = r"""
() => {
  const mono = /mono|courier|consol/i;
  for (const el of document.querySelectorAll('*')) {
    const cs = getComputedStyle(el);
    el.style.setProperty('font-family', mono.test(cs.fontFamily) ? 'Liberation Mono' : 'Liberation Sans', 'important');
  }
  for (const im of document.images) {
    if (!im.complete || im.naturalWidth === 0) {
      if (!im.hasAttribute('width')) im.setAttribute('width', '300');
      if (!im.hasAttribute('height')) im.setAttribute('height', '150');
      im.style.setProperty('content', 'url("data:image/svg+xml,%3Csvg xmlns=%27http://www.w3.org/2000/svg%27 width=%27300%27 height=%27150%27/%3E")');
    }
  }
  const out = [];
  const path = (el) => {
    const parts = [];
    while (el && el.nodeType === 1) {
      const p = el.parentElement || el.parentNode;
      let i = 0;
      if (p) for (const k of p.children) { if (k === el) break; i++; }
      parts.push(el.localName + ':' + i);
      el = el.parentElement;
    }
    return parts.reverse().join('>');
  };
  for (const el of document.querySelectorAll('*')) {
    const cs = getComputedStyle(el);
    if (cs.display === 'none' || cs.display === 'contents') continue;
    const r = el.getBoundingClientRect();
    out.push({p: path(el), x: r.left + scrollX, y: r.top + scrollY, w: r.width, h: r.height,
              d: cs.display, pos: cs.position, fl: cs.cssFloat});
  }
  return {boxes: out, height: document.documentElement.scrollHeight};
}
"""

def chrome(html, w, h, png=None):
    with sync_playwright() as p:
        b = p.chromium.launch(executable_path='/usr/bin/google-chrome', args=['--font-render-hinting=none', '--disable-lcd-text'])
        pg = b.new_page(viewport={'width': w, 'height': h}, java_script_enabled=False)
        pg.route('**/*', lambda r: r.continue_() if r.request.url.startswith('file:') or r.request.url.startswith('data:') else r.abort())
        pg.goto('file://' + os.path.abspath(html), wait_until='load')
        res = pg.evaluate(CHROME_JS)
        if png:
            pg.screenshot(path=png + '_chrome.png', full_page=True, clip=None) if False else pg.screenshot(path=png + '_chrome.png', clip={'x': 0, 'y': 0, 'width': w, 'height': min(3000, res['height'])})
        b.close()
        return res

def mer(html, w, h):
    r = subprocess.run([DUMP, os.path.abspath(html), str(w), str(h)], capture_output=True, timeout=120)
    if r.returncode != 0:
        raise SystemExit('layout_dump hata: ' + r.stderr.decode(errors='replace')[:500])
    return json.loads(r.stdout.decode('utf-8', errors='replace'))

def render(m, w, png, hmax=3000):
    from PIL import Image, ImageDraw, ImageFont
    H = int(min(hmax, max(100, m['height'])))
    bg = m.get('background', 0xFFFFFFFF)
    im = Image.new('RGB', (w, H), ((bg >> 16) & 255, (bg >> 8) & 255, bg & 255))
    dr = ImageDraw.Draw(im, 'RGBA')
    fonts = {}
    def col(c):
        return ((c >> 16) & 255, (c >> 8) & 255, c & 255, (c >> 24) & 255)
    for it in m['items']:
        k = it['k']; x, y, ww, hh = it['x'], it['y'], it['w'], it['h']
        if y > H: continue
        c = it['c']
        if k in (0, 2) and (c >> 24):
            if it['r'] > 0.5: dr.rounded_rectangle([x, y, x + ww, y + hh], radius=it['r'], fill=col(c))
            else: dr.rectangle([x, y, x + ww - 0.01, y + hh - 0.01], fill=col(c))
        elif k == 4 and (c >> 24):
            dr.rectangle([x, y, x + ww, y + hh], outline=col(c), width=max(1, int(it['sw'])))
        elif k in (3, 5):
            dr.rectangle([x, y, x + ww, y + hh], fill=(200, 205, 215, 255), outline=(150, 150, 160, 255))
        elif k == 8:
            g = it.get('g', 0xFF888888)
            dr.rectangle([x, y, x + ww, y + hh], fill=col(g | 0xFF000000))
        elif k == 1:
            fs = max(4, int(round(it.get('fs', 16))))
            f = fonts.get(fs)
            if not f:
                f = fonts[fs] = ImageFont.truetype('/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf', fs)
            dr.text((x, y + (hh - fs * 1.15) / 2), it.get('t', ''), font=f, fill=col(c | (0xFF000000 if not (c >> 24) else 0)))
    im.save(png + '_mer.png')

def compare(cb, mb, top=25, quiet=False):
    C = {b['p']: b for b in cb['boxes']}
    M = {}
    for b in mb['boxes']:
        M.setdefault(b['p'], b)   # ilk kutu (parcali ogeler)
    # cok kucuk/gorunmez kutular (0x0 ikonlar, sr-only) gurultu: karsilastirma disi
    common = [p for p in M if p in C and (C[p]['w'] >= 2 or C[p]['h'] >= 2)]
    def err(p):
        c, m = C[p], M[p]
        return max(abs(c['x'] - m['x']), abs(c['y'] - m['y']), abs(c['w'] - m['w']), abs(c['h'] - m['h']))
    ok = sum(1 for p in common if err(p) <= 3)
    def perr(p):   # konum/genislik hatasi (yukseklik haric)
        c, m = C[p], M[p]
        return max(abs(c['x'] - m['x']), abs(c['y'] - m['y']), abs(c['w'] - m['w']))
    def parent(p):
        return p.rsplit('>', 1)[0] if '>' in p else ''
    def prev_sib(p):
        par, last = parent(p), p.rsplit('>', 1)[-1]
        tag, idx = last.rsplit(':', 1)
        best = None
        for q in common:
            if parent(q) == par and q != p:
                qi = int(q.rsplit(':', 1)[1])
                if qi < int(idx) and (best is None or qi > int(best.rsplit(':', 1)[1])): best = q
        return best
    roots = []
    cs = set(common)
    for p in common:
        if perr(p) <= 4: 
            # yukseklik koku: kendi yuksekligi yanlis, tum cocuklari dogru
            if abs(C[p]['h'] - M[p]['h']) > 4:
                kids = [q for q in common if parent(q) == p]
                if all(err(q) <= 4 for q in kids):
                    roots.append(p)
            continue
        par = parent(p)
        if par in cs and perr(par) > 4: continue
        ps = prev_sib(p)
        if ps and err(ps) > 4: continue
        roots.append(p)
    # Chrome'da blok olup MerEngine'de hic kutusu olmayanlar
    missing = [p for p, c in C.items() if p not in M and c['d'] in ('block', 'flex', 'grid', 'list-item', 'table', 'inline-block', 'inline-flex', 'flow-root') and c['w'] > 2 and c['h'] > 2]
    missing_roots = [p for p in missing if p.rsplit('>', 1)[0] not in set(missing)]
    roots.sort(key=lambda p: (C[p]['y'], p))
    score = ok / max(1, len(common))
    if not quiet:
        print(f'eslesen kutu: {len(common)}  dogru(<=2px): {ok} ({100*score:.1f}%)  sapan kok: {len(roots)}  eksik blok: {len(missing_roots)}')
        print(f'sayfa yuksekligi: chrome {cb["height"]}  mer {mb["height"]:.0f}')
        for p in roots[:top]:
            c, m = C[p], M[p]
            short = '>'.join(p.split('>')[-3:])
            print(f'  {short:60s} {c["d"]:12s} C({c["x"]:.0f},{c["y"]:.0f} {c["w"]:.0f}x{c["h"]:.0f})  M({m["x"]:.0f},{m["y"]:.0f} {m["w"]:.0f}x{m["h"]:.0f})')
        for p in missing_roots[:8]:
            c = C[p]
            print(f'  EKSIK {">".join(p.split(">")[-3:]):54s} {c["d"]:12s} C({c["x"]:.0f},{c["y"]:.0f} {c["w"]:.0f}x{c["h"]:.0f})')
    return score, roots, missing_roots

if __name__ == '__main__':
    ap = argparse.ArgumentParser()
    ap.add_argument('html'); ap.add_argument('--w', type=int, default=1280); ap.add_argument('--h', type=int, default=800)
    ap.add_argument('--png'); ap.add_argument('--top', type=int, default=25)
    a = ap.parse_args()
    cb = chrome(a.html, a.w, a.h, a.png)
    mb = mer(a.html, a.w, a.h)
    if a.png: render(mb, a.w, a.png)
    compare(cb, mb, a.top)
