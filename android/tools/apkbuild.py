# merOS Shield Android: APK paketleme + APK Signature Scheme v2 imzasi (aapt2/apksigner olmadan)
# Kullanim: apkbuild.py cikti.apk AndroidManifest.xml classes.dex libmeros.so anahtar.pem sertifika.der ikon_klasoru
import hashlib
import struct
import sys
import zipfile
import io
from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import padding

sys.path.insert(0, __file__.rsplit("/", 1)[0])
import axml
import arsc

ICON_XML = ('<adaptive-icon xmlns:android="http://schemas.android.com/apk/res/android">'
            '<background android:drawable="@0x%08x" /><foreground android:drawable="@0x%08x" /></adaptive-icon>')


def lp(b):
    return struct.pack("<I", len(b)) + b


def build_zip(manifest_xml, dex, so, resdir):
    res = [("drawable", "ic_bg", "res/drawable-xxxhdpi-v4/ic_bg.png", 640),
           ("drawable", "ic_fg", "res/drawable-xxxhdpi-v4/ic_fg.png", 640),
           ("mipmap", "ic_launcher", "res/mipmap-anydpi-v26/ic_launcher.xml", 0)]
    table, ids = arsc.build(res)
    icon_xml = axml.encode(ICON_XML % (ids[("drawable", "ic_bg")], ids[("drawable", "ic_fg")]))
    manifest_xml = manifest_xml.replace("@ICON", "@0x%08x" % ids[("mipmap", "ic_launcher")])
    buf = io.BytesIO()
    with zipfile.ZipFile(buf, "w") as z:
        def add(name, data, stored=False, align=4):
            zi = zipfile.ZipInfo(name, date_time=(2026, 10, 24, 12, 0, 0))
            zi.compress_type = zipfile.ZIP_STORED if stored else zipfile.ZIP_DEFLATED
            zi.external_attr = 0o644 << 16
            if stored:   # veri baslangici hizali olsun (resources.arsc icin 4 bayt zorunlu, Android 11+)
                off = buf.tell() + 30 + len(name.encode())
                pad = (-(off + 6)) % align
                zi.extra = struct.pack("<HHH", 0xD935, 2 + pad, align) + b"\x00" * pad   # zipalign bicimi
            z.writestr(zi, data)
        add("AndroidManifest.xml", axml.encode(manifest_xml))
        add("resources.arsc", table, stored=True)
        add("classes.dex", dex)
        add(res[0][2], open(resdir + "/ic_bg.png", "rb").read(), stored=True)
        add(res[1][2], open(resdir + "/ic_fg.png", "rb").read(), stored=True)
        add(res[2][2], icon_xml)
        add("lib/arm64-v8a/libmeros.so", so)
    return buf.getvalue()


def eocd_offset(data):
    i = data.rfind(b"PK\x05\x06")
    assert i >= 0
    return i


def chunk_digest(parts):
    digests = []
    for p in parts:
        for i in range(0, len(p), 1 << 20):
            c = p[i:i + (1 << 20)]
            digests.append(hashlib.sha256(b"\xa5" + struct.pack("<I", len(c)) + c).digest())
    return hashlib.sha256(b"\x5a" + struct.pack("<I", len(digests)) + b"".join(digests)).digest()


def sign_v2(apk, key_pem, cert_der):
    key = serialization.load_pem_private_key(key_pem, password=None)
    e = eocd_offset(apk)
    cd_off = struct.unpack("<I", apk[e + 16:e + 20])[0]
    entries, cd, eocd = apk[:cd_off], apk[cd_off:e], apk[e:]
    digest = chunk_digest([entries, cd, eocd])   # EOCD'deki CD konumu = imza blogunun konumu (degismez)
    ALG = 0x0103   # RSASSA-PKCS1-v1_5 + SHA2-256
    digests = lp(lp(struct.pack("<I", ALG) + lp(digest)))
    certs = lp(lp(cert_der))
    signed_data = digests + certs + lp(b"")
    sig = key.sign(signed_data, padding.PKCS1v15(), hashes.SHA256())
    pub = key.public_key().public_bytes(serialization.Encoding.DER, serialization.PublicFormat.SubjectPublicKeyInfo)
    signer = lp(signed_data) + lp(lp(struct.pack("<I", ALG) + lp(sig))) + lp(pub)
    v2 = lp(lp(signer))
    pair = struct.pack("<Q", 4 + len(v2)) + struct.pack("<I", 0x7109871A) + v2
    size = len(pair) + 8 + 16
    block = struct.pack("<Q", size) + pair + struct.pack("<Q", size) + b"APK Sig Block 42"
    new_eocd = bytearray(eocd)
    new_eocd[16:20] = struct.pack("<I", cd_off + len(block))
    return entries + block + cd + bytes(new_eocd)


def main():
    out, manifest, dex, so, key, cert, resdir = sys.argv[1:8]
    apk = build_zip(open(manifest, encoding="utf-8").read(), open(dex, "rb").read(), open(so, "rb").read(), resdir)
    signed = sign_v2(apk, open(key, "rb").read(), open(cert, "rb").read())
    open(out, "wb").write(signed)
    print("APK:", out, len(signed), "bayt")


if __name__ == "__main__":
    main()
