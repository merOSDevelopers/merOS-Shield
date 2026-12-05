// merOS Shield - merRx: merJS'in kendi ECMAScript duzenli ifade motoru
//
// Neden: MSVC std::wregex (1) uzun girdilerde ozyinelemeden yigin tasmasi yapar, (2) cok yavastir,
// (3) geriye bakma (?<= ?<!), m (cok satir), s, y, d bayraklarini ve Unicode ozelliklerini desteklemez.
//
// Tasarim: desen once AST'ye ayristirilir, sonra bayt koduna derlenir. Eslestirici acik bir geri izleme
// yigini kullanir (C++ ozyinelemesi yalnizca ic ice bakma (lookaround) derinligi kadar). Adim butcesi
// felaket geri izlemeyi (catastrophic backtracking) keser. Desteklenmeyen nadir yapilarda (v bayragi kume
// islemleri, bilinmeyen \p{...}) Unsupported atilir ve cagiran eski std::regex yoluna duser.
#pragma once
#include <algorithm>
#include <cstdint>
#include <cwchar>
#include <cwctype>
#include <cstring>
#include <memory>
#include <string>
#include <vector>
#include "js_regex_tables.h"

namespace mer {
namespace js {
namespace rx {

struct Unsupported { std::wstring why; };
struct SyntaxErr { std::wstring msg; };
struct TooComplex {};

constexpr uint32_t kInf = 0xFFFFFFFFu;

// ---------------- Karakter kumeleri ----------------
struct Range { uint32_t lo, hi; };

struct CharSet {
    std::vector<Range> r;      // sirali, birlesik
    uint64_t ascii[2] = {0, 0};
    bool neg = false;
    void Add(uint32_t lo, uint32_t hi) { if (lo <= hi) r.push_back({lo, hi}); }
    void AddSet(const CharSet& o) {
        if (!o.neg) { r.insert(r.end(), o.r.begin(), o.r.end()); return; }
        CharSet t = o; t.Normalize(); uint32_t prev = 0;
        for (auto& x : t.r) { if (x.lo > prev) Add(prev, x.lo - 1); prev = x.hi + 1; }
        if (prev <= 0x10FFFF) Add(prev, 0x10FFFF);
    }
    void Normalize() {
        std::sort(r.begin(), r.end(), [](const Range& a, const Range& b) { return a.lo < b.lo; });
        std::vector<Range> o;
        for (auto& x : r) {
            if (!o.empty() && x.lo <= o.back().hi + 1) o.back().hi = std::max(o.back().hi, x.hi);
            else o.push_back(x);
        }
        r.swap(o);
        ascii[0] = ascii[1] = 0;
        for (auto& x : r) for (uint32_t c = x.lo; c <= x.hi && c < 128; c++) ascii[c >> 6] |= uint64_t(1) << (c & 63);
    }
    bool HasRaw(uint32_t c) const {
        if (c < 128) return (ascii[c >> 6] >> (c & 63)) & 1;
        size_t lo = 0, hi = r.size();
        while (lo < hi) {
            size_t m = (lo + hi) / 2;
            if (r[m].hi < c) lo = m + 1;
            else if (r[m].lo > c) hi = m;
            else return true;
        }
        return false;
    }
    bool Has(uint32_t c) const { return HasRaw(c) != neg; }
};

// ---------------- Basit buyuk/kucuk harf eslemesi (dil bagimsiz) ----------------
inline uint32_t SimpleUpper(uint32_t u) {
    if (u < 128) return (u >= 'a' && u <= 'z') ? u - 32 : u;
    if (u >= 0x1C4 && u <= 0x1CC) return u - (u - 0x1C4) % 3;
    if (u >= 0x1F1 && u <= 0x1F3) return 0x1F1;
    if (u >= 0xE0 && u <= 0xFE && u != 0xF7) return u - 32;
    if (u == 0xFF) return 0x178;
    if (u == 0xB5) return 0x39C;
    if (u >= 0x100 && u <= 0x17F) {
        if (u == 0x131) return 'I';
        if (u == 0x130 || u == 0x138 || u == 0x149) return u;
        if (u == 0x17F) return 'S';
        bool oddLower = (u >= 0x139 && u <= 0x148) || (u >= 0x179 && u <= 0x17E);
        if (oddLower ? (u % 2 == 0) : (u % 2 == 1)) return u - 1;
        return u;
    }
    if (u >= 0x180 && u <= 0x24F) {
        if ((u >= 0x200 && u <= 0x233) || (u >= 0x246 && u <= 0x24F) || (u >= 0x1DE && u <= 0x1EF) || (u >= 0x1F8 && u <= 0x1FF)) return (u % 2 == 1) ? u - 1 : u;
        if (u >= 0x1CD && u <= 0x1DC) return (u % 2 == 0) ? u - 1 : u;
        return u;
    }
    if (u >= 0x3B1 && u <= 0x3C9) return u == 0x3C2 ? 0x3A3 : u - 32;
    if (u >= 0x3AC && u <= 0x3CE) {
        if (u == 0x3AC) return 0x386;
        if (u >= 0x3AD && u <= 0x3AF) return u - 37;
        if (u == 0x3CC) return 0x38C;
        if (u == 0x3CD || u == 0x3CE) return u - 63;
    }
    if (u >= 0x430 && u <= 0x44F) return u - 32;
    if (u >= 0x450 && u <= 0x45F) return u - 80;
    if ((u >= 0x460 && u <= 0x481) || (u >= 0x48A && u <= 0x4BF) || (u >= 0x4D0 && u <= 0x52F)) return (u % 2 == 1) ? u - 1 : u;
    if (u >= 0x561 && u <= 0x586) return u - 48;
    if (u >= 0x1E00 && u <= 0x1EFF && u != 0x1E9E && !(u >= 0x1E96 && u <= 0x1E9F)) return (u % 2 == 1) ? u - 1 : u;
    if (u >= 0x24D0 && u <= 0x24E9) return u - 26;
    if (u >= 0xFF41 && u <= 0xFF5A) return u - 32;
    if (u >= 0x10428 && u <= 0x1044F) return u - 40;
    return u;
}
inline uint32_t SimpleLower(uint32_t u) {
    if (u < 128) return (u >= 'A' && u <= 'Z') ? u + 32 : u;
    if (u >= 0x1C4 && u <= 0x1CC) return u + 2 - (u - 0x1C4) % 3;
    if (u >= 0x1F1 && u <= 0x1F3) return 0x1F3;
    if (u == 0x212A) return 'k';
    if (u == 0x212B) return 0xE5;
    if (u == 0x2126) return 0x3C9;
    if (u == 0x1E9E) return 0xDF;
    if (u >= 0xC0 && u <= 0xDE && u != 0xD7) return u + 32;
    if (u == 0x178) return 0xFF;
    if (u >= 0x100 && u <= 0x17F) {
        if (u == 0x130) return 'i';
        if (u == 0x131 || u == 0x138 || u == 0x149 || u == 0x17F) return u;
        bool oddLower = (u >= 0x139 && u <= 0x148) || (u >= 0x179 && u <= 0x17E);
        if (oddLower ? (u % 2 == 1) : (u % 2 == 0)) return u + 1;
        return u;
    }
    if (u >= 0x180 && u <= 0x24F) {
        if ((u >= 0x200 && u <= 0x233) || (u >= 0x246 && u <= 0x24F) || (u >= 0x1DE && u <= 0x1EF) || (u >= 0x1F8 && u <= 0x1FF)) return (u % 2 == 0) ? u + 1 : u;
        if (u >= 0x1CD && u <= 0x1DC) return (u % 2 == 1) ? u + 1 : u;
        return u;
    }
    if (u >= 0x391 && u <= 0x3A9 && u != 0x3A2) return u + 32;
    if (u == 0x386) return 0x3AC;
    if (u >= 0x388 && u <= 0x38A) return u + 37;
    if (u == 0x38C) return 0x3CC;
    if (u == 0x38E || u == 0x38F) return u + 63;
    if (u >= 0x410 && u <= 0x42F) return u + 32;
    if (u >= 0x400 && u <= 0x40F) return u + 80;
    if ((u >= 0x460 && u <= 0x481) || (u >= 0x48A && u <= 0x4BF) || (u >= 0x4D0 && u <= 0x52F)) return (u % 2 == 0) ? u + 1 : u;
    if (u >= 0x531 && u <= 0x556) return u + 48;
    if (u >= 0x1E00 && u <= 0x1EFF && !(u >= 0x1E96 && u <= 0x1E9F)) return (u % 2 == 0) ? u + 1 : u;
    if (u >= 0x24B6 && u <= 0x24CF) return u + 26;
    if (u >= 0xFF21 && u <= 0xFF3A) return u + 32;
    if (u >= 0x10400 && u <= 0x10427) return u + 40;
    return u;
}
// ECMAScript Canonicalize: u kipinde basit katlama, aksi halde buyuk harf (ASCII'ye dusurmeden)
inline uint32_t Canon(uint32_t c, bool unicode) {
    if (unicode) { uint32_t l = SimpleLower(c); return l == c ? SimpleLower(SimpleUpper(c)) : l; }
    uint32_t u = SimpleUpper(c);
    if (c >= 128 && u < 128) return c;
    return u;
}

// ---------------- AST ----------------
enum class N : uint8_t { Empty, Char, Set, Any, Alt, Seq, Group, Look, BackRef, NamedRef, Repeat, Bol, Eol, WordB, NWordB };

struct Node {
    N k = N::Empty;
    uint32_t ch = 0;
    int set = -1;                          // Program::sets indeksi
    std::vector<std::unique_ptr<Node>> kids;
    int cap = -1;                          // yakalama grubu numarasi (Group)
    bool neg = false, behind = false;      // Look
    uint32_t min = 0, max = 0;             // Repeat
    bool greedy = true;
    int capLo = 0, capHi = 0;              // Repeat: icteki yakalama grubu araligi [capLo, capHi)
    std::wstring name;                     // NamedRef
};

// ---------------- Bayt kodu ----------------
enum Op : uint8_t {
    OP_CHAR, OP_CHARI, OP_SET, OP_ANY, OP_ANYNL, OP_SPLIT, OP_JMP, OP_SAVE, OP_MATCH,
    OP_BOL, OP_BOLM, OP_EOL, OP_EOLM, OP_WORDB, OP_NWORDB, OP_BACKREF, OP_LOOK,
    OP_REGSET, OP_REGCHK, OP_CLEAR, OP_REPSET, OP_CNTINIT, OP_CNTLOOP
};

struct Inst {
    Op op;
    uint32_t a = 0, b = 0, c = 0;   // islenen degerler (anlam ops'a gore)
    int32_t x = 0, y = 0;           // atlama hedefleri
    bool back = false;              // geriye bakma govdesi: sagdan sola eslestir
};

struct Program;
struct Sub { std::vector<Inst> code; uint32_t maxLen = kInf; };

struct Program {
    std::vector<Sub> subs;          // 0: ana program, digerleri bakma (lookaround) govdeleri
    std::vector<CharSet> sets;
    int ncap = 1;                   // grup 0 dahil
    int nreg = 0;                   // bos-dongu ve sayac yazmaclari
    std::vector<std::wstring> names; // grup -> ad
    bool icase = false, multiline = false, dotAll = false, unicode = false, sticky = false;
    bool anchoredStart = false;     // /^.../ (m'siz): yalnizca baslangicta dene
    int firstChar = -1;             // ilk karakter sabitse (hizli tarama)
};

// ---------------- Ayristirici ----------------
class Parser {
public:
    Parser(const std::wstring& src, Program& p) : s_(src), p_(p) {}

