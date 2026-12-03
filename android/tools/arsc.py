# merOS Shield Android: kucuk resources.arsc ureticisi (aapt2 olmadan)
# Kaynaklar: [(tur, ad, dosya_yolu, yogunluk)] -> 0x7fTTEEEE kimlikleri tur/ekleme sirasina gore
import struct


def _pool(strings, utf8=True):
    data = b""
    offs = []
    for s in strings:
        offs.append(len(data))
        if utf8:
            b = s.encode("utf-8")
            n16 = len(s.encode("utf-16-le")) // 2
            data += bytes([n16]) if n16 < 0x80 else struct.pack(">H", 0x8000 | n16)
            data += bytes([len(b)]) if len(b) < 0x80 else struct.pack(">H", 0x8000 | len(b))
            data += b + b"\x00"
        else:
            b = s.encode("utf-16-le")
            data += struct.pack("<H", len(b) // 2) + b + b"\x00\x00"
    while len(data) % 4:
        data += b"\x00"
    hdr = 28
    strings_start = hdr + 4 * len(strings)
    size = strings_start + len(data)
    return struct.pack("<HHIIIIII", 0x0001, hdr, size, len(strings), 0, 0x100 if utf8 else 0, strings_start, 0) + \
        b"".join(struct.pack("<I", o) for o in offs) + data


def _config(density=0):
    c = bytearray(64)
    struct.pack_into("<I", c, 0, 64)
    struct.pack_into("<H", c, 14, density)
    return bytes(c)


def build(resources, package="com.meros.shield"):
    """resources: [(tur, ad, yol, yogunluk)]. Doner: (arsc_bayt, {(tur, ad): kimlik})"""
    types = []
    for t, _, _, _ in resources:
        if t not in types:
            types.append(t)
    values = [r[2] for r in resources]
    keys = []
    for _, n, _, _ in resources:
        if n not in keys:
            keys.append(n)
    ids = {}
    chunks = b""
    for ti, t in enumerate(types):
        ents = [r for r in resources if r[0] == t]
        # yogunluga gore yapilandirma gruplari (her kaynak tek yapilandirmada)
        n = len(ents)
        spec = struct.pack("<HHIBBHI", 0x0202, 16, 16 + 4 * n, ti + 1, 0, 0, n) + struct.pack("<" + "I" * n, *([0x100 if e[3] else 0 for e in ents]))
        chunks += spec
        for dens in sorted(set(e[3] for e in ents)):
            offs = []
            body = b""
            for e in ents:
                if e[3] != dens:
                    offs.append(0xFFFFFFFF)
                    continue
                offs.append(len(body))
                body += struct.pack("<HHI", 8, 0, keys.index(e[1]))
                body += struct.pack("<HBBI", 8, 0, 0x03, values.index(e[2]))
            hdr = 20 + 64
            start = hdr + 4 * n
            chunks += struct.pack("<HHIBBHII", 0x0201, hdr, start + len(body), ti + 1, 0, 0, n, start) + _config(dens) + \
                struct.pack("<" + "I" * n, *offs) + body
        for ei, e in enumerate(ents):
            ids[(t, e[1])] = 0x7F000000 | ((ti + 1) << 16) | ei
    tpool = _pool(types, utf8=False)
    kpool = _pool(keys, utf8=False)
    name = package.encode("utf-16-le")[:254].ljust(256, b"\x00")
    phdr = 288
    pkg_body = tpool + kpool + chunks
    pkg = struct.pack("<HHII", 0x0200, phdr, phdr + len(pkg_body), 0x7F) + name + \
        struct.pack("<IIIII", phdr, len(types), phdr + len(tpool), len(keys), 0) + pkg_body
    vpool = _pool(values)
    table = struct.pack("<HHII", 0x0002, 12, 12 + len(vpool) + len(pkg), 1) + vpool + pkg
    return table, ids
