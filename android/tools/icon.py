# merOS Shield Android: uyarlanabilir uygulama ikonu katmanlari (on plan + arka plan), 432x432 PNG
# Kullanim: icon.py cikti_klasoru
import math
import sys
from PIL import Image, ImageDraw, ImageFilter

S = 432          # 108dp @ xxxhdpi
K = 4            # kenar yumusatma icin buyuk cizim
N = S * K


def lerp(a, b, t):
    return tuple(int(a[i] + (b[i] - a[i]) * t) for i in range(len(a)))


def background():
    img = Image.new("RGB", (S, S))
    c0, c1 = (40, 86, 255), (124, 58, 237)
    px = img.load()
    for y in range(S):
        for x in range(S):
            t = (x + y) / (2 * S - 2)
            r = lerp(c0, c1, t)
            # sol ust kosede hafif parilti
            g = max(0.0, 1 - math.hypot(x - S * 0.25, y - S * 0.2) / (S * 0.75)) * 0.22
            px[x, y] = tuple(min(255, int(v + (255 - v) * g)) for v in r)
    return img


def shield_points(cx, top, w, h):
    half = w / 2
    side = top + h * 0.40
    rc = w * 0.10
    pts = []
    def bez(p0, p1, p2, n=40):
        for i in range(1, n + 1):
            t = i / n
            yield ((1 - t) ** 2 * p0[0] + 2 * (1 - t) * t * p1[0] + t * t * p2[0],
                   (1 - t) ** 2 * p0[1] + 2 * (1 - t) * t * p1[1] + t * t * p2[1])
    pts.append((cx - half + rc, top))
    pts.append((cx + half - rc, top))
    pts += list(bez((cx + half - rc, top), (cx + half, top), (cx + half, top + rc)))
    pts.append((cx + half, side))
    pts += list(bez((cx + half, side), (cx + half, top + h * 0.80), (cx, top + h)))
    pts += list(bez((cx, top + h), (cx - half, top + h * 0.80), (cx - half, side)))
    pts.append((cx - half, top + rc))
    pts += list(bez((cx - half, top + rc), (cx - half, top), (cx - half + rc, top)))
    return pts


def foreground():
    img = Image.new("RGBA", (N, N), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    cx = N / 2
    w, h = N * 0.50, N * 0.58
    top = N / 2 - h / 2
    # yumusak golge
    sh = Image.new("RGBA", (N, N), (0, 0, 0, 0))
    ImageDraw.Draw(sh).polygon(shield_points(cx, top + N * 0.02, w, h), fill=(10, 10, 60, 90))
    sh = sh.filter(ImageFilter.GaussianBlur(N * 0.02))
    img.alpha_composite(sh)
    d.polygon(shield_points(cx, top, w, h), fill=(255, 255, 255, 255))
    # "m": tek cizgi (dikme, kemer, dikme, kemer, dikme)
    col = (58, 72, 245, 255)
    sw = N * 0.055
    mw = w * 0.54
    x0 = cx - mw / 2
    r = mw / 4
    y0 = top + h * 0.30
    y1 = top + h * 0.64
    pts = [(x0, y1), (x0, y0 + r)]
    for k in range(2):
        ax = x0 + 2 * r * k + r
        for i in range(1, 41):
            a = math.pi + math.pi * i / 40
            pts.append((ax + r * math.cos(a), y0 + r + r * math.sin(a)))
        pts.append((ax + r, y1))
        if k == 0:
            pts.append((ax + r, y0 + r))
    # yuvarlak uclu kalin cizgi: yol boyunca daire damgala
    for (ax, ay), (bx, by) in zip(pts, pts[1:]):
        n = max(1, int(math.hypot(bx - ax, by - ay) / 2))
        for i in range(n + 1):
            x, y = ax + (bx - ax) * i / n, ay + (by - ay) * i / n
            d.ellipse([x - sw / 2, y - sw / 2, x + sw / 2, y + sw / 2], fill=col)
    for x in (x0, x0 + 2 * r, x0 + 4 * r):
        d.ellipse([x - sw / 2, y1 - sw / 2, x + sw / 2, y1 + sw / 2], fill=col)
    return img.resize((S, S), Image.LANCZOS)


if __name__ == "__main__":
    out = sys.argv[1]
    background().save(out + "/ic_bg.png", optimize=True)
    fg = foreground()
    fg.save(out + "/ic_fg.png", optimize=True)
    # onizleme: daire maske ile
    prev = background().convert("RGBA")
    prev.alpha_composite(fg)
    m = Image.new("L", (S, S), 0)
    ImageDraw.Draw(m).ellipse([0, 0, S, S], fill=255)
    prev.putalpha(m)
    prev.save(out + "/ic_preview.png")