    std::unique_ptr<Node> Parse() {
        totalCaps_ = CountCaps();
        auto n = ParseAlt();
        if (i_ < s_.size()) {
            if (s_[i_] == L')') throw SyntaxErr{L"Unmatched ')'"};
            throw SyntaxErr{L"Unexpected character"};
        }
        // adli geri baglantilari coz
        Resolve(n.get());
        return n;
    }

private:
    const std::wstring& s_;
    Program& p_;
    size_t i_ = 0;
    int totalCaps_ = 0;
    bool hasNamed_ = false;

    bool U() const { return p_.unicode; }
    bool More() const { return i_ < s_.size(); }
    wchar_t Peek(size_t o = 0) const { return i_ + o < s_.size() ? s_[i_ + o] : 0; }

    int CountCaps() {
        int n = 0;
        bool cls = false;
        for (size_t k = 0; k < s_.size(); k++) {
            wchar_t c = s_[k];
            if (c == L'\\') { k++; continue; }
            if (cls) { if (c == L']') cls = false; continue; }
            if (c == L'[') { cls = true; continue; }
            if (c == L'(') {
                if (k + 1 < s_.size() && s_[k + 1] == L'?') {
                    if (k + 2 < s_.size() && s_[k + 2] == L'<' && k + 3 < s_.size() && s_[k + 3] != L'=' && s_[k + 3] != L'!') { n++; hasNamed_ = true; }
                } else n++;
            }
        }
        return n;
    }

    void Resolve(Node* n) {
        if (n->k == N::NamedRef) {
            int found = -1;
            for (size_t g = 1; g < p_.names.size(); g++) if (p_.names[g] == n->name) found = int(g);
            if (found < 0) throw SyntaxErr{L"Invalid named capture referenced"};
            n->k = N::BackRef;
            n->cap = found;
        }
        for (auto& k : n->kids) Resolve(k.get());
    }

    std::unique_ptr<Node> Mk(N k) { auto n = std::make_unique<Node>(); n->k = k; return n; }

    std::unique_ptr<Node> ParseAlt() {
        auto first = ParseSeq();
        if (Peek() != L'|') return first;
        auto alt = Mk(N::Alt);
        alt->kids.push_back(std::move(first));
        while (Peek() == L'|') { i_++; alt->kids.push_back(ParseSeq()); }
        return alt;
    }

    std::unique_ptr<Node> ParseSeq() {
        auto seq = Mk(N::Seq);
        while (More() && Peek() != L'|' && Peek() != L')') {
            int capBefore = p_.ncap;
            auto atom = ParseTerm();
            if (!atom) continue;
            atom = ParseQuant(std::move(atom), capBefore);
            seq->kids.push_back(std::move(atom));
        }
        if (seq->kids.size() == 1) return std::move(seq->kids[0]);
        return seq;
    }

    bool ReadInt(uint32_t& v) {
        size_t st = i_;
        uint64_t x = 0;
        while (More() && Peek() >= L'0' && Peek() <= L'9') { x = x * 10 + uint64_t(Peek() - L'0'); if (x > 0xFFFFFFF0ULL) x = 0xFFFFFFF0ULL; i_++; }
        v = uint32_t(x);
        return i_ > st;
    }

    // {n} {n,} {n,m}: gecerli degilse (Annex B) false ve konum geri alinir
    bool TryBraces(uint32_t& mn, uint32_t& mx) {
        size_t save = i_;
        i_++;   // {
        if (!ReadInt(mn)) { i_ = save; return false; }
        mx = mn;
        if (Peek() == L',') { i_++; if (!ReadInt(mx)) mx = kInf; }
        if (Peek() != L'}') { i_ = save; return false; }
        i_++;
        if (mx < mn) throw SyntaxErr{L"numbers out of order in {} quantifier"};
        return true;
    }

    std::unique_ptr<Node> ParseQuant(std::unique_ptr<Node> atom, int capBefore) {
        wchar_t c = Peek();
        uint32_t mn, mx;
        if (c == L'*') { mn = 0; mx = kInf; i_++; }
        else if (c == L'+') { mn = 1; mx = kInf; i_++; }
        else if (c == L'?') { mn = 0; mx = 1; i_++; }
        else if (c == L'{') { if (!TryBraces(mn, mx)) return atom; }
        else return atom;
        if (atom->k == N::Bol || atom->k == N::Eol || atom->k == N::WordB || atom->k == N::NWordB ||
            (atom->k == N::Look && (atom->behind || U())))
            throw SyntaxErr{L"Nothing to repeat"};
        auto r = Mk(N::Repeat);
        r->min = mn; r->max = mx;
        if (Peek() == L'?') { r->greedy = false; i_++; }
        r->capLo = capBefore; r->capHi = p_.ncap;
        r->kids.push_back(std::move(atom));
        return r;
    }

