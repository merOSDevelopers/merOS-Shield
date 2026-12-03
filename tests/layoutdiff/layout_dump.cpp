// MerEngine yerlesim dokumu (Linux/WSL gelistirme araci): HTML -> DOM -> CSS -> stil -> yerlesim
// Kullanim: layout_dump sayfa.html [genislik] [yukseklik] > cikti.json
// Metin olcumu FreeType + Liberation yazi tipleriyle (Chrome karsilastirmasi ayni yazi tiplerini zorlar).
// Cikti: {"boxes":[{"p":yol,"x","y","w","h"}], "items":[cizim listesi], "height":...}
#include <ft2build.h>
#include FT_FREETYPE_H
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <unordered_map>
#include "../../src/css.h"
#include "../../src/dom.h"
#include "../../src/layout.h"
#include "../../src/style.h"
#include "../../src/util.h"

using namespace mer;

static std::string ReadFile(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return {};
    std::stringstream ss; ss << f.rdbuf();
    return ss.str();
}

class FtMeasurer : public ITextMeasurer {
public:
    FT_Library lib = nullptr;
    struct Face { FT_Face f; float size; float asc, desc, gap; };
    std::vector<Face> fonts;
    std::map<std::string, FT_Face> faces;
    std::map<std::string, int> keys;
    std::unordered_map<std::wstring, float> cache;
    FtMeasurer() { FT_Init_FreeType(&lib); }
    FT_Face Get(const std::string& file) {
        auto it = faces.find(file);
        if (it != faces.end()) return it->second;
        FT_Face f = nullptr;
        if (FT_New_Face(lib, file.c_str(), 0, &f)) f = nullptr;
        faces[file] = f;
        return f;
    }
    int Font(const Style& s) override {
        std::wstring fam = ToLower(s.family);
        bool mono = fam.find(L"mono") != std::wstring::npos || fam.find(L"courier") != std::wstring::npos || fam.find(L"consol") != std::wstring::npos;
        std::string base = mono ? "LiberationMono" : "LiberationSans";
        bool bold = s.weight >= 600;
        std::string var = bold && s.italic ? "-BoldItalic" : bold ? "-Bold" : s.italic ? "-Italic" : "-Regular";
        std::string file = "/usr/share/fonts/truetype/liberation/" + base + var + ".ttf";
        float size = std::max(1.f, s.fontSize);
        std::string key = file + "|" + std::to_string(int(size * 64));
        auto it = keys.find(key);
        if (it != keys.end()) return it->second;
        FT_Face f = Get(file);
        Face e{f, size, 0.9f, 0.21f, 0.03f};
        if (f) {
            float u = float(f->units_per_EM);
            e.asc = float(f->ascender) / u; e.desc = float(-f->descender) / u;
            e.gap = std::max(0.f, float(f->height - f->ascender + f->descender) / u);
        }
        fonts.push_back(e);
        int id = int(fonts.size()) - 1;
        keys[key] = id;
        return id;
    }
    float Width(int font, const std::wstring& text) override {
        if (font < 0 || size_t(font) >= fonts.size() || text.empty()) return 0;
        std::wstring k = std::to_wstring(font) + L"\x1" + text;
        auto it = cache.find(k);
        if (it != cache.end()) return it->second;
        Face& e = fonts[size_t(font)];
        float w = 0;
        if (e.f) {
            FT_Set_Char_Size(e.f, 0, FT_F26Dot6(e.size * 64), 72, 72);
            FT_UInt prev = 0;
            for (size_t i = 0; i < text.size(); i++) {
                uint32_t c = text[i];
                FT_UInt g = FT_Get_Char_Index(e.f, c);
                if (!g) { w += e.size * 0.5f; prev = 0; continue; }
                if (prev && FT_HAS_KERNING(e.f)) {
                    FT_Vector kv;
                    if (!FT_Get_Kerning(e.f, prev, g, FT_KERNING_UNFITTED, &kv)) w += float(kv.x) / 64.f;
                }
                if (!FT_Load_Glyph(e.f, g, FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP)) w += float(e.f->glyph->linearHoriAdvance) / 65536.f;
                prev = g;
            }
        } else w = float(text.size()) * e.size * 0.5f;
        cache[k] = w;
        return w;
    }
    FontMetrics Metrics(int font) override {
        if (font < 0 || size_t(font) >= fonts.size()) return FontMetrics();
        Face& e = fonts[size_t(font)];
        FontMetrics m;
        m.height = (e.asc + e.desc + e.gap) * e.size;
        m.baseline = (e.gap / 2 + e.asc) * e.size;
        m.space = Width(font, L" ");
        return m;
    }
};

