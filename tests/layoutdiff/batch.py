#!/usr/bin/env python3
"""Toplu karsilastirma: batch.py liste.txt [--w 1280] -> sayfa basina puan + en sik kok hata turleri"""
import sys, os, json, collections, argparse
sys.path.insert(0, os.path.dirname(__file__))
import diff
from playwright.sync_api import sync_playwright

ap = argparse.ArgumentParser(); ap.add_argument('lst'); ap.add_argument('--w', type=int, default=1280); ap.add_argument('--out', default='/tmp/batch.json')
a = ap.parse_args()
pages = [l.strip() for l in open(a.lst) if l.strip()]
res = []
with sync_playwright() as p:
    b = p.chromium.launch(executable_path='/usr/bin/google-chrome', args=['--font-render-hinting=none'])
    for html in pages:
        try:
            pg = b.new_page(viewport={'width': a.w, 'height': 800}, java_script_enabled=False)
            pg.route('**/*', lambda r: r.continue_() if r.request.url.startswith(('file:', 'data:')) else r.abort())
            pg.goto('file://' + os.path.abspath(html), wait_until='load', timeout=20000)
            cb = pg.evaluate(diff.CHROME_JS)
            pg.close()
            mb = diff.mer(html, a.w, 800)
            score, roots, miss = diff.compare(cb, mb, quiet=True)
            C = {x['p']: x for x in cb['boxes']}
            res.append({'page': html, 'score': score, 'roots': len(roots), 'miss': len(miss), 'ch': cb['height'], 'mh': mb['height'],
                        'rootkinds': [C[r]['d'] + '/' + C[r]['pos'] + '/' + C[r]['fl'] for r in roots]})
            print(f'{100*score:5.1f}%  kok {len(roots):3d}  eksik {len(miss):3d}  yuk C{cb["height"]:6.0f} M{mb["height"]:6.0f}  {html}', flush=True)
        except Exception as e:
            print('HATA', html, str(e)[:200], flush=True)
    b.close()
json.dump(res, open(a.out, 'w'))
k = collections.Counter(x for r in res for x in r['rootkinds'])
print('ortalama puan: %.1f%%' % (100 * sum(r['score'] for r in res) / max(1, len(res))))
print('kok hata turleri:', k.most_common(12))