    std::unique_ptr<Node> CharNode(uint32_t c) { auto n = Mk(N::Char); n->ch = c; return n; }
    std::unique_ptr<Node> SetNode(CharSet&& cs) { cs.Normalize(); p_.sets.push_back(std::move(cs)); auto n = Mk(N::Set); n->set = int(p_.sets.size() - 1); return n; }

    static void AddClassEsc(CharSet& cs, wchar_t e) {
        CharSet t;
        switch (e) {
        case L'd': case L'D': t.Add('0', '9'); break;
        case L'w': case L'W': t.Add('a', 'z'); t.Add('A', 'Z'); t.Add('0', '9'); t.Add('_', '_'); break;
        case L's': case L'S': AddSpace(t); break;
        }
        if (e == L'D' || e == L'W' || e == L'S') t.neg = true;
        cs.AddSet(t);
    }
    static void AddSpace(CharSet& t) {
        t.Add(9, 13); t.Add(32, 32); t.Add(0xA0, 0xA0); t.Add(0x1680, 0x1680); t.Add(0x2000, 0x200A);
        t.Add(0x2028, 0x2029); t.Add(0x202F, 0x202F); t.Add(0x205F, 0x205F); t.Add(0x3000, 0x3000); t.Add(0xFEFF, 0xFEFF);
    }

    static bool AddTable(CharSet& cs, const std::string& name) {
        for (auto& t : kUniTables) {
            if (name == t.name || name == t.alias) { for (unsigned k = 0; k < t.n; k++) cs.Add(t.r[2 * k], t.r[2 * k + 1]); return true; }
        }
        return false;
    }
    static void AddScript(CharSet& cs, const std::string& sc) {
        static const struct { const char* n; const char* a; std::vector<uint32_t> r; } kScripts[] = {
            {"Latin", "Latn", {0x41,0x5A,0x61,0x7A,0xAA,0xAA,0xBA,0xBA,0xC0,0xD6,0xD8,0xF6,0xF8,0x2B8,0x2E0,0x2E4,0x1D00,0x1D25,0x1D2C,0x1D5C,0x1D62,0x1D65,0x1D6B,0x1D77,0x1D79,0x1DBE,0x1E00,0x1EFF,0x2071,0x2071,0x207F,0x207F,0x2090,0x209C,0x212A,0x212B,0x2132,0x2132,0x214E,0x214E,0x2160,0x2188,0x2C60,0x2C7F,0xA722,0xA787,0xA78B,0xA7CA,0xA7F2,0xA7FF,0xAB30,0xAB5A,0xAB5C,0xAB64,0xFB00,0xFB06,0xFF21,0xFF3A,0xFF41,0xFF5A}},
            {"Greek", "Grek", {0x370,0x373,0x375,0x377,0x37A,0x37D,0x37F,0x37F,0x384,0x384,0x386,0x386,0x388,0x3E1,0x3F0,0x3FF,0x1D26,0x1D2A,0x1F00,0x1FFE,0x2126,0x2126}},
            {"Cyrillic", "Cyrl", {0x400,0x52F,0x1C80,0x1C88,0x1D2B,0x1D2B,0x2DE0,0x2DFF,0xA640,0xA69F}},
            {"Arabic", "Arab", {0x600,0x604,0x606,0x60B,0x60D,0x61A,0x61C,0x61E,0x620,0x63F,0x641,0x64A,0x656,0x66F,0x671,0x6DC,0x6DE,0x6FF,0x750,0x77F,0x8A0,0x8FF,0xFB50,0xFDFF,0xFE70,0xFEFC}},
            {"Hebrew", "Hebr", {0x591,0x5C7,0x5D0,0x5EA,0x5EF,0x5F4,0xFB1D,0xFB4F}},
            {"Han", "Hani", {0x2E80,0x2FD5,0x3005,0x3005,0x3007,0x3007,0x3021,0x3029,0x3038,0x303B,0x3400,0x4DBF,0x4E00,0x9FFF,0xF900,0xFAD9,0x20000,0x323AF}},
            {"Hiragana", "Hira", {0x3041,0x3096,0x309D,0x309F}},
            {"Katakana", "Kana", {0x30A1,0x30FA,0x30FD,0x30FF,0x31F0,0x31FF,0xFF66,0xFF6F,0xFF71,0xFF9D}},
            {"Hangul", "Hang", {0x1100,0x11FF,0x3131,0x318E,0xA960,0xA97C,0xAC00,0xD7A3,0xD7B0,0xD7FB,0xFFA0,0xFFDC}},
            {"Thai", "Thai", {0xE01,0xE3A,0xE40,0xE5B}},
            {"Devanagari", "Deva", {0x900,0x97F,0xA8E0,0xA8FF}},
            {"Armenian", "Armn", {0x531,0x556,0x559,0x58A,0x58D,0x58F,0xFB13,0xFB17}},
            {"Georgian", "Geor", {0x10A0,0x10FF,0x1C90,0x1CBF,0x2D00,0x2D2D}},
            {"Common", "Zyyy", {0x0,0x40,0x5B,0x60,0x7B,0xA9,0xAB,0xB9,0xBB,0xBF,0xD7,0xD7,0xF7,0xF7,0x2000,0x206F,0x20A0,0x20C0,0x2100,0x2125,0x2190,0x2BFF,0x3000,0x3004,0xFF01,0xFF20,0x1F000,0x1FAFF}},
        };
        for (auto& s : kScripts) if (sc == s.n || sc == s.a) { for (size_t k = 0; k + 1 < s.r.size(); k += 2) cs.Add(s.r[k], s.r[k + 1]); return; }
        throw Unsupported{L"script"};
    }
    static void AddEmoji(CharSet& cs, bool pictographicOnly) {
        static const uint32_t r[] = {0x1F000,0x1FAFF, 0x2600,0x27BF, 0x2300,0x23FF, 0x2B00,0x2BFF, 0x2190,0x21FF, 0x3030,0x3030, 0x303D,0x303D,
                                     0x3297,0x3297, 0x3299,0x3299, 0xA9,0xA9, 0xAE,0xAE, 0x203C,0x203C, 0x2049,0x2049, 0x2122,0x2122, 0x2139,0x2139,
                                     0x24C2,0x24C2, 0x25AA,0x25FE, 0x2934,0x2935, 0x1FC00,0x1FFFD};
        for (size_t k = 0; k < sizeof(r) / sizeof(r[0]); k += 2) cs.Add(r[k], r[k + 1]);
        if (!pictographicOnly) { cs.Add('#', '#'); cs.Add('*', '*'); cs.Add('0', '9'); }
    }
    void AddProperty(CharSet& cs, const std::wstring& wp) {
        std::string p;
        for (wchar_t c : wp) { if (c > 127) throw SyntaxErr{L"Invalid property name"}; p += char(c); }
        std::string key = p, val;
        size_t eq = p.find('=');
        if (eq != std::string::npos) { key = p.substr(0, eq); val = p.substr(eq + 1); }
        if (eq != std::string::npos) {
            if (key == "General_Category" || key == "gc") { if (!AddTable(cs, val)) throw SyntaxErr{L"Invalid property name"}; return; }
            if (key == "Script" || key == "sc" || key == "Script_Extensions" || key == "scx") { AddScript(cs, val); return; }
            throw Unsupported{L"property"};
        }
        if (AddTable(cs, p)) return;
        if (p == "Any") { cs.Add(0, 0x10FFFF); return; }
        if (p == "ASCII") { cs.Add(0, 0x7F); return; }
        if (p == "ASCII_Hex_Digit" || p == "AHex") { cs.Add('0', '9'); cs.Add('A', 'F'); cs.Add('a', 'f'); return; }
        if (p == "Hex_Digit" || p == "Hex") { cs.Add('0', '9'); cs.Add('A', 'F'); cs.Add('a', 'f'); cs.Add(0xFF10, 0xFF19); cs.Add(0xFF21, 0xFF26); cs.Add(0xFF41, 0xFF46); return; }
        if (p == "Alphabetic" || p == "Alpha") { AddTable(cs, "Alphabetic"); return; }
        if (p == "White_Space" || p == "space") { AddSpace(cs); cs.Add(0x85, 0x85); return; }
        if (p == "Uppercase" || p == "Upper") { AddTable(cs, "Lu"); cs.Add(0x2160, 0x216F); cs.Add(0x24B6, 0x24CF); return; }
        if (p == "Lowercase" || p == "Lower") { AddTable(cs, "Ll"); cs.Add(0xAA, 0xAA); cs.Add(0xBA, 0xBA); cs.Add(0x2170, 0x217F); cs.Add(0x24D0, 0x24E9); return; }
        if (p == "Emoji" || p == "Emoji_Presentation" || p == "EPres") { AddEmoji(cs, p != "Emoji"); return; }
        if (p == "Extended_Pictographic" || p == "ExtPict") { AddEmoji(cs, true); return; }
        if (p == "Regional_Indicator" || p == "RI") { cs.Add(0x1F1E6, 0x1F1FF); return; }
        if (p == "Emoji_Modifier" || p == "EMod") { cs.Add(0x1F3FB, 0x1F3FF); return; }
        if (p == "Emoji_Modifier_Base" || p == "EBase") { cs.Add(0x261D, 0x261D); cs.Add(0x26F9, 0x26F9); cs.Add(0x270A, 0x270D); cs.Add(0x1F385, 0x1F385); cs.Add(0x1F3C2, 0x1F3CC); cs.Add(0x1F442, 0x1F4AA); cs.Add(0x1F574, 0x1F64F); cs.Add(0x1F6A3, 0x1F6CC); cs.Add(0x1F90C, 0x1F9DD); cs.Add(0x1FAC3, 0x1FAF8); return; }
        if (p == "Emoji_Component" || p == "EComp") { cs.Add('#', '#'); cs.Add('*', '*'); cs.Add('0', '9'); cs.Add(0x200D, 0x200D); cs.Add(0x20E3, 0x20E3); cs.Add(0xFE0F, 0xFE0F); cs.Add(0x1F1E6, 0x1F1FF); cs.Add(0x1F3FB, 0x1F3FF); cs.Add(0x1F9B0, 0x1F9B3); cs.Add(0xE0020, 0xE007F); return; }
        if (p == "Ideographic" || p == "Ideo") { AddScript(cs, "Han"); return; }
        // bilinmeyen ozellik: eski yola dus (yaklasik eslesme)
        throw Unsupported{L"property"};
    }