// Resim dosyasinin dogal boyutu (PNG/GIF/JPEG/SVG basligi); bulunamazsa 300x150 (Chrome tarafi da ayni yer tutucuyu kullanir)
static bool ImageDims(const std::string& file, float& w, float& h) {
    std::string d = ReadFile(file);
    if (d.size() < 24) return false;
    const unsigned char* b = reinterpret_cast<const unsigned char*>(d.data());
    if (!memcmp(b, "\x89PNG", 4)) { w = float((b[16] << 24) | (b[17] << 16) | (b[18] << 8) | b[19]); h = float((b[20] << 24) | (b[21] << 16) | (b[22] << 8) | b[23]); return true; }
    if (!memcmp(b, "GIF8", 4)) { w = float(b[6] | (b[7] << 8)); h = float(b[8] | (b[9] << 8)); return true; }
    if (b[0] == 0xFF && b[1] == 0xD8) {
        size_t i = 2;
        while (i + 9 < d.size()) {
            if (b[i] != 0xFF) { i++; continue; }
            unsigned m = b[i + 1];
            if (m >= 0xC0 && m <= 0xCF && m != 0xC4 && m != 0xC8 && m != 0xCC) { h = float((b[i + 5] << 8) | b[i + 6]); w = float((b[i + 7] << 8) | b[i + 8]); return true; }
            i += 2 + ((b[i + 2] << 8) | b[i + 3]);
        }
        return false;
    }
    if (!memcmp(b, "RIFF", 4) && d.size() > 30 && !memcmp(b + 8, "WEBP", 4)) {
        if (!memcmp(b + 12, "VP8 ", 4)) { w = float((b[26] | (b[27] << 8)) & 0x3FFF); h = float((b[28] | (b[29] << 8)) & 0x3FFF); return true; }
        if (!memcmp(b + 12, "VP8L", 4)) { uint32_t v = b[21] | (b[22] << 8) | (b[23] << 16) | (uint32_t(b[24]) << 24); w = float((v & 0x3FFF) + 1); h = float(((v >> 14) & 0x3FFF) + 1); return true; }
        if (!memcmp(b + 12, "VP8X", 4)) { w = float(1 + (b[24] | (b[25] << 8) | (b[26] << 16))); h = float(1 + (b[27] | (b[28] << 8) | (b[29] << 16))); return true; }
    }
    // SVG: <svg width= height= viewBox=>
    size_t sp = d.find("<svg");
    if (sp != std::string::npos) {
        size_t e = d.find('>', sp);
        std::string tag = d.substr(sp, e - sp);
        auto attr = [&](const char* n) -> std::string {
            std::string k = std::string(" ") + n + "=";
            size_t a = tag.find(k);
            if (a == std::string::npos) return "";
            a += k.size();
            char q = tag[a];
            if (q != '"' && q != '\'') return "";
            size_t z = tag.find(q, a + 1);
            return tag.substr(a + 1, z - a - 1);
        };
        std::string ws = attr("width"), hs = attr("height"), vb = attr("viewBox");
        float vw = 0, vh = 0;
        if (!vb.empty()) { float a, c; sscanf(vb.c_str(), "%f %f %f %f", &a, &c, &vw, &vh); if (vw <= 0) sscanf(vb.c_str(), "%f,%f,%f,%f", &a, &c, &vw, &vh); }
        float fw = ws.empty() || ws.find('%') != std::string::npos ? 0 : float(atof(ws.c_str()));
        float fh = hs.empty() || hs.find('%') != std::string::npos ? 0 : float(atof(hs.c_str()));
        if (fw > 0 && fh > 0) { w = fw; h = fh; return true; }
        if (vw > 0 && vh > 0) {
            if (fw > 0) { w = fw; h = fw * vh / vw; return true; }
            if (fh > 0) { h = fh; w = fh * vw / vh; return true; }
            w = 300; h = 300 * vh / vw; return true;   // Chrome: genisligi olmayan SVG 300px'e olceklenir? (yaklasik)
        }
        w = 300; h = 150; return true;
    }
    return false;
}

