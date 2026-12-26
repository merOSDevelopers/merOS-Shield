// merOS Shield - GitHub Releases guncellemesi: platformdan bagimsiz kisim
// (denetleme, indirme, SHA-256 dogrulama, about:update sayfasi)
#include "updater.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cwctype>
#include <mutex>
#include <thread>
#include <vector>
#include "json.h"
#include "net.h"
#include "url.h"
#include "util.h"
#include "version.h"

namespace mer {
namespace upd {

namespace {

std::mutex g_mu;
Status g_st;
bool g_busy = false;
std::string g_digest;      // "sha256:..." (GitHub asset digest alani; varsa dogrulanir)
std::wstring g_assetUrl;

double NowMs() {
    using namespace std::chrono;
    return double(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

bool ValidRepo(const std::wstring& r) {
    size_t sl = r.find(L'/');
    if (sl == std::wstring::npos || sl == 0 || sl + 1 >= r.size() || r.find(L'/', sl + 1) != std::wstring::npos || r.size() > 140) return false;
    for (wchar_t c : r) if (!(iswalnum(c) || c == L'-' || c == L'_' || c == L'.' || c == L'/')) return false;
    return r.find(L"..") == std::wstring::npos;
}

std::vector<int> VerParts(std::wstring v) {
    std::vector<int> out;
    size_t i = 0;
    while (i < v.size() && !iswdigit(v[i])) i++;     // "v6.4.0", "merOS-6.4" ...
    while (i < v.size() && out.size() < 4) {
        if (!iswdigit(v[i])) break;
        int n = 0;
        while (i < v.size() && iswdigit(v[i])) { n = n * 10 + (v[i] - L'0'); if (n > 100000) n = 100000; i++; }
        out.push_back(n);
        if (i < v.size() && v[i] == L'.') i++; else break;
    }
    while (out.size() < 3) out.push_back(0);
    return out;
}

// ---- SHA-256 (FIPS 180-4), platformdan bagimsiz ----
struct Sha256 {
    uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    static uint32_t R(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }
    void Block(const unsigned char* p) {
        static const uint32_t k[64] = {
            0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be,
            0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa,
            0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967, 0x27b70a85,
            0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3,
            0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f,
            0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
        uint32_t w[64];
        for (int i = 0; i < 16; i++) w[i] = uint32_t(p[4 * i]) << 24 | uint32_t(p[4 * i + 1]) << 16 | uint32_t(p[4 * i + 2]) << 8 | p[4 * i + 3];
        for (int i = 16; i < 64; i++) {
            uint32_t s0 = R(w[i - 15], 7) ^ R(w[i - 15], 18) ^ (w[i - 15] >> 3), s1 = R(w[i - 2], 17) ^ R(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
        for (int i = 0; i < 64; i++) {
            uint32_t t1 = hh + (R(e, 6) ^ R(e, 11) ^ R(e, 25)) + ((e & f) ^ (~e & g)) + k[i] + w[i];
            uint32_t t2 = (R(a, 2) ^ R(a, 13) ^ R(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
            hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
    }
};

std::string Sha256Hex(const std::string& data) {
    Sha256 s;
    size_t n = data.size(), i = 0;
    const unsigned char* p = reinterpret_cast<const unsigned char*>(data.data());
    for (; i + 64 <= n; i += 64) s.Block(p + i);
    unsigned char tail[128] = {};
    size_t r = n - i;
    for (size_t j = 0; j < r; j++) tail[j] = p[i + j];
    tail[r] = 0x80;
    size_t tl = r + 9 <= 64 ? 64 : 128;
    uint64_t bits = uint64_t(n) * 8;
    for (int j = 0; j < 8; j++) tail[tl - 1 - j] = (unsigned char)(bits >> (8 * j));
    s.Block(tail);
    if (tl == 128) s.Block(tail + 64);
    static const char* hx = "0123456789abcdef";
    std::string out;
    for (uint32_t v : s.h) for (int j = 28; j >= 0; j -= 4) out += hx[(v >> j) & 15];
    return out;
}

void SetState(State s, const std::wstring& err = L"") {
    std::lock_guard<std::mutex> lk(g_mu);
    g_st.state = s;
    g_st.error = err;
}

FetchOptions GhOpts() {
    FetchOptions o;
    o.userAgent = std::wstring(L"merOSShield-Updater/") + kAppVersion;
    o.extraHeaders = L"Accept: application/vnd.github+json\r\nX-GitHub-Api-Version: 2022-11-28\r\n";
    return o;
}

void DoCheck(bool quiet) {
    std::wstring repo;
    { std::lock_guard<std::mutex> lk(g_mu); repo = g_st.repo; }
    if (!ValidRepo(repo) || repo.find(L"KULLANICI_ADIN") != std::wstring::npos) {
        SetState(State::Error, L"Güncelleme deposu ayarlanmamış. src/version.h içindeki kUpdateRepo değerine GitHub deponu yaz (örnek: mert/merOSShield).");
        return;
    }
    FetchOptions o = GhOpts();
    FetchResult r = Fetch(L"https://api.github.com/repos/" + repo + L"/releases/latest", 4 * 1024 * 1024, nullptr, 0, &o);
    if (!r.ok || r.status != 200) {
        std::wstring why = !r.ok ? NetErrorText(r.error)
                         : r.status == 404 ? L"Depoda yayınlanmış bir sürüm (Release) bulunamadı ya da depo gizli."
                         : r.status == 403 ? L"GitHub istek sınırı aşıldı; biraz sonra tekrar deneyin."
                         : L"GitHub yanıtı: HTTP " + std::to_wstring(r.status);
        if (quiet) SetState(State::Idle); else SetState(State::Error, why);
        return;
    }
    std::wstring text = DecodeBody(r.body, L"application/json; charset=utf-8");
    size_t pos = text.find(L'{');
    JsonValue j;
    if (pos == std::wstring::npos || !ParseJson(text, pos, j) || j.t != JsonValue::Obj) {
        if (quiet) SetState(State::Idle); else SetState(State::Error, L"GitHub yanıtı okunamadı.");
        return;
    }
    auto str = [&](const JsonValue* v) { return v && v->t == JsonValue::Str ? v->s : std::wstring(); };
    std::wstring tag = str(j.Get(L"tag_name"));
    // uygun dosya: once adinda "meros" gecen, yoksa ilk uygun uzantili dosya (.exe / .apk)
    const std::wstring suffix = platform::AssetSuffix();
    std::wstring aName, aUrl;
    uint64_t aSize = 0;
    std::string digest;
    if (const JsonValue* as = j.Get(L"assets")) {
        for (int pass = 0; pass < 2 && aUrl.empty(); pass++) {
            for (auto& a : as->a) {
                std::wstring n = str(a.Get(L"name")), ln = ToLower(n);
                if (!EndsWith(ln, suffix) || (pass == 0 && ln.find(L"meros") == std::wstring::npos)) continue;
                aName = n;
                aUrl = str(a.Get(L"browser_download_url"));
                const JsonValue* sz = a.Get(L"size");
                aSize = sz && sz->t == JsonValue::Num ? uint64_t(sz->n) : 0;
                digest = ToUtf8(ToLower(str(a.Get(L"digest"))));
                break;
            }
        }
    }
    std::lock_guard<std::mutex> lk(g_mu);
    g_st.latest = tag;
    g_st.releaseName = str(j.Get(L"name"));
    g_st.notes = str(j.Get(L"body"));
    g_st.releaseUrl = str(j.Get(L"html_url"));
    std::wstring pub = str(j.Get(L"published_at"));
    g_st.published = pub.size() >= 10 ? pub.substr(0, 10) : pub;
    g_st.assetName = aName;
    g_st.assetSize = aSize;
    g_st.checkedAt = NowMs();
    g_assetUrl = aUrl;
    g_digest = digest;
    if (tag.empty()) { g_st.state = quiet ? State::Idle : State::Error; g_st.error = L"Sürüm etiketi (tag) yok."; return; }
    if (CompareVersions(tag, g_st.current) > 0) {
        g_st.state = State::Available;
        g_st.error = aUrl.empty() ? std::wstring(L"Bu sürümde ") + (suffix == L".apk" ? L"Android (.apk)" : L"Windows (.exe)") +
                                        L" dosyası yok; sürüm sayfasından elle indirin."
                                  : L"";
    } else {
        g_st.state = State::UpToDate;
        g_st.error.clear();
    }
}

bool GithubHost(const std::wstring& host) { return host == L"github.com" || EndsWith(host, L".githubusercontent.com"); }

void DoInstall() {
    std::wstring url, name;
    std::string digest;
    {
        std::lock_guard<std::mutex> lk(g_mu);
        url = g_assetUrl; digest = g_digest; name = g_st.assetName;
        g_st.state = State::Downloading; g_st.got = 0; g_st.total = g_st.assetSize; g_st.error.clear();
    }
    // yalnizca GitHub'in kendi indirme adresleri (yonlendirme *.githubusercontent.com'a gider)
    Url u = ParseUrl(url);
    if (!u.ok || u.scheme != L"https" || !GithubHost(u.host)) { SetState(State::Error, L"Güvenilmeyen indirme adresi."); return; }
    FetchOptions o = GhOpts();
    o.extraHeaders = L"Accept: application/octet-stream\r\n";
    o.progress = [](uint64_t got, uint64_t total) {
        std::lock_guard<std::mutex> lk(g_mu);
        g_st.got = got;
        if (total) g_st.total = total;
    };
    FetchResult r = Fetch(url, 512u * 1024 * 1024, nullptr, 0, &o);
    if (!r.ok || r.status != 200 || r.truncated) {
        SetState(State::Error, !r.ok ? L"İndirme başarısız: " + NetErrorText(r.error) : L"İndirme başarısız (HTTP " + std::to_wstring(r.status) + L").");
        return;
    }
    Url fu = ParseUrl(r.finalUrl);
    if (!fu.ok || fu.scheme != L"https" || !GithubHost(fu.host)) { SetState(State::Error, L"İndirme beklenmeyen bir adrese yönlendirildi."); return; }
    std::wstring err;
    if (!platform::ValidPackage(r.body, err)) { SetState(State::Error, err); return; }
    if (!digest.empty()) {
        std::string want = digest.rfind("sha256:", 0) == 0 ? digest.substr(7) : digest;
        if (Sha256Hex(r.body) != want) { SetState(State::Error, L"Doğrulama başarısız: SHA-256 özeti GitHub'daki ile eşleşmiyor. Dosya kullanılmadı."); return; }
    }
    if (!platform::Install(r.body, name, err)) { SetState(State::Error, err); return; }
    SetState(State::Ready);
}

std::wstring MB(uint64_t b) { wchar_t s[32]; swprintf(s, 32, L"%.1f MB", double(b) / (1024.0 * 1024.0)); return s; }

std::wstring NotesHtml(const std::wstring& md) {
    // kucuk markdown: # baslik, - madde, **kalin**, `kod`, --- cizgi; geri kalan duz metin (HTML kacisli)
    std::wstring out, line;
    bool inList = false;
    auto inl = [](std::wstring t) {
        std::wstring e = HtmlEscape(t), r;
        bool b = false, c = false;
        for (size_t i = 0; i < e.size(); i++) {
            if (e[i] == L'*' && i + 1 < e.size() && e[i + 1] == L'*') { r += b ? L"</b>" : L"<b>"; b = !b; i++; }
            else if (e[i] == L'`') { r += c ? L"</code>" : L"<code>"; c = !c; }
            else r += e[i];
        }
        if (c) r += L"</code>";
        if (b) r += L"</b>";
        return r;
    };
    auto flush = [&](const std::wstring& l0) {
        std::wstring l = Trim(l0);
        bool item = StartsWith(l, L"- ") || StartsWith(l, L"* ");
        if (item && !inList) { out += L"<ul>"; inList = true; }
        if (!item && inList) { out += L"</ul>"; inList = false; }
        if (l.empty()) return;
        if (item) out += L"<li>" + inl(l.substr(2)) + L"</li>";
        else if (l == L"---" || l == L"***") out += L"<hr>";
        else if (l[0] == L'#') { size_t k = l.find_first_not_of(L'#'); out += L"<h3>" + inl(Trim(l.substr(k == std::wstring::npos ? l.size() : k))) + L"</h3>"; }
        else out += L"<p>" + inl(l) + L"</p>";
    };
    for (wchar_t c : md.substr(0, 20000)) { if (c == L'\n') { flush(line); line.clear(); } else if (c != L'\r') line += c; }
    flush(line);
    if (inList) out += L"</ul>";
    return out;
}

} // namespace

std::string Sha256HexForTest(const std::string& data) { return Sha256Hex(data); }

int CompareVersions(const std::wstring& a, const std::wstring& b) {
    auto x = VerParts(a), y = VerParts(b);
    size_t n = std::max(x.size(), y.size());
    x.resize(n, 0); y.resize(n, 0);
    for (size_t i = 0; i < n; i++) if (x[i] != y[i]) return x[i] < y[i] ? -1 : 1;
    return 0;
}

void Init() {
    platform::Cleanup();
    std::wstring repo = platform::RepoSetting(kUpdateRepo);
    std::lock_guard<std::mutex> lk(g_mu);
    g_st.current = kAppVersion;
    g_st.repo = ValidRepo(repo) ? repo : std::wstring(kUpdateRepo);
}

Status Get() {
    std::lock_guard<std::mutex> lk(g_mu);
    return g_st;
}

bool IsLive() {
    std::lock_guard<std::mutex> lk(g_mu);
    return g_st.state == State::Checking || g_st.state == State::Downloading;
}

void CheckAsync(bool quiet) {
    {
        std::lock_guard<std::mutex> lk(g_mu);
        if (g_busy || g_st.state == State::Downloading || g_st.state == State::Ready) return;
        g_busy = true;
        if (!quiet) g_st.state = State::Checking;
    }
    std::thread([quiet]() {
        DoCheck(quiet);
        std::lock_guard<std::mutex> lk(g_mu);
        g_busy = false;
    }).detach();
}

void InstallAsync() {
    {
        std::lock_guard<std::mutex> lk(g_mu);
        if (g_busy || g_st.state != State::Available || g_assetUrl.empty()) return;
        g_busy = true;
        g_st.state = State::Downloading;
    }
    std::thread([]() {
        DoInstall();
        std::lock_guard<std::mutex> lk(g_mu);
        g_busy = false;
    }).detach();
}

bool Restart() { return platform::Restart(); }

void HandleQuery(const std::wstring& query) {
    if (query.find(L"check") != std::wstring::npos) CheckAsync(false);
    else if (query.find(L"install") != std::wstring::npos) InstallAsync();
    Status s = Get();
    // ilk ziyaret ya da 10 dakikadan eski sonuc: kendiliginden denetle
    if (query.empty() && (s.state == State::Idle || ((s.state == State::UpToDate || s.state == State::Error) && NowMs() - s.checkedAt > 600000)))
        CheckAsync(false);
}

std::wstring PageHtml(bool tr, bool mobile) {
    auto TT = [tr](const wchar_t* a, const wchar_t* b) { return std::wstring(tr ? a : b); };
    Status s = Get();
    bool live = s.state == State::Checking || s.state == State::Downloading;
    std::wstring css =
        L"<style>body{margin:0;background:#0f1117;color:#e8eaf0;font-family:'Segoe UI',Roboto,sans-serif}"
        L".u{max-width:720px;margin:0 auto;padding:56px 28px}"
        L".bas{display:flex;align-items:center;gap:18px;margin-bottom:28px}"
        L".logo{width:64px;height:64px;border-radius:16px;background:linear-gradient(135deg,#5b6cff,#a855f7);display:flex;align-items:center;justify-content:center;font-size:34px;font-weight:700;color:#fff;flex:none}"
        L"h1{font-size:28px;margin:0;font-weight:600}.alt{color:#9aa1ad;margin:4px 0 0}"
        L".kart{background:#181b23;border:1px solid #262a35;border-radius:14px;padding:22px 24px;margin-top:16px}"
        L".dur{display:flex;align-items:center;gap:14px;font-size:17px}.ik{width:34px;height:34px;border-radius:50%;display:flex;align-items:center;justify-content:center;font-size:19px;flex:none}"
        L".ok{background:#123522;color:#4ade80}.yeni{background:#1d2a55;color:#8ea6ff}.uyari{background:#3a2a12;color:#fbbf24}.bekle{background:#262a35;color:#cbd5e1}"
        L".dugme{display:inline-block;background:#5b6cff;color:#fff;text-decoration:none;padding:10px 22px;border-radius:22px;font-weight:600}"
        L".ikinci{display:inline-block;color:#8ea6ff;text-decoration:none;padding:10px 12px}"
        L".sira{display:flex;align-items:center;flex-wrap:wrap;gap:12px 16px;margin-top:16px}.boyut{color:#7b8291;font-size:13px}"
        L".cubuk{height:8px;background:#262a35;border-radius:4px;margin-top:16px;overflow:hidden}.dolu{height:8px;background:#5b6cff;border-radius:4px}"
        L".not{color:#cbd5e1;font-size:14px;line-height:1.55}.not h3{font-size:15px;margin:14px 0 6px;color:#e8eaf0}.not ul{margin:6px 0;padding-left:22px}"
        L".not code{background:#262a35;border-radius:4px;padding:1px 5px;font-family:Consolas,monospace;font-size:13px}.not hr{border:0;border-top:1px solid #262a35;margin:14px 0}"
        L".kucuk{color:#7b8291;font-size:13px;margin-top:10px;line-height:1.5}";
    if (mobile) css += L".u{padding:28px 16px}.bas{gap:14px;margin-bottom:18px}.logo{width:54px;height:54px;font-size:28px;border-radius:14px}h1{font-size:23px}"
                       L".kart{padding:18px;border-radius:16px}.dur{font-size:16px}.dugme{padding:12px 24px;font-size:15px}";
    css += L"</style>";
    std::wstring h = L"<html><head><meta name=viewport content='width=device-width'><title>" + TT(L"merOS Shield Hakkında", L"About merOS Shield") + L"</title>";
    if (live && !mobile) h += L"<meta http-equiv=refresh content=\"1;url=about:update\">";
    h += css + L"</head><body><div class=u><div class=bas><div class=logo>M</div><div><h1>merOS Shield</h1><p class=alt>" +
         TT(L"Sürüm ", L"Version ") + HtmlEscape(s.current) + (mobile ? L" · Android" : L" (64 bit)") + L" · MerEngine + merJS</p></div></div><div class=kart>";
    auto row = [&](const wchar_t* cls, const wchar_t* icon, const std::wstring& text) {
        h += std::wstring(L"<div class=dur><div class='ik ") + cls + L"'>" + icon + L"</div><div>" + text + L"</div></div>";
    };
    switch (s.state) {
    case State::Idle:
    case State::Checking:
        row(L"bekle", L"⟳", TT(L"Güncellemeler denetleniyor…", L"Checking for updates…"));
        break;
    case State::UpToDate:
        row(L"ok", L"✓", TT(L"merOS Shield güncel", L"merOS Shield is up to date"));
        h += L"<div class=kucuk>" + TT(L"Son sürüm: ", L"Latest release: ") + HtmlEscape(s.latest.empty() ? s.current : s.latest) + L"</div>";
        h += L"<div class=sira><a class=ikinci href='about:update?check'>" + TT(L"Tekrar denetle", L"Check again") + L"</a></div>";
        break;
    case State::Available:
        row(L"yeni", L"↑", std::wstring(TT(L"Yeni sürüm hazır: ", L"Update available: ")) + L"<b>" + HtmlEscape(s.latest) + L"</b>" +
            (s.published.empty() ? L"" : L" <span class=alt>· " + HtmlEscape(s.published) + L"</span>"));
        h += L"<div class=sira>";
        if (s.error.empty()) {
            h += L"<a class=dugme href='about:update?install'>" + TT(L"Şimdi güncelle", L"Update now") + L"</a>";
            if (s.assetSize) h += L"<span class=boyut>" + HtmlEscape(s.assetName) + L" · " + MB(s.assetSize) + L"</span>";
        } else h += L"<div class=kucuk>" + HtmlEscape(s.error) + L"</div>";
        if (!s.releaseUrl.empty()) h += L"<a class=ikinci href='" + HtmlEscape(s.releaseUrl) + L"'>" + TT(L"Sürüm sayfası", L"Release page") + L"</a>";
        h += L"</div>";
        break;
    case State::Downloading: {
        int pct = s.total ? int(std::min<uint64_t>(100, s.got * 100 / s.total)) : 0;
        row(L"yeni", L"↓", std::wstring(TT(L"Güncelleme indiriliyor… ", L"Downloading update… ")) + (s.total ? std::to_wstring(pct) + L"%" : L""));
        h += L"<div class=cubuk><div class=dolu style='width:" + std::to_wstring(s.total ? pct : 8) + L"%'></div></div>";
        h += L"<div class=kucuk>" + MB(s.got) + (s.total ? L" / " + MB(s.total) : L"") + L"</div>";
        break;
    }
    case State::Ready:
        if (mobile) {
            row(L"ok", L"✓", TT(L"Güncelleme indirildi ve doğrulandı. Android yükleyicisinde <b>Güncelle</b>'ye dokun.",
                                L"Update downloaded and verified. Tap <b>Update</b> in the Android installer."));
            h += L"<div class=kucuk>" + TT(L"İlk seferde Android, merOS Shield'ın uygulama yüklemesine izin vermeni isteyebilir: Ayarlar'da <b>Bu kaynaktan izin ver</b>'i aç, sonra geri dön.",
                                           L"The first time, Android may ask you to allow merOS Shield to install apps: turn on <b>Allow from this source</b> in Settings, then come back.") + L"</div>";
            h += L"<div class=sira><a class=dugme href='about:update?restart'>" + TT(L"Yükleyiciyi aç", L"Open installer") + L"</a></div>";
        } else {
            row(L"ok", L"✓", TT(L"Güncelleme yüklendi. Bitirmek için merOS Shield'ı yeniden başlatın.", L"Update installed. Relaunch merOS Shield to finish."));
            h += L"<div class=sira><a class=dugme href='about:update?restart'>" + TT(L"Yeniden başlat", L"Relaunch") + L"</a></div>";
        }
        break;
    case State::Error:
        row(L"uyari", L"!", TT(L"Güncelleme tamamlanamadı", L"Couldn't update"));
        h += L"<div class=kucuk>" + HtmlEscape(s.error) + L"</div>";
        h += L"<div class=sira><a class=ikinci href='about:update?check'>" + TT(L"Tekrar dene", L"Try again") + L"</a></div>";
        break;
    }
    h += L"</div>";
    if ((s.state == State::Available || s.state == State::Downloading || s.state == State::Ready) && !s.notes.empty())
        h += std::wstring(L"<div class=kart><div class=alt style='margin:0 0 6px'>") + TT(L"Bu sürümde yenilikler", L"What's new") +
             (s.releaseName.empty() ? L"" : L" — " + HtmlEscape(s.releaseName)) + L"</div><div class=not>" + NotesHtml(s.notes) + L"</div></div>";
    h += std::wstring(L"<div class=kucuk style='margin-top:22px'>") + TT(L"Güncellemeler GitHub Releases'tan alınır: ", L"Updates come from GitHub Releases: ") +
         L"<a style='color:#8ea6ff' href='https://github.com/" + HtmlEscape(s.repo) + L"/releases'>github.com/" + HtmlEscape(s.repo) + L"</a>. " +
         TT(L"İndirilen dosya GitHub'daki SHA-256 özetiyle doğrulanır.", L"The download is verified against GitHub's SHA-256 digest.") +
         (mobile ? TT(L" Android ayrıca yeni APK'nın aynı anahtarla imzalandığını denetler.", L" Android also checks that the new APK is signed with the same key.") : L"") +
         L"</div>";
    h += L"</div></body></html>";
    return h;
}

} // namespace upd
} // namespace mer