    uint32_t Hex(size_t n) {
        uint32_t v = 0;
        for (size_t k = 0; k < n; k++) {
            wchar_t c = Peek(k);
            int d = (c >= L'0' && c <= L'9') ? c - L'0' : (c >= L'a' && c <= L'f') ? c - L'a' + 10 : (c >= L'A' && c <= L'F') ? c - L'A' + 10 : -1;
            if (d < 0) return kInf;
            v = v * 16 + uint32_t(d);
        }
        return v;
    }

    // Kacis dizisi (\ sonrasi). inClass: sinif icinde. Karakter dondurur; sinif kacisi ise cs doldurulur ve kInf doner.
    uint32_t Escape(bool inClass, CharSet* cs, bool& isClass) {
        isClass = false;
        if (!More()) throw SyntaxErr{L"\\ at end of pattern"};
        wchar_t c = s_[i_++];
        switch (c) {
        case L't': return 9;
        case L'n': return 10;
        case L'v': return 11;
        case L'f': return 12;
        case L'r': return 13;
        case L'd': case L'D': case L'w': case L'W': case L's': case L'S':
            if (cs) AddClassEsc(*cs, c);
            isClass = true;
            return kInf;
        case L'b': if (inClass) return 8; break;
        case L'0':
            if (!(Peek() >= L'0' && Peek() <= L'9')) return 0;
            if (U()) throw SyntaxErr{L"Invalid decimal escape"};
            { uint32_t v = 0; i_--; for (int k = 0; k < 3 && Peek() >= L'0' && Peek() <= L'7'; k++) { uint32_t nv = v * 8 + uint32_t(Peek() - L'0'); if (nv > 255) break; v = nv; i_++; } return v; }
        case L'c': {
            wchar_t l = Peek();
            if ((l >= L'a' && l <= L'z') || (l >= L'A' && l <= L'Z')) { i_++; return uint32_t(l) % 32; }
            if (inClass && !U() && ((l >= L'0' && l <= L'9') || l == L'_')) { i_++; return uint32_t(l) % 32; }
            if (U()) throw SyntaxErr{L"Invalid unicode escape"};
            i_--;   // Annex B: '\' duz karakter
            return L'\\';
        }
        case L'x': {
            uint32_t v = Hex(2);
            if (v != kInf) { i_ += 2; return v; }
            if (U()) throw SyntaxErr{L"Invalid escape"};
            return L'x';
        }
        case L'u': {
            if (Peek() == L'{' && U()) {
                size_t e = s_.find(L'}', i_);
                if (e == std::wstring::npos || e == i_ + 1) throw SyntaxErr{L"Invalid Unicode escape"};
                uint32_t v = 0;
                for (size_t k = i_ + 1; k < e; k++) {
                    wchar_t h = s_[k];
                    int d = (h >= L'0' && h <= L'9') ? h - L'0' : (h >= L'a' && h <= L'f') ? h - L'a' + 10 : (h >= L'A' && h <= L'F') ? h - L'A' + 10 : -1;
                    if (d < 0) throw SyntaxErr{L"Invalid Unicode escape"};
                    v = v * 16 + uint32_t(d);
                    if (v > 0x10FFFF) throw SyntaxErr{L"Invalid Unicode escape"};
                }
                i_ = e + 1;
                return v;
            }
            uint32_t v = Hex(4);
            if (v == kInf) { if (U()) throw SyntaxErr{L"Invalid Unicode escape"}; return L'u'; }
            i_ += 4;
            // u kipinde 😀 bir kod noktasi
            if (U() && v >= 0xD800 && v <= 0xDBFF && Peek() == L'\\' && Peek(1) == L'u') {
                size_t save = i_;
                i_ += 2;
                uint32_t lo = Hex(4);
                if (lo != kInf && lo >= 0xDC00 && lo <= 0xDFFF) { i_ += 4; return 0x10000 + ((v - 0xD800) << 10) + (lo - 0xDC00); }
                i_ = save;
            }
            return v;
        }
        case L'p': case L'P':
            if (U()) {
                if (Peek() != L'{') throw SyntaxErr{L"Invalid property name"};
                size_t e = s_.find(L'}', i_);
                if (e == std::wstring::npos) throw SyntaxErr{L"Invalid property name"};
                CharSet t;
                AddProperty(t, s_.substr(i_ + 1, e - i_ - 1));
                i_ = e + 1;
                if (c == L'P') t.neg = true;
                if (cs) cs->AddSet(t);
                isClass = true;
                return kInf;
            }
            return c;
        case L'k':
            if (!inClass && (U() || hasNamed_)) return kInf - 1;   // cagiran ele alir
            if (U()) throw SyntaxErr{L"Invalid escape"};
            return L'k';
        default: break;
        }
        if (c >= L'1' && c <= L'9') {
            if (!inClass) return kInf - 2;   // geri baglanti: cagiran ele alir
            if (U()) throw SyntaxErr{L"Invalid class escape"};
            if (c <= L'7') {   // Annex B: sekizlik
                uint32_t v = uint32_t(c - L'0');
                for (int k = 0; k < 2 && Peek() >= L'0' && Peek() <= L'7'; k++) { uint32_t nv = v * 8 + uint32_t(Peek() - L'0'); if (nv > 255) break; v = nv; i_++; }
                return v;
            }
            return c;
        }
        if (U()) {
            // u kipinde yalnizca soz dizimi karakterleri kacirilabilir
            if (wcschr(L"^$\\.*+?()[]{}|/", c) || (inClass && c == L'-')) return c;
            throw SyntaxErr{L"Invalid escape"};
        }
        return c;   // kimlik kacisi
    }