class Imgs : public IImageProvider {
public:
    std::string dir;
    bool Lookup(const Node* img, float& w, float& h, std::wstring& key) override {
        auto* src = img->Attr(L"src");
        if (!src || src->empty()) return false;
        w = 300; h = 150; key = *src;
        std::string s = ToUtf8(*src);
        size_t q = s.find_first_of("?#"); if (q != std::string::npos) s.resize(q);
        if (s.find("://") == std::string::npos && s.rfind("data:", 0) != 0) {
            float iw, ih;
            if (ImageDims(s[0] == '/' ? s : dir + s, iw, ih) && iw > 0 && ih > 0) { w = iw; h = ih; }
        }
        return true;
    }
};

static std::string J(const std::wstring& s) {
    std::string u = ToUtf8(s), o = "\"";
    for (char c : u) {
        if (c == '"' || c == '\\') { o += '\\'; o += c; }
        else if ((unsigned char)c < 0x20) { char b[8]; snprintf(b, 8, "\\u%04x", c); o += b; }
        else o += c;
    }
    return o + "\"";
}

static std::wstring PathOf(const Node* n) {
    std::vector<std::wstring> parts;
    while (n && n->kind == Node::Elem) {
        const Node* p = n->parent;
        int idx = 0;
        if (p) for (auto& k : p->kids) { if (k.get() == n) break; if (k->kind == Node::Elem) idx++; }
        parts.push_back(n->name + L":" + std::to_wstring(idx));
        n = p;
    }
    std::wstring r;
    for (size_t i = parts.size(); i-- > 0;) { r += parts[i]; if (i) r += L">"; }
    return r;
}

