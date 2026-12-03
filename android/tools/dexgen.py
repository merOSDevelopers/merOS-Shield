# merOS Shield Android: kucuk DEX (Dalvik) uretici - d8 olmadan.
# Siniflarin tum yontemleri "native"dir (mantik libmeros.so'da, JNI ile). Yalnizca kuruculer
# icin iki komutluk kod uretilir: invoke-direct {this, ...} super.<init>(...); return-void
import hashlib
import struct
import zlib

ACC_PUBLIC, ACC_PROTECTED, ACC_NATIVE, ACC_CONSTRUCTOR = 0x1, 0x4, 0x100, 0x10000


def uleb(v):
    out = b""
    while True:
        b = v & 0x7F
        v >>= 7
        if v:
            out += bytes([b | 0x80])
        else:
            return out + bytes([b])


def mutf8(s):
    out = b""
    for ch in s:
        c = ord(ch)
        if c == 0:
            out += b"\xc0\x80"
        elif c < 0x80:
            out += bytes([c])
        elif c < 0x800:
            out += bytes([0xC0 | (c >> 6), 0x80 | (c & 0x3F)])
        elif c < 0x10000:
            out += bytes([0xE0 | (c >> 12), 0x80 | ((c >> 6) & 0x3F), 0x80 | (c & 0x3F)])
        else:  # vekil cift
            c -= 0x10000
            for u in (0xD800 + (c >> 10), 0xDC00 + (c & 0x3FF)):
                out += bytes([0xE0 | (u >> 12), 0x80 | ((u >> 6) & 0x3F), 0x80 | (u & 0x3F)])
    return out


def utf16_key(s):
    return s.encode("utf-16-be")


def shorty_of(desc):
    return "L" if desc[0] in "L[" else desc[0]


def parse_sig(sig):
    """'(ILjava/lang/String;)V' -> (['I','Ljava/lang/String;'], 'V')"""
    assert sig[0] == "("
    i = 1
    params = []
    while sig[i] != ")":
        j = i
        while sig[j] == "[":
            j += 1
        if sig[j] == "L":
            j = sig.index(";", j)
        params.append(sig[i:j + 1])
        i = j + 1
    return params, sig[i + 1:]


class Cls:
    def __init__(self, name, sup, interfaces=(), access=ACC_PUBLIC):
        self.name, self.sup, self.interfaces, self.access = name, sup, list(interfaces), access
        self.fields = []        # (ad, tip, erisim)
        self.ctors = []         # (imza, super imza)
        self.natives = []       # (ad, imza, erisim)
        self.loadlib = None     # <clinit>: System.loadLibrary(ad)

    def field(self, name, typ, access=ACC_PUBLIC):
        self.fields.append((name, typ, access))

    def ctor(self, sig):
        self.ctors.append(sig)

    def native(self, name, sig, access=ACC_PUBLIC):
        self.natives.append((name, sig, access))