    // Kod noktasi oku (u kipinde vekil cift birlesir)
    uint32_t ReadChar() {
        uint32_t c = s_[i_++];
        if (U() && sizeof(wchar_t) == 2 && c >= 0xD800 && c <= 0xDBFF && More() && s_[i_] >= 0xDC00 && s_[i_] <= 0xDFFF) {
            c = 0x10000 + ((c - 0xD800) << 10) + (uint32_t(s_[i_]) - 0xDC00);
            i_++;
        }
        return c;
    }

    std::unique_ptr<Node> ParseClass() {
        i_++;   // [
        CharSet cs;
        if (Peek() == L'^') { cs.neg = true; i_++; }
        bool v = vmode_;
        while (true) {
            if (!More()) throw SyntaxErr{L"Unterminated character class"};
            if (Peek() == L']') { i_++; break; }
            if (v && (Peek() == L'[' || (Peek() == L'-' && Peek(1) == L'-') || (Peek() == L'&' && Peek(1) == L'&') || (Peek() == L'\\' && Peek(1) == L'q')))
                throw Unsupported{L"v-mode set operations"};
            uint32_t lo;
            bool loClass = false;
            if (Peek() == L'\\') { i_++; lo = Escape(true, &cs, loClass); }
            else lo = ReadChar();
            if (Peek() == L'-' && Peek(1) != L']' && Peek(1) != 0) {
                size_t save = i_;
                i_++;
                uint32_t hi;
                bool hiClass = false;
                CharSet tmp;
                if (Peek() == L'\\') { i_++; hi = Escape(true, &tmp, hiClass); }
                else hi = ReadChar();
                if (loClass || hiClass) {
                    if (U()) throw SyntaxErr{L"Invalid character class"};
                    // Annex B: [\w-a] -> \w, '-', a
                    if (!loClass) cs.Add(lo, lo);
                    cs.Add('-', '-');
                    if (hiClass) cs.AddSet(tmp); else cs.Add(hi, hi);
                    continue;
                }
                if (hi < lo) throw SyntaxErr{L"Range out of order in character class"};
                cs.Add(lo, hi);
                (void)save;
                continue;
            }
            if (!loClass) cs.Add(lo, lo);
        }
        return SetNode(std::move(cs));
    }

public:
    bool vmode_ = false;

private:
    std::unique_ptr<Node> ParseTerm() {
        wchar_t c = Peek();
        switch (c) {
        case L'^': i_++; return Mk(N::Bol);
        case L'$': i_++; return Mk(N::Eol);
        case L'.': i_++; return Mk(N::Any);
        case L'[': return ParseClass();
        case L'(': return ParseGroup();
        case L')': throw SyntaxErr{L"Unmatched ')'"};
        case L'*': case L'+': case L'?': throw SyntaxErr{L"Nothing to repeat"};
        case L'{': {
            if (U()) throw SyntaxErr{L"Nothing to repeat"};
            uint32_t a, b;
            size_t save = i_;
            if (TryBraces(a, b)) throw SyntaxErr{L"Nothing to repeat"};
            i_ = save + 1;
            return CharNode(L'{');
        }
        case L'}': case L']':
            if (U()) throw SyntaxErr{L"Lone quantifier brackets"};
            i_++;
            return CharNode(c);
        case L'\\': {
            i_++;
            if (Peek() == L'b') { i_++; return Mk(N::WordB); }
            if (Peek() == L'B') { i_++; return Mk(N::NWordB); }
            CharSet cs;
            bool isClass;
            size_t at = i_;
            uint32_t v = Escape(false, &cs, isClass);
            if (isClass) return SetNode(std::move(cs));
            if (v == kInf - 1) {   // \k<ad>
                if (Peek() != L'<') { if (U()) throw SyntaxErr{L"Invalid named reference"}; return CharNode(L'k'); }
                size_t e = s_.find(L'>', i_);
                if (e == std::wstring::npos) throw SyntaxErr{L"Invalid named reference"};
                auto n = Mk(N::NamedRef);
                n->name = s_.substr(i_ + 1, e - i_ - 1);
                i_ = e + 1;
                return n;
            }
            if (v == kInf - 2) {   // \1..\9...
                i_ = at;
                uint32_t num = 0;
                size_t st = i_;
                while (More() && Peek() >= L'0' && Peek() <= L'9') { num = num * 10 + uint32_t(Peek() - L'0'); i_++; if (num > 100000) break; }
                if (int(num) <= totalCaps_) { auto n = Mk(N::BackRef); n->cap = int(num); return n; }
                if (U()) throw SyntaxErr{L"Invalid escape"};
                // Annex B: sekizlik ya da kimlik kacisi
                i_ = st;
                if (Peek() >= L'8') { i_++; return CharNode(s_[i_ - 1]); }
                uint32_t o = 0;
                for (int k = 0; k < 3 && Peek() >= L'0' && Peek() <= L'7'; k++) { uint32_t nv = o * 8 + uint32_t(Peek() - L'0'); if (nv > 255) break; o = nv; i_++; }
                return CharNode(o);
            }
            return CharNode(v);
        }
        default:
            return CharNode(ReadChar());
        }
    }

    std::unique_ptr<Node> ParseGroup() {
        i_++;   // (
        std::unique_ptr<Node> n;
        if (Peek() == L'?') {
            wchar_t k = Peek(1);
            if (k == L':') { i_ += 2; n = ParseAlt(); }
            else if (k == L'=' || k == L'!') {
                i_ += 2;
                n = Mk(N::Look);
                n->neg = k == L'!';
                n->kids.push_back(ParseAlt());
            } else if (k == L'<' && (Peek(2) == L'=' || Peek(2) == L'!')) {
                bool neg = Peek(2) == L'!';
                i_ += 3;
                n = Mk(N::Look);
                n->neg = neg;
                n->behind = true;
                n->kids.push_back(ParseAlt());
            } else if (k == L'<') {
                size_t e = s_.find(L'>', i_ + 2);
                if (e == std::wstring::npos || e == i_ + 2) throw SyntaxErr{L"Invalid capture group name"};
                std::wstring name = s_.substr(i_ + 2, e - i_ - 2);
                for (wchar_t ch : name) if (!(iswalnum(ch) || ch == L'_' || ch == L'$' || ch > 127)) throw SyntaxErr{L"Invalid capture group name"};
                i_ = e + 1;
                int cap = p_.ncap++;
                if (int(p_.names.size()) <= cap) p_.names.resize(size_t(cap) + 1);
                for (auto& nm : p_.names) if (nm == name) throw SyntaxErr{L"Duplicate capture group name"};
                p_.names[size_t(cap)] = name;
                n = Mk(N::Group);
                n->cap = cap;
                n->kids.push_back(ParseAlt());
            } else if (k == L'i' || k == L'm' || k == L's' || k == L'-') {
                throw Unsupported{L"modifiers"};
            } else throw SyntaxErr{L"Invalid group"};
        } else {
            int cap = p_.ncap++;
            if (int(p_.names.size()) <= cap) p_.names.resize(size_t(cap) + 1);
            n = Mk(N::Group);
            n->cap = cap;
            n->kids.push_back(ParseAlt());
        }
        if (Peek() != L')') throw SyntaxErr{L"Unterminated group"};
        i_++;
        return n;
    }
};

// ---------------- Derleyici ----------------
class Compiler {
public:
    explicit Compiler(Program& p) : p_(p) {}
    void Build(Node* root) {
        p_.subs.emplace_back();
        cur_ = 0;
        Emit({OP_SAVE, 0});
        Gen(root);
        Emit({OP_SAVE, 1});
        Emit({OP_MATCH});
        // hizli yol analizleri
        Node* first = root;
        while (first && (first->k == N::Seq || first->k == N::Group) && !first->kids.empty()) first = first->kids[0].get();
        if (first && first->k == N::Bol && !p_.multiline) p_.anchoredStart = true;
        if (first && first->k == N::Char && !p_.icase && first->ch < 0x10000) p_.firstChar = int(first->ch);
        if (first && first->k == N::Repeat && first->min > 0 && first->kids[0]->k == N::Char && !p_.icase && first->kids[0]->ch < 0x10000) p_.firstChar = int(first->kids[0]->ch);
    }

private:
    Program& p_;
    int cur_ = 0;
    size_t total_ = 0;
    bool back_ = false;   // geriye bakma govdesi derleniyor

