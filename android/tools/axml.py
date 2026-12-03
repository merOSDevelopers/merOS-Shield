# merOS Shield Android: AndroidManifest.xml -> ikili AXML (aapt2 olmadan)
# Desteklenen: android: ad alani, dize / tamsayi / mantiksal / kaynak (@0x...) degerleri.
import struct
import xml.etree.ElementTree as ET

ANDROID_NS = "http://schemas.android.com/apk/res/android"

# android.R.attr (android.jar'dan, javap ile)
ATTR_IDS = {
    "theme": 16842752, "label": 16842753, "icon": 16842754, "name": 16842755, "hasCode": 16842764,
    "exported": 16842768, "launchMode": 16842781, "configChanges": 16842783, "scheme": 16842791,
    "minSdkVersion": 16843276, "versionCode": 16843291, "versionName": 16843292, "windowSoftInputMode": 16843307,
    "targetSdkVersion": 16843376, "hardwareAccelerated": 16843475, "largeHeap": 16843610,
    "extractNativeLibs": 16844010, "drawable": 16843161, "roundIcon": 16844076, "usesCleartextTraffic": 16844012,
}
TYPE_REFERENCE, TYPE_STRING, TYPE_INT_DEC, TYPE_INT_HEX, TYPE_BOOLEAN = 0x01, 0x03, 0x10, 0x11, 0x12


def _typed(value):
    """Ozellik metnini (tip, veri) cevirir. Dize ise None."""
    v = value.strip()
    if v in ("true", "false"):
        return TYPE_BOOLEAN, 0xFFFFFFFF if v == "true" else 0
    if v.startswith("@0x"):
        return TYPE_REFERENCE, int(v[1:], 16)
    if v.startswith("0x"):
        return TYPE_INT_HEX, int(v, 16)
    if v.lstrip("-").isdigit():
        return TYPE_INT_DEC, int(v) & 0xFFFFFFFF
    return None


def encode(xml_text):
    root = ET.fromstring(xml_text)
    # dize havuzu: once kaynak kimligi olan ozellik adlari (sira = kaynak haritasi)
    attr_names = []
    others = []

    def walk(e):
        for k in e.attrib:
            if k.startswith("{" + ANDROID_NS + "}"):
                n = k.split("}")[1]
                if n not in attr_names:
                    attr_names.append(n)
        for c in e:
            walk(c)
    walk(root)
    strings = list(attr_names)

    def sidx(s):
        if s not in strings:
            strings.append(s)
        return strings.index(s)

    sidx("android")
    sidx(ANDROID_NS)
    body = []

    def elem(e, depth):
        tag = e.tag
        attrs = []
        for k, v in e.attrib.items():
            if k.startswith("{"):
                ns, n = k[1:].split("}")
                attrs.append((sidx(ns), sidx(n), v, n))
            else:
                attrs.append((0xFFFFFFFF, sidx(k), v, k))
        # ozellikler kaynak kimligine gore sirali olmali (Android ikili arama yapar)
        def key(a):
            return ATTR_IDS.get(a[3], 0x7FFFFFFF) if a[0] != 0xFFFFFFFF else 0x7FFFFFFF + a[1]
        attrs.sort(key=key)
        name_i = sidx(tag)
        abytes = b""
        for ns, n, v, _ in attrs:
            t = _typed(v)
            if t is None:
                raw = sidx(v)
                abytes += struct.pack("<IIIHBBI", ns, n, raw, 8, 0, TYPE_STRING, raw)
            else:
                abytes += struct.pack("<IIIHBBI", ns, n, 0xFFFFFFFF, 8, 0, t[0], t[1])
        ext = struct.pack("<IIHHHHHH", 0xFFFFFFFF, name_i, 0x14, 0x14, len(attrs), 0, 0, 0)
        node = struct.pack("<HHI", 0x0102, 0x10, 0x10 + len(ext) + len(abytes)) + struct.pack("<II", 1, 0xFFFFFFFF) + ext + abytes
        body.append(node)
        for c in e:
            elem(c, depth + 1)
        endx = struct.pack("<II", 0xFFFFFFFF, name_i)
        body.append(struct.pack("<HHI", 0x0103, 0x10, 0x18) + struct.pack("<II", 1, 0xFFFFFFFF) + endx)

    ns_start = struct.pack("<HHI", 0x0100, 0x10, 0x18) + struct.pack("<II", 1, 0xFFFFFFFF) + struct.pack("<II", strings.index("android"), strings.index(ANDROID_NS))
    elem(root, 0)
    ns_end = struct.pack("<HHI", 0x0101, 0x10, 0x18) + struct.pack("<II", 1, 0xFFFFFFFF) + struct.pack("<II", strings.index("android"), strings.index(ANDROID_NS))

    # UTF-16 dize havuzu
    data = b""
    offs = []
    for s in strings:
        offs.append(len(data))
        u = s.encode("utf-16-le")
        n = len(s.encode("utf-16-le")) // 2
        data += struct.pack("<H", n) + u + b"\x00\x00"
    while len(data) % 4:
        data += b"\x00"
    hdr_size = 0x1C
    strings_start = hdr_size + 4 * len(strings)
    pool = struct.pack("<HHIIIIII", 0x0001, hdr_size, strings_start + len(data), len(strings), 0, 0, strings_start, 0)
    pool += b"".join(struct.pack("<I", o) for o in offs) + data
    resmap = struct.pack("<HHI", 0x0180, 8, 8 + 4 * len(attr_names)) + b"".join(struct.pack("<I", ATTR_IDS[n]) for n in attr_names)
    content = pool + resmap + ns_start + b"".join(body) + ns_end
    return struct.pack("<HHI", 0x0003, 8, 8 + len(content)) + content


if __name__ == "__main__":
    import sys
    open(sys.argv[2], "wb").write(encode(open(sys.argv[1], encoding="utf-8").read()))