def build(classes):
    strings, types, protos, fields, methods = set(), set(), set(), set(), set()

    def T(t):
        strings.add(t)
        types.add(t)
        return t

    def P(sig):
        params, ret = parse_sig(sig)
        T(ret)
        for p in params:
            T(p)
        shorty = shorty_of(ret) + "".join(shorty_of(p) for p in params)
        strings.add(shorty)
        protos.add((shorty, ret, tuple(params)))
        return (shorty, ret, tuple(params))

    def M(cls, name, sig):
        T(cls)
        strings.add(name)
        pr = P(sig)
        methods.add((cls, name, pr))
        return (cls, name, pr)

    for c in classes:
        T(c.name)
        T(c.sup)
        if c.loadlib:
            strings.add(c.loadlib)
            M(c.name, "<clinit>", "()V")
            M("Ljava/lang/System;", "loadLibrary", "(Ljava/lang/String;)V")
        for i in c.interfaces:
            T(i)
        for f in c.fields:
            strings.add(f[0])
            T(f[1])
            fields.add((c.name, f[0], f[1]))
        for sig in c.ctors:
            M(c.name, "<init>", sig)
            M(c.sup, "<init>", sig)
        for n, sig, _ in c.natives:
            M(c.name, n, sig)

    str_list = sorted(strings, key=utf16_key)
    sidx = {s: i for i, s in enumerate(str_list)}
    type_list = sorted(types, key=lambda t: sidx[t])
    tidx = {t: i for i, t in enumerate(type_list)}
    proto_list = sorted(protos, key=lambda p: (tidx[p[1]], [tidx[x] for x in p[2]]))
    pidx = {p: i for i, p in enumerate(proto_list)}
    field_list = sorted(fields, key=lambda f: (tidx[f[0]], sidx[f[1]], tidx[f[2]]))
    fidx = {f: i for i, f in enumerate(field_list)}
    method_list = sorted(methods, key=lambda m: (tidx[m[0]], sidx[m[1]], pidx[m[2]]))
    midx = {m: i for i, m in enumerate(method_list)}

    # --- yerlesim: baslik, kimlik tablolari, sonra veri ---
    n_str, n_typ, n_pro, n_fld, n_met, n_cls = len(str_list), len(type_list), len(proto_list), len(field_list), len(method_list), len(classes)
    off = 0x70
    string_ids_off = off; off += 4 * n_str
    type_ids_off = off; off += 4 * n_typ
    proto_ids_off = off; off += 12 * n_pro
    field_ids_off = off; off += 8 * n_fld
    method_ids_off = off; off += 8 * n_met
    class_defs_off = off; off += 32 * n_cls
    data_off = off

    data = bytearray()

    def align(n):
        while (data_off + len(data)) % n:
            data.append(0)

    def here():
        return data_off + len(data)

    # tur listeleri (parametreler, arayuzler)
    type_lists = {}
    tl_order = []

    def type_list_off(ts):
        ts = tuple(ts)
        if not ts:
            return 0
        if ts not in type_lists:
            type_lists[ts] = None
            tl_order.append(ts)
        return ts
    for p in proto_list:
        type_list_off(p[2])
    for c in classes:
        type_list_off(c.interfaces)
    # kod ogeleri (kurucular)
    code_offs = {}
    align(4)
    code_start = here()
    n_code = 0
    for c in classes:
        for sig in c.ctors:
            params, _ = parse_sig(sig)
            ins = 1 + sum(2 if p in ("J", "D") else 1 for p in params)
            regs = ins
            assert ins <= 5, "en fazla 5 yazmac (35c)"
            regs_list = list(range(ins))
            mi = midx[(c.sup, "<init>", P(sig))]
            a = ins
            g = 0
            r = regs_list + [0] * (5 - len(regs_list))
            insns = struct.pack("<BBHH", 0x70, (a << 4) | g, mi, (r[3] << 12) | (r[2] << 8) | (r[1] << 4) | r[0])
            if a == 5:
                insns = struct.pack("<BBHH", 0x70, (a << 4) | r[4], mi, (r[3] << 12) | (r[2] << 8) | (r[1] << 4) | r[0])
            insns += struct.pack("<H", 0x000E)   # return-void
            align(4)
            code_offs[(c.name, sig)] = here()
            data.extend(struct.pack("<HHHHII", regs, ins, ins, 0, 0, len(insns) // 2))
            data.extend(insns)
            n_code += 1
    for c in classes:
        if c.loadlib:
            insns = struct.pack("<HH", 0x001A, sidx[c.loadlib])                       # const-string v0, "ad"
            insns += struct.pack("<BBHH", 0x71, 0x10, midx[("Ljava/lang/System;", "loadLibrary", P("(Ljava/lang/String;)V"))], 0)  # invoke-static {v0}
            insns += struct.pack("<H", 0x000E)
            align(4)
            code_offs[(c.name, "<clinit>")] = here()
            data.extend(struct.pack("<HHHHII", 1, 0, 1, 0, 0, len(insns) // 2))
            data.extend(insns)
            n_code += 1
    # tur listeleri
    align(4)
    tl_start = here()
    for ts in tl_order:
        align(4)
        type_lists[ts] = here()
        data.extend(struct.pack("<I", len(ts)))
        for t in ts:
            data.extend(struct.pack("<H", tidx[t]))
    # dize verisi
    str_data_start = here()
    str_offs = []
    for s in str_list:
        str_offs.append(here())
        data.extend(uleb(len(s.encode("utf-16-le")) // 2) + mutf8(s) + b"\x00")
    # sinif verisi
    class_data_start = here()
    class_data_offs = []
    for c in classes:
        class_data_offs.append(here())
        inst = sorted(((fidx[(c.name, f[0], f[1])], f[2]) for f in c.fields))
        direct = [(midx[(c.name, "<init>", P(sig))], ACC_PUBLIC | ACC_CONSTRUCTOR, code_offs[(c.name, sig)]) for sig in c.ctors]
        if c.loadlib:
            direct.append((midx[(c.name, "<clinit>", P("()V"))], 0x8 | ACC_CONSTRUCTOR, code_offs[(c.name, "<clinit>")]))
        direct.sort()
        virt = sorted((midx[(c.name, n, P(sig))], acc | ACC_NATIVE, 0) for n, sig, acc in c.natives)
        data.extend(uleb(0) + uleb(len(inst)) + uleb(len(direct)) + uleb(len(virt)))
        prev = 0
        for i, (fi, acc) in enumerate(inst):
            data.extend(uleb(fi - prev if i else fi) + uleb(acc))
            prev = fi
        for group in (direct, virt):
            prev = 0
            for i, (mi, acc, co) in enumerate(group):
                data.extend(uleb(mi - prev if i else mi) + uleb(acc) + uleb(co))
                prev = mi
    # harita
    align(4)
    map_off = here()
    items = [(0x0000, 1, 0), (0x0001, n_str, string_ids_off), (0x0002, n_typ, type_ids_off), (0x0003, n_pro, proto_ids_off)]
    if n_fld:
        items.append((0x0004, n_fld, field_ids_off))
    items += [(0x0005, n_met, method_ids_off), (0x0006, n_cls, class_defs_off)]
    if n_code:
        items.append((0x2001, n_code, code_start))
    if tl_order:
        items.append((0x1001, len(tl_order), tl_start))
    items += [(0x2002, n_str, str_data_start), (0x2000, n_cls, class_data_start), (0x1000, 1, map_off)]
    data.extend(struct.pack("<I", len(items)))
    for t, n, o in items:
        data.extend(struct.pack("<HHII", t, 0, n, o))

    # --- kimlik tablolari ---
    ids = bytearray()
    for o in str_offs:
        ids += struct.pack("<I", o)
    for t in type_list:
        ids += struct.pack("<I", sidx[t])
    for p in proto_list:
        tl = type_lists[tuple(p[2])] if p[2] else 0
        ids += struct.pack("<III", sidx[p[0]], tidx[p[1]], tl)
    for f in field_list:
        ids += struct.pack("<HHI", tidx[f[0]], tidx[f[2]], sidx[f[1]])
    for m in method_list:
        ids += struct.pack("<HHI", tidx[m[0]], pidx[m[2]], sidx[m[1]])
    for i, c in enumerate(classes):
        itf = type_lists[tuple(c.interfaces)] if c.interfaces else 0
        ids += struct.pack("<IIIIIIII", tidx[c.name], c.access, tidx[c.sup], itf, 0xFFFFFFFF, 0, class_data_offs[i], 0)
    assert 0x70 + len(ids) == data_off

    file_size = data_off + len(data)
    header = bytearray(b"dex\n035\x00" + b"\x00" * 4 + b"\x00" * 20)
    header += struct.pack("<IIIII", file_size, 0x70, 0x12345678, 0, 0)
    header += struct.pack("<II", map_off, 0) if False else struct.pack("<I", map_off)
    header += struct.pack("<II", n_str, string_ids_off)
    header += struct.pack("<II", n_typ, type_ids_off)
    header += struct.pack("<II", n_pro, proto_ids_off)
    header += struct.pack("<II", n_fld, field_ids_off if n_fld else 0)
    header += struct.pack("<II", n_met, method_ids_off)
    header += struct.pack("<II", n_cls, class_defs_off)
    header += struct.pack("<II", len(data), data_off)
    assert len(header) == 0x70, len(header)
    dex = bytearray(header + ids + data)
    dex[12:32] = hashlib.sha1(bytes(dex[32:])).digest()
    dex[8:12] = struct.pack("<I", zlib.adler32(bytes(dex[12:])) & 0xFFFFFFFF)
    return bytes(dex)