    std::vector<Inst>& Code() { return p_.subs[size_t(cur_)].code; }
    int Pc() { return int(Code().size()); }
    int Emit(Inst in) {
        if (++total_ > 400000) throw Unsupported{L"program too large"};
        in.back = back_;
        Code().push_back(in);
        return Pc() - 1;
    }

    static bool SimpleAtom(Node* n) { return n->k == N::Char || n->k == N::Set || n->k == N::Any; }

    // Atom uzunlugu sinirlari (lookbehind icin en fazla uzunluk)
    static uint32_t MaxLen(Node* n) {
        switch (n->k) {
        case N::Char: case N::Set: case N::Any: return 2;   // vekil cift en fazla 2 birim
        case N::Empty: case N::Bol: case N::Eol: case N::WordB: case N::NWordB: case N::Look: return 0;
        case N::BackRef: case N::NamedRef: return kInf;
        case N::Group: return MaxLen(n->kids[0].get());
        case N::Seq: { uint64_t t = 0; for (auto& k : n->kids) { uint32_t m = MaxLen(k.get()); if (m == kInf) return kInf; t += m; if (t > 1000000) return kInf; } return uint32_t(t); }
        case N::Alt: { uint32_t t = 0; for (auto& k : n->kids) { uint32_t m = MaxLen(k.get()); if (m == kInf) return kInf; t = std::max(t, m); } return t; }
        case N::Repeat: { if (n->max == kInf) return kInf; uint32_t m = MaxLen(n->kids[0].get()); if (m == kInf) return kInf; uint64_t t = uint64_t(m) * n->max; return t > 1000000 ? kInf : uint32_t(t); }
        }
        return kInf;
    }

    void Gen(Node* n) {
        switch (n->k) {
        case N::Empty: return;
        case N::Char:
            if (p_.icase) Emit({OP_CHARI, Canon(n->ch, p_.unicode)});
            else Emit({OP_CHAR, n->ch});
            return;
        case N::Set: Emit({OP_SET, uint32_t(n->set)}); return;
        case N::Any: Emit({p_.dotAll ? OP_ANY : OP_ANYNL}); return;
        case N::Bol: Emit({p_.multiline ? OP_BOLM : OP_BOL}); return;
        case N::Eol: Emit({p_.multiline ? OP_EOLM : OP_EOL}); return;
        case N::WordB: Emit({OP_WORDB}); return;
        case N::NWordB: Emit({OP_NWORDB}); return;
        case N::BackRef: Emit({OP_BACKREF, uint32_t(n->cap)}); return;
        case N::NamedRef: throw SyntaxErr{L"Invalid named reference"};
        case N::Seq:
            if (back_) { for (size_t k = n->kids.size(); k-- > 0;) Gen(n->kids[k].get()); }
            else for (auto& k : n->kids) Gen(k.get());
            return;
        case N::Group:
            Emit({OP_SAVE, uint32_t(n->cap * 2 + (back_ ? 1 : 0))});
            Gen(n->kids[0].get());
            Emit({OP_SAVE, uint32_t(n->cap * 2 + (back_ ? 0 : 1))});
            return;
        case N::Alt: {
            // SPLIT L1, next ; L1: alt0 ; JMP end ; next: SPLIT ...
            std::vector<int> jumps;
            for (size_t k = 0; k < n->kids.size(); k++) {
                if (k + 1 < n->kids.size()) {
                    int sp = Emit({OP_SPLIT});
                    Code()[size_t(sp)].x = Pc();
                    Gen(n->kids[k].get());
                    jumps.push_back(Emit({OP_JMP}));
                    Code()[size_t(sp)].y = Pc();
                } else Gen(n->kids[k].get());
            }
            for (int j : jumps) Code()[size_t(j)].x = Pc();
            return;
        }
        case N::Look: {
            int sub = int(p_.subs.size());
            p_.subs.emplace_back();
            int saved = cur_;
            bool savedBack = back_;
            cur_ = sub;
            back_ = n->behind;
            Gen(n->kids[0].get());
            Emit({OP_MATCH});
            p_.subs[size_t(sub)].maxLen = MaxLen(n->kids[0].get());
            cur_ = saved;
            back_ = savedBack;
            Emit({OP_LOOK, uint32_t(sub), uint32_t((n->neg ? 1 : 0) | (n->behind ? 2 : 0))});
            return;
        }
        case N::Repeat: GenRepeat(n); return;
        }
    }

    void GenRepeat(Node* n) {
        Node* a = n->kids[0].get();
        uint32_t mn = n->min, mx = n->max;
        if (mx == 0) return;
        bool hasCaps = n->capHi > n->capLo;
        // Tek karakterlik atomlar: tek komutla dongu (geri izleme sayac ile)
        if (SimpleAtom(a) && !(p_.unicode && sizeof(wchar_t) == 2)) {
            uint32_t kind = a->k == N::Char ? (p_.icase ? 1u : 0u) : a->k == N::Set ? 2u : (p_.dotAll ? 3u : 4u);
            uint32_t val = a->k == N::Char ? (p_.icase ? Canon(a->ch, p_.unicode) : a->ch) : a->k == N::Set ? uint32_t(a->set) : 0;
            Inst in{OP_REPSET, kind, val, mn};
            in.x = int32_t(mx == kInf ? 0x7FFFFFFF : int32_t(std::min<uint32_t>(mx, 0x7FFFFFFE)));
            in.y = n->greedy ? 1 : 0;
            Emit(in);
            return;
        }
        // Buyuk sayaclar: yazmacli sayac dongusu
        bool big = mn > 8 || (mx != kInf && mx - mn > 8);
        if (big) {
            int creg = p_.nreg++;
            int ereg = p_.nreg++;
            Emit({OP_CNTINIT, uint32_t(creg)});
            int loop = Pc();
            // CNTLOOP: a=creg, b=min, c=max ; x = govde, y = cikis ; greedy bayragi: ereg ust 16 bit degil ayri
            Inst cl{OP_CNTLOOP, uint32_t(creg), mn, mx};
            cl.x = 0; cl.y = 0;
            int cpc = Emit(cl);
            // greedy/lazy bilgisini ve bos yineleme yazmacini ikinci bir komutta saklamak yerine c'nin ust bitinde tasi
            Code()[size_t(cpc)].a = uint32_t(creg) | (n->greedy ? 0x80000000u : 0) ;
            Code()[size_t(cpc)].x = Pc();
            Emit({OP_REGSET, uint32_t(ereg)});
            if (hasCaps) Emit({OP_CLEAR, uint32_t(n->capLo), uint32_t(n->capHi)});
            Gen(a);
            Emit({OP_REGCHK, uint32_t(ereg), uint32_t(creg) | 0x80000000u, mn});
            Inst j{OP_JMP}; j.x = loop;
            Emit(j);
            Code()[size_t(cpc)].y = Pc();
            return;
        }
        for (uint32_t k = 0; k < mn; k++) {
            if (hasCaps) Emit({OP_CLEAR, uint32_t(n->capLo), uint32_t(n->capHi)});
            Gen(a);
        }
        if (mx == kInf) {
            int reg = p_.nreg++;
            int loop = Emit({OP_SPLIT});
            int body = Pc();
            Emit({OP_REGSET, uint32_t(reg)});
            if (hasCaps) Emit({OP_CLEAR, uint32_t(n->capLo), uint32_t(n->capHi)});
            Gen(a);
            Emit({OP_REGCHK, uint32_t(reg)});
            Inst j{OP_JMP}; j.x = loop;
            Emit(j);
            int out = Pc();
            if (n->greedy) { Code()[size_t(loop)].x = body; Code()[size_t(loop)].y = out; }
            else { Code()[size_t(loop)].x = out; Code()[size_t(loop)].y = body; }
            return;
        }
        // mx - mn adet istege bagli kopya: SPLIT body, end (ic ice)
        std::vector<int> splits;
        for (uint32_t k = mn; k < mx; k++) {
            int reg = p_.nreg++;
            int sp = Emit({OP_SPLIT});
            splits.push_back(sp);
            Code()[size_t(sp)].x = Pc();   // gecici: govde
            Emit({OP_REGSET, uint32_t(reg)});
            if (hasCaps) Emit({OP_CLEAR, uint32_t(n->capLo), uint32_t(n->capHi)});
            Gen(a);
            Emit({OP_REGCHK, uint32_t(reg)});
        }
        int end = Pc();
        for (int sp : splits) {
            int body = Code()[size_t(sp)].x;
            if (n->greedy) { Code()[size_t(sp)].x = body; Code()[size_t(sp)].y = end; }
            else { Code()[size_t(sp)].x = end; Code()[size_t(sp)].y = body; }
        }
    }
};

inline std::shared_ptr<Program> Compile(const std::wstring& src, const std::wstring& flags) {
    auto p = std::make_shared<Program>();
    p->icase = flags.find(L'i') != std::wstring::npos;
    p->multiline = flags.find(L'm') != std::wstring::npos;
    p->dotAll = flags.find(L's') != std::wstring::npos;
    bool v = flags.find(L'v') != std::wstring::npos;
    p->unicode = flags.find(L'u') != std::wstring::npos || v;
    p->sticky = flags.find(L'y') != std::wstring::npos;
    p->names.push_back(L"");
    Parser ps(src, *p);
    ps.vmode_ = v;
    auto root = ps.Parse();
    p->names.resize(size_t(p->ncap));
    Compiler c(*p);
    c.Build(root.get());
    return p;
}

// ---------------- Eslestirici ----------------
enum BK : uint8_t { B_CHOICE, B_CAP, B_REG, B_REP, B_REPL, B_CNT };
struct BT { BK k; int32_t pc, sp, a, b; };
// Is parcacigi basina yeniden kullanilan bellek (her exec'te malloc yapmamak icin).
// Eslestirme JS cagirmaz; bu yuzden yeniden girme (reentrancy) olmaz.
struct Scratch {
    std::vector<std::unique_ptr<std::vector<BT>>> stacks;   // derinlik basina; isaretci: ic ice cagri buyutse de gecerli
    std::vector<int32_t> regs;
};
inline Scratch& TlsScratch() { static thread_local Scratch s; return s; }

class Matcher {
public:
    Matcher(const Program& p, const wchar_t* s, size_t n, uint64_t budget)
        : p_(p), s_(s), n_(int32_t(n)), budget_(budget), sc_(TlsScratch()), regs_(sc_.regs) {}