int main(int argc, char** argv) {
    if (argc < 2) { fprintf(stderr, "kullanim: layout_dump sayfa.html [genislik] [yukseklik]\n"); return 2; }
    std::string path = argv[1];
    float vw = argc > 2 ? float(atof(argv[2])) : 1280, vh = argc > 3 ? float(atof(argv[3])) : 800;
    std::string dir = path.substr(0, path.find_last_of('/') + 1);
    std::string raw = ReadFile(path);
    std::wstring html = FromUtf8(reinterpret_cast<const uint8_t*>(raw.data()), raw.size());
    auto doc = ParseHTML(html);
    std::map<std::wstring, std::wstring> cssFiles;
    auto load = [&](const std::wstring& href, const std::string& baseDir) -> std::wstring {
        std::string h = ToUtf8(href);
        size_t q = h.find_first_of("?#"); if (q != std::string::npos) h.resize(q);
        if (h.find("://") != std::string::npos || h.rfind("//", 0) == 0) return L"";
        std::string full = h[0] == '/' ? h : baseDir + h;
        std::string t = ReadFile(full);
        return FromUtf8(reinterpret_cast<const uint8_t*>(t.data()), t.size());
    };
    StyleSheet sh;
    sh.vw = vw; sh.vh = vh;
    std::wstring baseUrl = L"file://" + FromUtf8(reinterpret_cast<const uint8_t*>(dir.data()), dir.size());
    sh.pageBase = baseUrl;
    sh.importer = [&](const std::wstring& url) -> const std::wstring* {
        auto it = cssFiles.find(url);
        if (it != cssFiles.end()) return &it->second;
        std::wstring u = url;
        if (StartsWith(u, L"file://")) u = u.substr(7);
        std::string p = ToUtf8(u);
        std::string t = ReadFile(p);
        cssFiles[url] = FromUtf8(reinterpret_cast<const uint8_t*>(t.data()), t.size());
        return &cssFiles[url];
    };
    // belge sirasiyla <style> ve <link rel=stylesheet>
    std::vector<Node*> st{doc->root.get()};
    while (!st.empty()) {
        Node* n = st.back(); st.pop_back();
        if (n->kind == Node::Elem) {
            if (n->name == L"style") {
                const std::wstring* m = n->Attr(L"media");
                if (!m || MediaMatches(*m, vw, vh)) sh.Add(StyleText(n), baseUrl);
                continue;
            }
            if (n->name == L"link") {
                auto* rel = n->Attr(L"rel"); auto* href = n->Attr(L"href");
                if (rel && href && ToLower(*rel).find(L"stylesheet") != std::wstring::npos) {
                    const std::wstring* m = n->Attr(L"media");
                    if (!m || MediaMatches(*m, vw, vh)) {
                        std::string h = ToUtf8(*href);
                        std::string hd = h.find('/') != std::string::npos ? dir + h.substr(0, h.find_last_of('/') + 1) : dir;
                        std::wstring css = load(*href, dir);
                        sh.Add(css, L"file://" + FromUtf8(reinterpret_cast<const uint8_t*>(hd.data()), hd.size()));
                    }
                }
            }
        }
        for (size_t i = n->kids.size(); i-- > 0;) st.push_back(n->kids[i].get());
    }
    sh.BuildIndex();
    StyleContext ctx; ctx.vw = vw; ctx.vh = vh; ctx.scripting = false;
    auto styles = ComputeStyles(*doc, sh, ctx);
    FtMeasurer fm;
    Imgs im;
    im.dir = dir;
    PageLayout pl;
    LayoutPage(*doc, styles, vw, fm, pl, &im, vh);
    // id -> dugum
    std::unordered_map<int, const Node*> byId;
    std::vector<const Node*> q{doc->root.get()};
    while (!q.empty()) { const Node* n = q.back(); q.pop_back(); if (n->id >= 0) byId[n->id] = n; for (auto& k : n->kids) q.push_back(k.get()); }
    printf("{\"height\":%.1f,\"background\":%u,\"boxes\":[", pl.height, pl.background);
    bool first = true;
    for (auto& d : pl.items) {
        if (d.kind != DisplayItem::Box || d.node < 0) continue;
        auto it = byId.find(d.node);
        if (it == byId.end()) continue;
        printf("%s{\"p\":%s,\"x\":%.1f,\"y\":%.1f,\"w\":%.1f,\"h\":%.1f}", first ? "" : ",", J(PathOf(it->second)).c_str(), d.x, d.y, d.w, d.h);
        first = false;
    }
    printf("],\"items\":[");
    first = true;
    for (auto& d : pl.items) {
        if (d.kind == DisplayItem::Box) continue;
        printf("%s{\"k\":%d,\"x\":%.1f,\"y\":%.1f,\"w\":%.1f,\"h\":%.1f,\"c\":%u,\"r\":%.1f,\"sw\":%.1f", first ? "" : ",", int(d.kind), d.x, d.y, d.w, d.h, d.color, d.radius, d.sw);
        if (d.kind == DisplayItem::Text) {
            float fs = d.font >= 0 && size_t(d.font) < fm.fonts.size() ? fm.fonts[size_t(d.font)].size : 16;
            printf(",\"t\":%s,\"fs\":%.1f", J(d.text).c_str(), fs);
        }
        if (d.kind == DisplayItem::Gradient && d.grad && !d.grad->stops.empty()) printf(",\"g\":%u", d.grad->stops[0].color);
        printf("}");
        first = false;
    }
    printf("]}\n");
    return 0;
}