    std::vector<int32_t> caps;   // 2*ncap
    uint64_t steps = 0;

    // start'tan baslayarak ara; bulunursa caps doldurulur
    bool Search(size_t start) {
        caps.assign(size_t(p_.ncap) * 2, -1);
        regs_.assign(size_t(p_.nreg) + 1, -1);
        int32_t st = int32_t(start);
        if (p_.sticky) return Run(0, st, -1, caps);
        if (p_.anchoredStart) return st == 0 ? Run(0, 0, -1, caps) : false;
        for (int32_t i = st; i <= n_; i++) {
            if (p_.firstChar >= 0) {
                const wchar_t* f = static_cast<const wchar_t*>(std::wmemchr(s_ + i, wchar_t(p_.firstChar), size_t(n_ - i)));
                if (!f) return false;
                i = int32_t(f - s_);
            }
            if (Run(0, i, -1, caps)) return true;
            // u kipinde vekil cift ortasindan baslama
            if (p_.unicode && sizeof(wchar_t) == 2 && i < n_ && IsHi(s_[i]) && i + 1 < n_ && IsLo(s_[i + 1])) i++;
        }
        return false;
    }

private:
    const Program& p_;
    const wchar_t* s_;
    int32_t n_;
    uint64_t budget_;
    Scratch& sc_;
    std::vector<int32_t>& regs_;
    size_t depth_ = 0;


    static bool IsHi(uint32_t c) { return c >= 0xD800 && c <= 0xDBFF; }
    static bool IsLo(uint32_t c) { return c >= 0xDC00 && c <= 0xDFFF; }
    static bool IsLT(uint32_t c) { return c == 10 || c == 13 || c == 0x2028 || c == 0x2029; }
    static bool IsWord(uint32_t c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_'; }

    // sp'deki kod noktasi ve genisligi
    uint32_t At(int32_t sp, int& w) const {
        uint32_t c = uint32_t(s_[sp]);
        w = 1;
        if (p_.unicode && sizeof(wchar_t) == 2 && IsHi(c) && sp + 1 < n_ && IsLo(uint32_t(s_[sp + 1]))) {
            w = 2;
            return 0x10000 + ((c - 0xD800) << 10) + (uint32_t(s_[sp + 1]) - 0xDC00);
        }
        return c;
    }
    // sp'den onceki kod noktasi (geri yon)
    uint32_t Before(int32_t sp, int& w) const {
        uint32_t c = uint32_t(s_[sp - 1]);
        w = 1;
        if (p_.unicode && sizeof(wchar_t) == 2 && IsLo(c) && sp - 2 >= 0 && IsHi(uint32_t(s_[sp - 2]))) {
            w = 2;
            return 0x10000 + ((uint32_t(s_[sp - 2]) - 0xD800) << 10) + (c - 0xDC00);
        }
        return c;
    }
    // Ileri ya da geri bir karakter oku: basarisizsa false
    bool Take(const Inst& I, int32_t sp, uint32_t& c, int& w) const {
        if (I.back) { if (sp <= 0) return false; c = Before(sp, w); return true; }
        if (sp >= n_) return false;
        c = At(sp, w);
        return true;
    }
    bool WordAt(int32_t i) const {
        if (i < 0 || i >= n_) return false;
        uint32_t c = uint32_t(s_[i]);
        if (IsWord(c)) return true;
        if (p_.icase && p_.unicode && (c == 0x17F || c == 0x212A)) return true;
        return false;
    }
    bool SetHas(uint32_t set, uint32_t c) const {
        const CharSet& cs = p_.sets[set];
        if (!p_.icase) return cs.Has(c);
        // i bayragi: Canonicalize(c) kumedeki herhangi bir ogenin Canonicalize'ina esit mi (yaklasik: harf varyantlari)
        bool in = cs.HasRaw(c);
        if (!in) {
            uint32_t u = Canon(c, p_.unicode), l = SimpleLower(c), up = SimpleUpper(c);
            in = (u != c && cs.HasRaw(u)) || (l != c && cs.HasRaw(l)) ||
                 (up != c && cs.HasRaw(up) && !(c >= 128 && up < 128 && !p_.unicode));
            if (!in && l != c) { uint32_t lu = SimpleUpper(l); in = lu != c && cs.HasRaw(lu); }
        }
        return in != cs.neg;
    }
    // Tek karakter testi (REPSET icin): kind 0 char, 1 chari, 2 set, 3 any, 4 any-nl
    bool One(uint32_t kind, uint32_t val, uint32_t c) const {
        switch (kind) {
        case 0: return c == val;
        case 1: return Canon(c, p_.unicode) == val;
        case 2: return SetHas(val, c);
        case 3: return true;
        default: return !IsLT(c);
        }
    }

    bool Run(int sub, int32_t sp0, int32_t mustEnd, std::vector<int32_t>& cap) {
        const std::vector<Inst>& code = p_.subs[size_t(sub)].code;
        if (depth_ > 200) throw TooComplex{};
        while (sc_.stacks.size() <= depth_) sc_.stacks.push_back(std::make_unique<std::vector<BT>>());
        std::vector<BT>& st = *sc_.stacks[depth_];
        st.clear();
        struct DG { size_t& d; DG(size_t& x) : d(x) { d++; } ~DG() { d--; } } dg(depth_);
        int32_t pc = 0, sp = sp0;
        auto setCap = [&](uint32_t slot, int32_t v) {
            st.push_back({B_CAP, 0, 0, int32_t(slot), cap[slot]});
            cap[slot] = v;
        };
        auto setReg = [&](uint32_t r, int32_t v) {
            st.push_back({B_REG, 0, 0, int32_t(r), regs_[r]});
            regs_[r] = v;
        };
        for (;;) {
            if (++steps > budget_) throw TooComplex{};
            const Inst& I = code[size_t(pc)];
            bool ok = true;
            switch (I.op) {
            case OP_CHAR: {
                int w = 1; uint32_t c = 0;
                if (!Take(I, sp, c, w) || c != I.a) { ok = false; break; }
                sp += I.back ? -w : w; pc++;
                break;
            }
            case OP_CHARI: {
                int w = 1; uint32_t c = 0;
                if (!Take(I, sp, c, w) || (c != I.a && Canon(c, p_.unicode) != I.a)) { ok = false; break; }
                sp += I.back ? -w : w; pc++;
                break;
            }
            case OP_SET: {
                int w = 1; uint32_t c = 0;
                if (!Take(I, sp, c, w) || !SetHas(I.a, c)) { ok = false; break; }
                sp += I.back ? -w : w; pc++;
                break;
            }
            case OP_ANY: { int w = 1; uint32_t c = 0; if (!Take(I, sp, c, w)) { ok = false; break; } sp += I.back ? -w : w; pc++; break; }
            case OP_ANYNL: { int w = 1; uint32_t c = 0; if (!Take(I, sp, c, w) || IsLT(c)) { ok = false; break; } sp += I.back ? -w : w; pc++; break; }
            case OP_SPLIT: st.push_back({B_CHOICE, I.y, sp, 0, 0}); pc = I.x; break;
            case OP_JMP: pc = I.x; break;
            case OP_SAVE: setCap(I.a, sp); pc++; break;
            case OP_MATCH:
                if (mustEnd >= 0 && sp != mustEnd) { ok = false; break; }
                return true;
            case OP_BOL: if (sp != 0) ok = false; else pc++; break;
            case OP_BOLM: if (sp != 0 && !IsLT(uint32_t(s_[sp - 1]))) ok = false; else pc++; break;
            case OP_EOL: if (sp != n_) ok = false; else pc++; break;
            case OP_EOLM: if (sp != n_ && !IsLT(uint32_t(s_[sp]))) ok = false; else pc++; break;
            case OP_WORDB: if (WordAt(sp - 1) == WordAt(sp)) ok = false; else pc++; break;
            case OP_NWORDB: if (WordAt(sp - 1) != WordAt(sp)) ok = false; else pc++; break;
            case OP_BACKREF: {
                int32_t b = cap[I.a * 2], e = cap[I.a * 2 + 1];
                if (b < 0 || e < 0) { pc++; break; }
                int32_t len = e - b;
                int32_t from = I.back ? sp - len : sp;
                if (from < 0 || from + len > n_) { ok = false; break; }
                bool eq = true;
                for (int32_t k = 0; k < len; k++) {
                    uint32_t x = uint32_t(s_[b + k]), y = uint32_t(s_[from + k]);
                    if (x != y && !(p_.icase && Canon(x, p_.unicode) == Canon(y, p_.unicode))) { eq = false; break; }
                }
                if (!eq) { ok = false; break; }
                sp = I.back ? from : sp + len; pc++;
                break;
            }
            case OP_LOOK: {
                bool neg = I.b & 1, behind = (I.b & 2) != 0;
                std::vector<int32_t> c2 = cap;
                (void)behind;   // geriye bakma govdesi ters yonde derlendi: ayni sekilde calistirilir
                bool m = Run(int(I.a), sp, -1, c2);
                if (m == neg) { ok = false; break; }
                if (!neg) for (size_t k = 0; k < cap.size(); k++) if (c2[k] != cap[k]) setCap(uint32_t(k), c2[k]);
                pc++;
                break;
            }
            case OP_REGSET: setReg(I.a, sp); pc++; break;
            case OP_REGCHK: {
                // bos yineleme: govde hic karakter tuketmediyse bu yol basarisiz (ECMAScript RepeatMatcher)
                if (regs_[I.a] == sp) {
                    // sayacli dongude en az sayisi henuz tamamlanmadiysa bos yinelemeye izin ver
                    if ((I.b & 0x80000000u) && regs_[I.b & 0x7FFFFFFFu] + 1 < int32_t(I.c)) { pc++; break; }
                    ok = false; break;
                }
                pc++;
                break;
            }
            case OP_CLEAR:
                for (uint32_t g = I.a; g < I.b; g++) {
                    if (cap[g * 2] != -1) setCap(g * 2, -1);
                    if (cap[g * 2 + 1] != -1) setCap(g * 2 + 1, -1);
                }
                pc++;
                break;
            case OP_REPSET: {
                // a=tur b=deger c=en az x=en fazla y=acgozlu
                int32_t mx = I.x;
                int32_t cnt = 0, p = sp, d = I.back ? -1 : 1;
                auto can = [&](int32_t q) { return I.back ? (q > 0 && One(I.a, I.b, uint32_t(s_[q - 1]))) : (q < n_ && One(I.a, I.b, uint32_t(s_[q]))); };
                if (I.y) {
                    while (cnt < mx && can(p)) { p += d; cnt++; }
                    if (cnt < int32_t(I.c)) { ok = false; break; }
                    if (cnt > int32_t(I.c)) st.push_back({B_REP, pc, sp, cnt - 1, 0});
                    sp = p; pc++;
                } else {
                    while (cnt < int32_t(I.c) && can(p)) { p += d; cnt++; }
                    if (cnt < int32_t(I.c)) { ok = false; break; }
                    if (cnt < mx) st.push_back({B_REPL, pc, sp, cnt, 0});
                    sp = p; pc++;
                }
                break;
            }
            case OP_CNTINIT: setReg(I.a, -1); pc++; break;
            case OP_CNTLOOP: {
                uint32_t r = I.a & 0x7FFFFFFFu;
                bool greedy = (I.a & 0x80000000u) != 0;
                int32_t cnt = regs_[r] + 1;   // tamamlanan yineleme sayisi
                setReg(r, cnt);
                uint32_t mn = I.b, mx = I.c;
                if (uint32_t(cnt) < mn) { pc = I.x; break; }
                if (mx != kInf && uint32_t(cnt) >= mx) { pc = I.y; break; }
                if (greedy) { st.push_back({B_CHOICE, I.y, sp, 0, 0}); pc = I.x; }
                else { st.push_back({B_CHOICE, I.x, sp, 0, 0}); pc = I.y; }
                break;
            }
            }
            if (ok) continue;
            // geri izle
            for (;;) {
                if (st.empty()) return false;
                BT b = st.back();
                st.pop_back();
                if (b.k == B_CAP) { cap[size_t(b.a)] = b.b; continue; }
                if (b.k == B_REG) { regs_[size_t(b.a)] = b.b; continue; }
                if (b.k == B_CHOICE) { pc = b.pc; sp = b.sp; break; }
                if (b.k == B_REP) {
                    const Inst& R = code[size_t(b.pc)];
                    if (b.a > int32_t(R.c)) st.push_back({B_REP, b.pc, b.sp, b.a - 1, 0});
                    sp = R.back ? b.sp - b.a : b.sp + b.a; pc = b.pc + 1;
                    break;
                }
                if (b.k == B_REPL) {
                    const Inst& R = code[size_t(b.pc)];
                    int32_t p = R.back ? b.sp - b.a : b.sp + b.a;
                    if (R.back ? (p <= 0 || !One(R.a, R.b, uint32_t(s_[p - 1]))) : (p >= n_ || !One(R.a, R.b, uint32_t(s_[p])))) continue;
                    int32_t cnt = b.a + 1;
                    if (cnt < R.x) st.push_back({B_REPL, b.pc, b.sp, cnt, 0});
                    sp = R.back ? p - 1 : p + 1; pc = b.pc + 1;
                    break;
                }
            }
        }
    }
};

} // namespace rx
} // namespace js
} // namespace mer
