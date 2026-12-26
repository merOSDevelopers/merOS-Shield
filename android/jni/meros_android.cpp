// merOS Shield Android (deneysel): MerEngine + merJS'in Android platform katmani.
// Masaustundeki main.cpp'nin sayfa is parcacigi mantiginin sade bir kopyasi:
//  - ag, metin olcumu, resim cozme ve cizim Java tarafinda (Bridge.java), JNI ile
//  - DOM, CSS, merJS ve yerlesim bu kutuphanede, sekme basina bir is parcaciginda
// Arayuz is parcacigi hicbir zaman sayfayi beklemez: cizim listesi degismez kopya olarak yayimlanir.
#include <pthread.h>
#include <unistd.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include "blocklist.h"
#include "css.h"
#include "dom.h"
#include "js/js.h"
#include "layout.h"
#include "net.h"
#include "style.h"
#include "url.h"
#include "util.h"
#include "youtube.h"
#include "platform_android.h"
#include "updater.h"
#include "ws_core.h"
#include "version.h"

using namespace mer;

namespace {

using android::Env;
using android::JStr;
using android::WStr;

double NowMs() {
    return double(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
}

std::atomic<bool> g_ytLite{true};
std::atomic<bool> g_dark{false};   // sistem koyu temasi (ic sayfalar icin)

} // namespace

// ---------------- Ag (net.h, Android) ----------------
namespace mer {

FetchResult Fetch(const std::wstring& url, size_t maxBytes, const std::atomic<int>* cancel, int expected, const FetchOptions* opt) {
    FetchResult r;
    if (cancel && cancel->load() != expected) return r;
    FetchOptions o = opt ? *opt : FetchOptions();
    std::wstring hdr = o.extraHeaders;
    if (!o.userAgent.empty()) hdr += L"User-Agent: " + o.userAgent + L"\r\n";
    if (!o.contentType.empty()) hdr += L"Content-Type: " + o.contentType + L"\r\n";
    if (!o.referer.empty()) hdr += L"Referer: " + o.referer + L"\r\n";
    int st = android::HttpRequest(url, o.method, hdr, o.body, maxBytes, r.body, r.finalUrl, r.contentType, r.truncated,
                                  o.progress ? &o.progress : nullptr);
    r.status = DWORD(st);
    r.ok = st > 0;
    if (r.finalUrl.empty()) r.finalUrl = url;
    if (cancel && cancel->load() != expected) r.ok = false;
    return r;
}

std::wstring DecodeBody(const std::string& body, const std::wstring& contentType) {
    std::wstring ct = ToLower(contentType);
    // UTF-8 varsayilan; latin1/windows-1254 gibi eski kodlamalar icin basit 8-bit
    if (ct.find(L"charset=iso-8859") != std::wstring::npos || ct.find(L"charset=windows-125") != std::wstring::npos) {
        std::wstring w;
        w.reserve(body.size());
        for (unsigned char c : body) w += wchar_t(c);
        return w;
    }
    return FromUtf8(reinterpret_cast<const uint8_t*>(body.data()), body.size());
}

std::wstring ReferrerFor(const std::wstring& docUrl, const std::wstring& target) {
    Url d = ParseUrl(docUrl), t = ParseUrl(target);
    if (!d.ok || !t.ok) return L"";
    if (d.scheme == L"https" && t.scheme == L"http") return L"";
    if (d.Origin() == t.Origin()) {
        std::wstring s = d.ToString();
        size_t h = s.find(L'#');
        return h == std::wstring::npos ? s : s.substr(0, h);
    }
    return d.Origin() + L"/";
}

FetchOptions SubresourceOpts(const std::wstring& docUrl, const std::wstring& target) {
    FetchOptions o;
    o.referer = ReferrerFor(docUrl, target);
    Url d = ParseUrl(docUrl), t = ParseUrl(target);
    if (d.ok && t.ok && d.Origin() != t.Origin()) o.extraHeaders = L"Origin: " + d.Origin() + L"\r\n";
    return o;
}

std::wstring NetErrorText(DWORD err) { return L"Bağlantı kurulamadı (" + std::to_wstring(err) + L")"; }

// WebSocket: Java soketi/TLS (ui_android.cpp) uzerinde platformdan bagimsiz RFC 6455 cekirdegi (src/ws_core.cpp)
namespace {
struct JTransport : wscore::Transport {
    std::shared_ptr<android::JSock> s;
    int Read(char* buf, int n) override { return android::SockRead(*s, buf, n); }
    bool Write(const char* d, size_t n) override { return android::SockWrite(*s, d, n); }
    void Close() override { android::SockClose(*s); }
};
}
struct WsConn { std::unique_ptr<wscore::Conn> c; };

WsOpenResult WsOpen(const std::wstring& url, const std::wstring& protocols, const std::wstring& origin, const std::wstring& extraHeaders) {
    WsOpenResult r;
    std::wstring hu = url, lu = ToLower(url);
    if (StartsWith(lu, L"wss://")) hu = L"https://" + url.substr(6);
    else if (StartsWith(lu, L"ws://")) hu = L"http://" + url.substr(5);
    Url u = ParseUrl(hu);
    if (!u.ok || (u.scheme != L"http" && u.scheme != L"https") || u.host.empty()) { r.error = 1; return r; }
    bool tls = u.IsSecure();
    int port = u.port ? u.port : (tls ? 443 : 80);
    std::wstring err;
    auto sock = android::SockConnect(u.host, port, tls, 15000, err);
    if (!sock) { r.error = 2; return r; }
    auto t = std::make_unique<JTransport>();
    t->s = sock;
    std::wstring hostHdr = u.host + ((tls && port == 443) || (!tls && port == 80) ? L"" : L":" + std::to_wstring(port));
    std::string left;
    wscore::HandshakeResult h = wscore::Handshake(*t, ToUtf8(hostHdr), ToUtf8(u.path.empty() ? std::wstring(L"/") : u.path), ToUtf8(protocols),
                                                  ToUtf8(origin), ToUtf8(extraHeaders), left);
    r.status = DWORD(h.status);
    if (!h.ok) { t->Close(); r.error = 3; return r; }
    android::SockSetTimeout(*sock, 0);   // acik baglantida iletiler arasi bekleme sinirsiz
    r.protocol = FromUtf8(reinterpret_cast<const uint8_t*>(h.protocol.data()), h.protocol.size());
    auto c = std::make_shared<WsConn>();
    c->c = std::make_unique<wscore::Conn>(std::move(t), std::move(left));
    r.conn = c;
    return r;
}
int WsReceive(WsConn& c, std::string& data, bool& binary, int& code, std::string& reason) { return c.c ? c.c->Receive(data, binary, code, reason) : -1; }
bool WsSend(WsConn& c, const std::string& data, bool binary) { return c.c && c.c->Send(data, binary); }
void WsClose(WsConn& c, int code, const std::string& reason) { if (c.c) c.c->Close(code, reason); }
void WsAbort(WsConn& c) { if (c.c) c.c->Abort(); }

// ---------------- Guncelleme (GitHub Releases) - Android platform kismi ----------------
namespace upd {
namespace platform {
std::wstring RepoSetting(const std::wstring& fallback) { return fallback; }
void Cleanup() {}
const wchar_t* AssetSuffix() { return L".apk"; }
bool ValidPackage(const std::string& body, std::wstring& err) {
    // APK = ZIP: "PK\x03\x04" ile baslar
    if (body.size() < 64 * 1024 || body[0] != 'P' || body[1] != 'K' || body[2] != 3 || body[3] != 4) { err = L"İndirilen dosya geçerli bir Android paketi (APK) değil."; return false; }
    return true;
}
bool Install(const std::string& body, const std::wstring& name, std::wstring& err) { return android::InstallApk(body, name, err); }
bool Restart() { std::wstring err; return android::OpenApkInstaller(err); }
} // namespace platform
} // namespace upd

} // namespace mer

namespace {

// ---------------- Metin olcumu (Java Paint) ----------------
class JniMeasurer : public ITextMeasurer {
public:
    int Font(const Style& s) override {
        float size = std::max(4.f, std::min(std::round(s.fontSize * 2.f) / 2.f, 300.f));
        int weight = std::max(100, std::min(s.weight, 950));
        std::wstring key = s.family + L"|" + std::to_wstring(int(size * 2)) + L"|" + std::to_wstring(weight) + (s.italic ? L"i" : L"n");
        std::lock_guard<std::mutex> g(mu_);
        auto it = keys_.find(key);
        if (it != keys_.end()) return it->second;
        int id = int(fonts_.size());
        FontMetrics m{size * 0.9f, size * 1.33f, size * 0.28f};
        android::FontCreated(id, s.family, size, weight, s.italic, m.baseline, m.height, m.space);
        fonts_.push_back(m);
        keys_[key] = id;
        return id;
    }
    float Width(int font, const std::wstring& text) override {
        if (text.empty() || font < 0) return 0;
        std::wstring key = std::to_wstring(font);
        key += L'\x1';
        key += text;
        {
            std::lock_guard<std::mutex> g(mu_);
            auto it = widths_.find(key);
            if (it != widths_.end()) return it->second;
        }
        float w = android::MeasureText(font, text);
        std::lock_guard<std::mutex> g(mu_);
        if (widths_.size() > 300000) widths_.clear();
        widths_[key] = w;
        return w;
    }
    FontMetrics Metrics(int font) override {
        std::lock_guard<std::mutex> g(mu_);
        return font >= 0 && size_t(font) < fonts_.size() ? fonts_[size_t(font)] : FontMetrics();
    }

private:
    std::mutex mu_;
    std::vector<FontMetrics> fonts_;
    std::unordered_map<std::wstring, int> keys_;
    std::unordered_map<std::wstring, float> widths_;
};
JniMeasurer g_measurer;

// ---------------- Resimler (boyutlar; pikseller Java'da) ----------------
struct ImgEntry { int state = 0; float w = 0, h = 0; };

class AndroidImages : public IImageProvider {
public:
    std::wstring base;
    std::mutex mu;
    std::unordered_map<std::wstring, ImgEntry> map;

    static std::wstring SrcOf(const Node* n) {
        const std::wstring* src = n->Attr(L"src");
        const std::wstring* lazy = n->Attr(L"data-src");
        if (!lazy) lazy = n->Attr(L"data-lazy-src");
        if (!lazy) lazy = n->Attr(L"data-original");
        std::wstring s = src ? Trim(*src) : L"";
        if (lazy && !Trim(*lazy).empty() && (s.empty() || StartsWith(ToLower(s), L"data:"))) return Trim(*lazy);
        if (s.empty()) {
            const std::wstring* set = n->Attr(L"srcset");
            if (!set) set = n->Attr(L"data-srcset");
            if (set) {
                std::wstring first = Trim(*set);
                size_t c = first.find(L',');
                if (c != std::wstring::npos) first = first.substr(0, c);
                size_t sp = first.find(L' ');
                if (sp != std::wstring::npos) first = first.substr(0, sp);
                return Trim(first);
            }
        }
        return s;
    }
    std::wstring UrlOf(const Node* n) const {
        std::wstring s = SrcOf(n);
        if (s.empty()) return L"";
        if (StartsWith(ToLower(s), L"data:")) return s;
        return ResolveUrl(base, s);
    }
    bool Lookup(const Node* img, float& w, float& h, std::wstring& key) override {
        if (img->name == L"video") {
            key = VideoKey(img);
            w = 300; h = 150;
            if (const std::wstring* mh = img->Attr(L"data-max-height")) { (void)mh; w = 1280; h = 720; }
            return true;
        }
        if (img->name == L"svg") return false;
        std::wstring u = UrlOf(img);
        if (u.empty()) return false;
        std::lock_guard<std::mutex> g(mu);
        auto it = map.find(u);
        if (it == map.end() || it->second.state != 1) return false;
        w = it->second.w; h = it->second.h; key = u;
        return true;
    }
    bool LookupUrl(const std::wstring& url, float& w, float& h) override {
        std::lock_guard<std::mutex> g(mu);
        auto it = map.find(url);
        if (it == map.end() || it->second.state != 1) return false;
        w = it->second.w; h = it->second.h;
        return true;
    }
};

// ---------------- Sayfa ----------------
struct Page;
void PageLog(Page* p, int level, const std::wstring& msg);
bool PageNodeRect(Page* p, const Node* n, double& x, double& y, double& w, double& h);
void PageRequestScript(Page* p, Node* node, const std::wstring& url);
void PageSubmit(Page* p, Node* form, Node* submitter, bool fromScript);
void PageSetUrl(Page* p, const std::wstring& url);

struct PageHost : js::Host {
    Page* page = nullptr;
    void Log(int level, const std::wstring& msg) override { PageLog(page, level, msg); }
    void Navigate(const std::wstring& url) override;
    std::wstring PageUrl() override;
    std::wstring Resolve(const std::wstring& rel) override;
    void ViewportSize(double& w, double& h) override;
    bool NodeRect(const Node* n, double& x, double& y, double& w, double& h) override { return PageNodeRect(page, n, x, y, w, h); }
    void SetUrlNoNav(const std::wstring& url) override { PageSetUrl(page, url); }
    void HistoryGo(int) override {}
    void RequestScript(Node* n, const std::wstring& url) override { PageRequestScript(page, n, url); }
    void SubmitForm(Node* f, Node* s) override { PageSubmit(page, f, s, true); }
    bool CheckRequest(const std::wstring& url) override;
    bool YouTubeStreamAllowed() override;
    std::function<void(int, int, std::shared_ptr<std::vector<uint8_t>>)> VideoSink(const Node* n) override;
    bool RunAsync(std::function<void()> work, std::function<void()> done) override;
};

struct Page {
    long long handle = 0;
    std::wstring url, base, title, source, fileDir;
    bool secure = false, internal = false, js = true, ytLite = false;
    bool updPage = false;          // about:update: durum degistikce yerinde yeniden cizilir
    double updDue = 0;
    std::wstring updHtml;
    std::unique_ptr<Document> doc;
    std::vector<Style> styles;
    std::map<std::wstring, std::wstring> cssCache;
    std::set<std::wstring> cssPending;
    std::unique_ptr<js::Runtime> rt;
    PageHost host;
    AndroidImages images;
    std::vector<std::wstring> imageQueue;
    int imagesInFlight = 0;
    Node* focused = nullptr;
    std::vector<Node*> byId;
    std::shared_ptr<const PageLayout> layout;
    float styleW = 0;
    bool styleQueued = false, layoutQueued = false, activated = false;
    double styleDue = 0;
    // is parcacigi
    std::mutex qmu;
    std::condition_variable qcv;
    std::deque<std::function<void()>> q;
    std::atomic<bool> quit{false}, interrupt{false};
    std::atomic<float> viewW{400.f}, viewH{700.f}, scrollY{0.f};
    std::atomic<int> blocked{0}, jsErrors{0};
    void Post(std::function<void()> f) {
        { std::lock_guard<std::mutex> g(qmu); if (quit) return; q.push_back(std::move(f)); }
        qcv.notify_one();
    }
};

std::mutex g_pagesMu;
std::unordered_map<long long, std::shared_ptr<Page>> g_pages;
std::atomic<long long> g_nextHandle{1};

std::shared_ptr<Page> FindPage(long long h) {
    std::lock_guard<std::mutex> g(g_pagesMu);
    auto it = g_pages.find(h);
    return it == g_pages.end() ? nullptr : it->second;
}

void PostPage(long long h, std::function<void(Page&)> f) {
    auto p = FindPage(h);
    if (!p) return;
    Page* raw = p.get();
    p->Post([raw, f]() { f(*raw); });
}

void AfterJs(Page& p);
// fetch / XHR: istek arka planda, sonuc sayfa is parcacigina doner (sayfa kapandiysa atilir)
std::atomic<int> g_asyncNet{0};
bool PageHost::RunAsync(std::function<void()> work, std::function<void()> done) {
    if (!page || page->quit || g_asyncNet.load() > 32) return false;
    long long h = page->handle;
    js::Runtime* rt0 = page->rt.get();
    g_asyncNet++;
    std::thread([h, rt0, work, done]() {
        try { work(); } catch (...) {}
        g_asyncNet--;
        // istegi baslatan calisma ortami hala ayni mi (sayfa yenilendiyse yanit atilir)
        PostPage(h, [rt0, done](Page& p) { if (!p.rt || p.rt.get() != rt0) return; done(); AfterJs(p); });
    }).detach();
    return true;
}

std::wstring PageHost::PageUrl() { return page->url; }
std::wstring PageHost::Resolve(const std::wstring& rel) { return ResolveUrl(page->base, rel); }
void PageHost::ViewportSize(double& w, double& h) { w = page->viewW.load(); h = page->viewH.load(); }
void PageHost::Navigate(const std::wstring& url) { if (page->rt) page->rt->pendingNav = url; }
bool PageHost::YouTubeStreamAllowed() { return page && page->ytLite; }
// Video kareleri (oynatici is parcacigindan, RGBA) dogrudan arayuze: sayfa is parcacigini mesgul etmez
std::function<void(int, int, std::shared_ptr<std::vector<uint8_t>>)> PageHost::VideoSink(const Node* n) {
    if (!page) return {};
    long long h = page->handle;
    std::wstring key = VideoKey(n);
    return [h, key](int w, int ht, std::shared_ptr<std::vector<uint8_t>> px) { android::VideoFrame(h, key, w, ht, std::move(px)); };
}
bool PageHost::CheckRequest(const std::wstring& url) {
    Url u = ParseUrl(url);
    if (!u.ok || (u.scheme != L"https" && u.scheme != L"http")) return false;
    if (page->secure && u.scheme == L"http") return false;
    if (IsBlockedHost(u.host)) { page->blocked++; return false; }
    return true;
}

bool SubresourceAllowed(Page& p, const std::wstring& url) {
    Url u = ParseUrl(url);
    if (!u.ok || (u.scheme != L"https" && u.scheme != L"http")) return false;
    if (p.secure && u.scheme == L"http") return false;
    if (IsBlockedHost(u.host)) { p.blocked++; return false; }
    return true;
}

// ---------------- Arayuze bildirimler ----------------
void PageLog(Page* p, int level, const std::wstring& msg) {
    if (!p) return;
    if (level >= 2) p->jsErrors++;
    android::PageLog(p->handle, level, msg);
}

void PostTitle(Page& p) { android::PageTitle(p.handle, p.title.empty() ? p.url : p.title); }

void PageNavigateTo(Page& p, const std::wstring& url, const std::wstring& method = L"GET", const std::string& body = "", const std::wstring& ctype = L"") {
    android::PageNavigate(p.handle, url, method, body, ctype);
}

void PageSetUrl(Page* p, const std::wstring& url) {
    if (!p) return;
    Url u = ParseUrl(url), cur = ParseUrl(p->url);
    if (!u.ok || u.Origin() != cur.Origin()) return;
    p->url = url;
    android::PageUrl(p->handle, url);
}

// ---------------- Stil ve yerlesim ----------------
void BuildSheet(Page& p, StyleSheet& sheet, std::vector<std::wstring>* missing, float vw, float vh) {
    sheet.vw = vw;
    sheet.vh = vh;
    sheet.pageBase = p.base;
    std::set<std::wstring> missingSet;
    sheet.importer = [&](const std::wstring& url) -> const std::wstring* {
        auto it = p.cssCache.find(url);
        if (it != p.cssCache.end()) return &it->second;
        if (missing && missingSet.insert(url).second) missing->push_back(url);
        return nullptr;
    };
    std::vector<Node*> st{p.doc->root.get()};
    int linkCount = 0;
    while (!st.empty()) {
        Node* n = st.back();
        st.pop_back();
        if (n->kind == Node::Elem) {
            if (n->name == L"style") {
                const std::wstring* m = n->Attr(L"media");
                if (!m || MediaMatches(*m, vw, vh)) sheet.Add(StyleText(n), p.base);
                continue;
            }
            if (n->name == L"link") {
                auto* rel = n->Attr(L"rel");
                auto* href = n->Attr(L"href");
                if (rel && href && ToLower(*rel).find(L"stylesheet") != std::wstring::npos && ToLower(*rel).find(L"alternate") == std::wstring::npos && !n->Attr(L"disabled")) {
                    const std::wstring* m = n->Attr(L"media");
                    if ((!m || MediaMatches(*m, vw, vh)) && ++linkCount <= 32) {
                        std::wstring abs = ResolveUrl(p.base, *href);
                        auto it = p.cssCache.find(abs);
                        if (it != p.cssCache.end()) sheet.Add(it->second, abs);
                        else if (missing && missingSet.insert(abs).second) missing->push_back(abs);
                    }
                }
                continue;
            }
            if (n->name == L"script" || n->name == L"svg" || n->name == L"template") continue;
        }
        for (size_t i = n->kids.size(); i-- > 0;) st.push_back(n->kids[i].get());
    }
    sheet.importer = nullptr;
    sheet.BuildIndex();
}

StyleContext MakeCtx(const Page& p, float vw, float vh) {
    StyleContext c;
    c.vw = vw;
    c.vh = vh;
    c.scripting = p.js;
    return c;
}

void RequestRestyle(Page& p, double ms) {
    if (p.styleQueued) return;
    p.styleQueued = true;
    p.styleDue = NowMs() + ms;
}

void ScanImages(Page& p);

// Cizim listesini arayuze ver (degismez kopya + cozulmus baglantilar)
void PublishLayout(Page& p) {
    auto links = std::make_shared<std::vector<std::wstring>>();
    for (auto& l : p.layout->links) links->push_back(ResolveUrl(p.base, l));
    android::PageLayoutReady(p.handle, p.layout, links);
}

void DoLayout(Page& p) {
    p.layoutQueued = false;
    if (!p.doc) return;
    float vw = p.viewW, vh = p.viewH;
    auto L = std::make_shared<PageLayout>();
    LayoutPage(*p.doc, p.styles, std::max(200.f, vw), g_measurer, *L, &p.images, vh);
    L->viewW = vw;
    p.layout = L;
    PublishLayout(p);
}

void Restyle(Page& p, bool fetchMissing) {
    p.styleQueued = false;
    if (!p.doc) return;
    StyleSheet sheet;
    std::vector<std::wstring> missing;
    float vw = p.viewW, vh = p.viewH;
    BuildSheet(p, sheet, &missing, vw, vh);
    p.styles = ComputeStyles(*p.doc, sheet, MakeCtx(p, vw, vh));
    p.styleW = vw;
    if (p.rt) p.rt->dirty = false;
    p.byId.clear();
    p.layoutQueued = true;
    if (fetchMissing) {
        for (auto& u : missing) {
            if (p.cssPending.count(u)) continue;
            if (!SubresourceAllowed(p, u)) { p.cssCache[u] = L""; continue; }
            p.cssPending.insert(u);
            long long h = p.handle;
            std::wstring docRef = p.url;
            std::thread([u, h, docRef]() {
                FetchOptions ro = SubresourceOpts(docRef, u);
                FetchResult cf = Fetch(u, 4u << 20, nullptr, 0, &ro);
                std::wstring text = cf.ok && cf.status < 400 ? DecodeBody(cf.body, cf.contentType) : L"";
                PostPage(h, [u, text](Page& p) { p.cssCache[u] = text; p.cssPending.erase(u); RequestRestyle(p, 30); });
            }).detach();
        }
    }
    ScanImages(p);
}

// Resimler: Java indirir ve cozer, boyutu imageReady ile gelir
void QueueImage(Page& p, const std::wstring& u) {
    if (u.empty()) return;
    std::lock_guard<std::mutex> g(p.images.mu);
    if (p.images.map.count(u) || p.images.map.size() >= 800) return;
    std::wstring lu = ToLower(u.substr(0, std::min<size_t>(u.size(), 12)));
    if (!StartsWith(lu, L"data:") && !StartsWith(lu, L"http")) return;
    p.images.map[u].state = 0;
    p.imageQueue.push_back(u);
}

void PumpImages(Page& p) {
    while (p.imagesInFlight < 6 && !p.imageQueue.empty()) {
        std::wstring u = p.imageQueue.front();
        p.imageQueue.erase(p.imageQueue.begin());
        if (!StartsWith(ToLower(u.substr(0, 5)), L"data:") && !SubresourceAllowed(p, u)) {
            std::lock_guard<std::mutex> g(p.images.mu);
            p.images.map[u].state = 2;
            continue;
        }
        p.imagesInFlight++;
        android::RequestImage(p.handle, u, p.url);
    }
}

void ScanImages(Page& p) {
    if (!p.doc) return;
    std::vector<Node*> st{p.doc->root.get()};
    while (!st.empty()) {
        Node* n = st.back();
        st.pop_back();
        if (n->kind == Node::Elem) {
            bool known = n->id >= 0 && size_t(n->id) < p.styles.size();
            bool shown = known && p.styles[size_t(n->id)].display != Style::None;
            if (known && !shown) continue;
            if (shown) {
                const Style& s = p.styles[size_t(n->id)];
                if (s.bgImage) QueueImage(p, s.bgImage->url);
                if (s.mask) QueueImage(p, s.mask->url);
            }
            if (n->name == L"img" && shown) QueueImage(p, p.images.UrlOf(n));
            if (n->name == L"svg") continue;
        }
        for (auto& k : n->kids) st.push_back(k.get());
        if (n->shadow) st.push_back(n->shadow.get());
    }
    PumpImages(p);
}

void AfterJs(Page& p) {
    if (!p.rt) return;
    if (!p.rt->pendingNav.empty()) {
        std::wstring nav;
        nav.swap(p.rt->pendingNav);
        PageNavigateTo(p, ResolveUrl(p.base, nav));
        return;
    }
    if (p.rt->dirty) RequestRestyle(p, 50);
    if (p.doc && p.doc->title != p.title) { p.title = p.doc->title; PostTitle(p); }
}

Node* NodeById(Page& p, int id) {
    if (id < 0 || !p.doc) return nullptr;
    if (size_t(id) >= p.byId.size() || !p.byId[size_t(id)] || p.byId[size_t(id)]->id != id) {
        p.byId.assign(size_t(p.doc->count) + 1, nullptr);
        std::vector<Node*> st{p.doc->root.get()};
        while (!st.empty()) {
            Node* n = st.back();
            st.pop_back();
            if (n->id >= 0 && size_t(n->id) < p.byId.size()) p.byId[size_t(n->id)] = n;
            for (auto& k : n->kids) st.push_back(k.get());
            if (n->shadow) st.push_back(n->shadow.get());
        }
    }
    return size_t(id) < p.byId.size() ? p.byId[size_t(id)] : nullptr;
}

bool PageNodeRect(Page* p, const Node* n, double& x, double& y, double& w, double& h) {
    if (!p || !n || !p->layout) return false;
    std::unordered_set<int> ids;
    std::vector<const Node*> st{n};
    while (!st.empty() && ids.size() < 200000) {
        const Node* c = st.back();
        st.pop_back();
        ids.insert(c->id);
        for (auto& k : c->kids) st.push_back(k.get());
    }
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    // blok kutusu varsa dogrudan onu kullan (kenarlik kutusu; ici bos ya da dolgu dahil)
    for (const auto& d : p->layout->items)
        if (d.kind == DisplayItem::Box && d.node == n->id) { x = d.x; y = d.y - p->scrollY.load(); w = d.w; h = d.h; return true; }
    for (const auto& d : p->layout->items) {
        if (d.node < 0 || !ids.count(d.node) || d.kind == DisplayItem::Box) continue;
        x0 = std::min(x0, d.x); y0 = std::min(y0, d.y);
        x1 = std::max(x1, d.x + d.w); y1 = std::max(y1, d.y + d.h);
    }
    if (x1 < x0) return false;
    x = x0; y = y0 - p->scrollY.load(); w = x1 - x0; h = y1 - y0;
    return true;
}

// ---------------- Betikler ----------------
struct ScriptResult { Node* node; std::wstring url, text; bool ok; };

void OnScriptResult(Page& p, const ScriptResult& r) {
    if (!p.rt) return;
    if (r.ok) p.rt->RunScript(r.text, r.url, r.node);
    else PageLog(&p, 1, L"Betik yüklenemedi: " + r.url);
    if (!p.rt) return;
    p.rt->ScriptLoaded(r.node, r.ok);
    AfterJs(p);
}

void PageRequestScript(Page* p, Node* node, const std::wstring& url) {
    if (!p) return;
    long long h = p->handle;
    if (!SubresourceAllowed(*p, url)) {
        auto res = std::make_shared<ScriptResult>(ScriptResult{node, url, L"", false});
        p->Post([p, res]() { OnScriptResult(*p, *res); });
        return;
    }
    std::wstring docRef = p->url;
    std::thread([node, url, h, docRef]() {
        FetchOptions ro = SubresourceOpts(docRef, url);
        FetchResult f = Fetch(url, 48u << 20, nullptr, 0, &ro);
        bool good = f.ok && f.status < 400 && !f.truncated;
        auto res = std::make_shared<ScriptResult>(ScriptResult{node, url, good ? DecodeBody(f.body, f.contentType) : L"", good});
        PostPage(h, [res](Page& p) { OnScriptResult(p, *res); });
    }).detach();
}

// ---------------- Formlar ve tiklama ----------------
std::wstring FieldValue(Node* n) {
    if (n->dirtyValue) return n->value;
    if (n->name == L"textarea") return TextContent(n);
    if (n->name == L"select") {
        std::wstring v;
        bool first = true;
        std::vector<Node*> st{n};
        while (!st.empty()) {
            Node* c = st.back();
            st.pop_back();
            if (c->kind == Node::Elem && c->name == L"option") {
                std::wstring ov = c->Attr(L"value") ? *c->Attr(L"value") : Trim(TextContent(c));
                if (first) { v = ov; first = false; }
                if (c->Attr(L"selected")) return ov;
            }
            for (size_t i = c->kids.size(); i-- > 0;) st.push_back(c->kids[i].get());
        }
        return v;
    }
    return n->Attr(L"value") ? *n->Attr(L"value") : L"";
}
bool IsChecked(Node* n) { return n->dirtyChecked ? n->checked : n->Attr(L"checked") != nullptr; }
Node* FormOf(Node* n) {
    for (Node* p = n; p; p = p->parent) if (p->kind == Node::Elem && p->name == L"form") return p;
    return nullptr;
}

void PageSubmit(Page* p, Node* form, Node* submitter, bool fromScript) {
    if (!p || !form) return;
    if (!fromScript && p->rt) {
        if (!p->rt->DispatchSimple(form, L"submit", true)) { AfterJs(*p); return; }
        if (!p->rt->pendingNav.empty()) { AfterJs(*p); return; }
    }
    std::wstring action = form->Attr(L"action") && !Trim(*form->Attr(L"action")).empty() ? ResolveUrl(p->base, *form->Attr(L"action")) : p->url;
    if (submitter && submitter->Attr(L"formaction")) action = ResolveUrl(p->base, *submitter->Attr(L"formaction"));
    bool post = form->Attr(L"method") && ToLower(Trim(*form->Attr(L"method"))) == L"post";
    std::wstring q;
    auto add = [&](const std::wstring& k, const std::wstring& v) {
        if (!q.empty()) q += L'&';
        q += UrlEncodeComponent(k) + L"=" + UrlEncodeComponent(v);
    };
    std::vector<Node*> st{form};
    while (!st.empty()) {
        Node* n = st.back();
        st.pop_back();
        if (n->kind == Node::Elem && n != form && !n->Attr(L"disabled")) {
            auto* name = n->Attr(L"name");
            if (name && !name->empty()) {
                if (n->name == L"input") {
                    std::wstring t = n->Attr(L"type") ? ToLower(*n->Attr(L"type")) : L"text";
                    if (t == L"checkbox" || t == L"radio") { if (IsChecked(n)) add(*name, n->Attr(L"value") ? *n->Attr(L"value") : L"on"); }
                    else if (t == L"submit" || t == L"button" || t == L"reset" || t == L"image") { if (n == submitter) add(*name, FieldValue(n)); }
                    else if (t != L"file") add(*name, FieldValue(n));
                } else if (n->name == L"select" || n->name == L"textarea") add(*name, FieldValue(n));
                else if (n->name == L"button" && n == submitter) add(*name, FieldValue(n));
            }
        }
        for (size_t i = n->kids.size(); i-- > 0;) st.push_back(n->kids[i].get());
    }
    if (post) {
        PageNavigateTo(*p, action, L"POST", ToUtf8(q), L"application/x-www-form-urlencoded");
    } else {
        size_t qm = action.find(L'?');
        if (qm != std::wstring::npos) action = action.substr(0, qm);
        size_t hs = action.find(L'#');
        if (hs != std::wstring::npos) action = action.substr(0, hs);
        PageNavigateTo(*p, action + L"?" + q);
    }
}

void FocusField(Page& p, Node* c) {
    p.focused = c;
    bool area = c->name == L"textarea";
    std::wstring type = c->Attr(L"type") ? ToLower(*c->Attr(L"type")) : L"text";
    std::wstring value = FieldValue(c);
    std::wstring ph = c->Attr(L"placeholder") ? *c->Attr(L"placeholder") : L"";
    android::PageFocusInput(p.handle, value, area, type, ph);
}

void RefreshUpdatePage(Page& p, bool force);
void ReplaceInternal(Page& p, const std::wstring& html);
void DataAction(const std::wstring& lurl);
std::wstring BookmarksPage();
std::wstring HistoryPage();

void LinkHref(Page& p, const std::wstring& href) {
    std::wstring h = Trim(href);
    std::wstring lh = ToLower(h);
    if (p.internal && (StartsWith(lh, L"about:bookmarks?") || StartsWith(lh, L"about:history?"))) {   // silme/temizleme: yerinde, gecmise eklenmeden
        DataAction(lh);
        ReplaceInternal(p, StartsWith(lh, L"about:bookmarks") ? BookmarksPage() : HistoryPage());
        if (lh.find(L"cerezler") != std::wstring::npos) android::ShowToast(L"Çerezler ve oturumlar silindi");
        return;
    }
    if (p.updPage && StartsWith(lh, L"about:update?")) {   // eylem: sayfa yerinde guncellenir, gecmise eklenmez
        std::wstring query = lh.substr(13);
        if (query.find(L"restart") != std::wstring::npos) upd::Restart();
        upd::HandleQuery(query);
        RefreshUpdatePage(p, true);
        return;
    }
    if (StartsWith(lh, L"meros-yt-play:")) {
        std::wstring target;
        if (p.ytLite && YouTubeExternalTarget(h, target))
            android::OpenExternal(target);
        return;
    }
    if (h.empty() || h[0] == L'#' || StartsWith(lh, L"javascript:")) return;
    PageNavigateTo(p, ResolveUrl(p.base, h));
}

void PageClick(Page& p, float docX, float docY) {
    if (!p.layout) return;
    const PageLayout& L = *p.layout;
    const DisplayItem* hit = nullptr;
    // dokunma: parmak icin biraz genis isabet alani
    for (int pass = 0; pass < 2 && !hit; pass++) {
        float pad = pass == 0 ? 0.f : 8.f;
        for (size_t i = L.items.size(); i-- > 0;) {
            const DisplayItem& d = L.items[i];
            if (d.link < 0 && d.node < 0) continue;
            if (d.kind == DisplayItem::ClipPush || d.kind == DisplayItem::ClipPop || d.kind == DisplayItem::Box) continue;
            if (docX >= d.x - pad && docX <= d.x + d.w + pad && docY >= d.y - pad && docY <= d.y + std::max(d.h, 2.f) + pad) { hit = &d; break; }
        }
    }
    if (!hit) return;
    Node* n = NodeById(p, hit->node);
    if (!n) {
        if (hit->link >= 0 && size_t(hit->link) < L.links.size()) LinkHref(p, L.links[size_t(hit->link)]);
        return;
    }
    bool allowDefault = true;
    if (p.rt) {
        allowDefault = p.rt->DispatchClickAt(n, docX, docY - p.scrollY.load(), docX, docY);
        if (!p.rt->pendingNav.empty()) { AfterJs(p); return; }
    }
    if (allowDefault) {
        for (Node* c = n; c; c = c->parent ? c->parent : (c->kind == Node::Shadow ? c->host : nullptr)) {
            if (c->kind != Node::Elem) continue;
            const std::wstring& t = c->name;
            if (t == L"a" && c->Attr(L"href")) { p.focused = nullptr; LinkHref(p, *c->Attr(L"href")); return; }
            if (t == L"input") {
                std::wstring type = c->Attr(L"type") ? ToLower(*c->Attr(L"type")) : L"text";
                if (type == L"checkbox") { c->checked = !IsChecked(c); c->dirtyChecked = true; if (p.rt) p.rt->DispatchSimple(c, L"change", true); break; }
                if (type == L"radio") {
                    c->checked = true; c->dirtyChecked = true;
                    if (p.rt) p.rt->DispatchSimple(c, L"change", true);
                    break;
                }
                if (type == L"submit" || type == L"image") { PageSubmit(&p, FormOf(c), c, false); return; }
                if (type == L"button" || type == L"reset" || type == L"hidden") break;
                FocusField(p, c);
                if (p.rt) p.rt->DispatchSimple(c, L"focus", false);
                AfterJs(p);
                return;
            }
            if (t == L"textarea") { FocusField(p, c); AfterJs(p); return; }
            if (t == L"button") {
                std::wstring type = c->Attr(L"type") ? ToLower(*c->Attr(L"type")) : L"submit";
                if (type == L"submit" && FormOf(c)) { PageSubmit(&p, FormOf(c), c, false); return; }
                break;
            }
        }
        if (hit->link >= 0 && size_t(hit->link) < L.links.size()) { LinkHref(p, L.links[size_t(hit->link)]); return; }
    }
    if (p.rt) p.rt->dirty = true;
    AfterJs(p);
    p.layoutQueued = true;
}

void SetInputValue(Page& p, const std::wstring& value) {
    Node* n = p.focused;
    if (!n) return;
    n->value = value.substr(0, 100000);
    n->dirtyValue = true;
    p.layoutQueued = true;
    if (p.rt) { p.rt->DispatchSimple(n, L"input", true); AfterJs(p); }
}

void SubmitInput(Page& p) {
    Node* n = p.focused;
    if (!n) return;
    if (p.rt) {
        bool ok = p.rt->DispatchKey(n, L"keydown", L"Enter");
        p.rt->DispatchSimple(n, L"change", true);
        if (!ok || !p.rt->pendingNav.empty()) { AfterJs(p); return; }
    }
    if (Node* f = FormOf(n)) { p.focused = nullptr; PageSubmit(&p, f, nullptr, false); }
    else AfterJs(p);
}

// ---------------- Yukleme ----------------
struct Palette { const wchar_t *bg, *fg, *muted, *card, *line, *chip, *acc; };
Palette Pal() {
    if (g_dark) return {L"#0d0f14", L"#e8eaf0", L"#9aa1ad", L"#181b22", L"#262a33", L"#1f2a4d", L"#8ea6ff"};
    return {L"#f5f6fa", L"#171a21", L"#6b7280", L"#ffffff", L"#e4e7ee", L"#e8edff", L"#3550f0"};
}

std::wstring Themed(std::wstring css) {
    Palette p = Pal();
    const std::pair<const wchar_t*, const wchar_t*> map[] = {{L"$BG", p.bg}, {L"$FG", p.fg}, {L"$MU", p.muted}, {L"$CA", p.card},
                                                              {L"$LI", p.line}, {L"$CH", p.chip}, {L"$AC", p.acc}};
    for (auto& m : map) {
        size_t at;
        while ((at = css.find(m.first)) != std::wstring::npos) css.replace(at, 3, m.second);
    }
    return css;
}

std::wstring MessagePage(const std::wstring& title, const std::wstring& msg, const std::wstring& url) {
    return L"<html><head><meta name=viewport content='width=device-width'><title>" + HtmlEscape(title) + L"</title><style>" +
           Themed(L"body{margin:0;background:$BG;color:$FG;font-family:sans-serif}.w{padding:72px 24px 32px;text-align:center}"
                  L".ik{width:72px;height:72px;border-radius:36px;background:$CH;color:$AC;font-size:38px;font-weight:700;line-height:72px;margin:0 auto 22px}"
                  L"h1{font-size:22px;margin:0 0 10px}p{color:$MU;font-size:15px;line-height:22px;margin:0 0 22px}"
                  L".u{display:inline-block;background:$CA;border:1px solid $LI;border-radius:12px;padding:8px 12px;font-size:13px;color:$MU;word-wrap:break-word;max-width:90%}"
                  L".b{display:inline-block;margin-top:28px;background:$AC;color:$BG;border-radius:24px;padding:13px 28px;font-size:15px;font-weight:600;text-decoration:none}") +
           L"</style></head><body><div class=w><div class=ik>!</div><h1>" + HtmlEscape(title) + L"</h1><p>" + HtmlEscape(msg) +
           L"</p><div class=u>" + HtmlEscape(url) + L"</div><br><a class=b href=\"" + HtmlEscape(url) + L"\">Tekrar dene</a></div></body></html>";
}

long long _wtoll_safe(const std::wstring& s) { long long v = 0; for (wchar_t c : s) { if (c < L'0' || c > L'9') break; v = v * 10 + (c - L'0'); if (v > (1LL << 53)) break; } return v; }

// ---------------- Yer imleri + gecmis (uygulama klasorunde, duz metin) ----------------
struct SavedItem { std::wstring url, title; long long t = 0; };
std::mutex g_dataMu;
std::wstring g_dataDir;
std::vector<SavedItem> g_bookmarks, g_historyItems;
bool g_dataLoaded = false;

std::string DataPath(const char* name) { return ToUtf8(g_dataDir) + "/" + name; }

long long WallMs() {
    return (long long)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}

std::wstring Clean(const std::wstring& s) {   // sekme/satir sonu alan ayiricisi oldugu icin temizlenir
    std::wstring r;
    for (wchar_t c : s) r += (c == L'\t' || c == L'\n' || c == L'\r') ? L' ' : c;
    return r.substr(0, 2000);
}

void LoadList(const char* name, std::vector<SavedItem>& out) {
    out.clear();
    FILE* f = fopen(DataPath(name).c_str(), "rb");
    if (!f) return;
    std::string all;
    char buf[8192];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0 && all.size() < (8u << 20)) all.append(buf, n);
    fclose(f);
    std::wstring w = FromUtf8(reinterpret_cast<const uint8_t*>(all.data()), all.size());
    size_t p = 0;
    while (p < w.size()) {
        size_t e = w.find(L'\n', p);
        std::wstring line = w.substr(p, e == std::wstring::npos ? std::wstring::npos : e - p);
        p = e == std::wstring::npos ? w.size() : e + 1;
        size_t a = line.find(L'\t'), b = a == std::wstring::npos ? a : line.find(L'\t', a + 1);
        if (a == std::wstring::npos || b == std::wstring::npos) continue;
        SavedItem it;
        it.t = _wtoll_safe(line.substr(0, a));
        it.url = line.substr(a + 1, b - a - 1);
        it.title = line.substr(b + 1);
        if (!it.url.empty()) out.push_back(it);
    }
}

void SaveList(const char* name, const std::vector<SavedItem>& items) {
    if (g_dataDir.empty()) return;
    std::wstring w;
    for (auto& it : items) w += std::to_wstring(it.t) + L"\t" + Clean(it.url) + L"\t" + Clean(it.title) + L"\n";
    std::string tmp = DataPath(name) + ".tmp";
    FILE* f = fopen(tmp.c_str(), "wb");
    if (!f) return;
    std::string u = ToUtf8(w);
    fwrite(u.data(), 1, u.size(), f);
    fclose(f);
    rename(tmp.c_str(), DataPath(name).c_str());   // yarim yazilmis dosya kalmaz
}

void EnsureData() {
    if (g_dataLoaded || g_dataDir.empty()) return;
    g_dataLoaded = true;
    LoadList("yerimleri.txt", g_bookmarks);
    LoadList("gecmis.txt", g_historyItems);
}

bool Savable(const std::wstring& url) {
    std::wstring l = ToLower(url);
    return StartsWith(l, L"http://") || StartsWith(l, L"https://");
}

std::wstring DayLabel(long long ms) {
    time_t s = time_t(ms / 1000), now = time(nullptr);
    struct tm a, b;
    localtime_r(&s, &a);
    localtime_r(&now, &b);
    static const wchar_t* ay[] = {L"Ocak", L"Şubat", L"Mart", L"Nisan", L"Mayıs", L"Haziran", L"Temmuz", L"Ağustos", L"Eylül", L"Ekim", L"Kasım", L"Aralık"};
    if (a.tm_year == b.tm_year && a.tm_yday == b.tm_yday) return L"Bugün";
    if (a.tm_year == b.tm_year && a.tm_yday + 1 == b.tm_yday) return L"Dün";
    return std::to_wstring(a.tm_mday) + L" " + ay[a.tm_mon] + (a.tm_year == b.tm_year ? L"" : L" " + std::to_wstring(1900 + a.tm_year));
}

std::wstring ClockLabel(long long ms) {
    time_t s = time_t(ms / 1000);
    struct tm a;
    localtime_r(&s, &a);
    wchar_t buf[16];
    swprintf(buf, 16, L"%02d:%02d", a.tm_hour, a.tm_min);
    return buf;
}

const wchar_t* kListCss =
    L"body{margin:0;background:$BG;color:$FG;font-family:sans-serif}.w{padding:28px 16px 40px}"
    L"h1{font-size:24px;margin:0 0 4px}.alt{color:$MU;font-size:13px;margin:0 0 18px}"
    L".g{color:$MU;font-size:13px;font-weight:600;margin:20px 4px 8px}"
    L".kart{background:$CA;border:1px solid $LI;border-radius:18px;overflow:hidden}"
    L".s{display:flex;align-items:center;border-top:1px solid $LI;padding:0 6px 0 14px}.s:first-child{border-top:0}"
    L".s a.l{flex:1;min-width:0;display:block;padding:12px 0;text-decoration:none;color:$FG}"
    L".s b{display:block;font-size:15px;font-weight:600;white-space:nowrap;overflow:hidden;text-overflow:ellipsis}"
    L".s span{display:block;color:$MU;font-size:12px;margin-top:2px;white-space:nowrap;overflow:hidden;text-overflow:ellipsis}"
    L".s a.x{flex:none;width:40px;height:40px;line-height:40px;text-align:center;color:$MU;text-decoration:none;font-size:20px}"
    L".bos{color:$MU;text-align:center;padding:48px 16px;font-size:14px}"
    L".cip{display:inline-block;background:$CH;color:$AC;border-radius:999px;padding:9px 14px;font-size:13px;font-weight:600;margin:0 8px 8px 0;text-decoration:none}";

std::wstring HostLabel(const std::wstring& url) {
    Url u = ParseUrl(url);
    std::wstring h = u.ok ? u.host : url;
    if (StartsWith(h, L"www.")) h = h.substr(4);
    return h;
}

std::wstring BookmarksPage() {
    std::lock_guard<std::mutex> lk(g_dataMu);
    EnsureData();
    std::wstring h = L"<html><head><meta name=viewport content='width=device-width'><title>Yer imleri</title><style>" + Themed(kListCss) +
                     L"</style></head><body><div class=w><h1>Yer imleri</h1><p class=alt>Menü → ☆ Yer imine ekle ile kaydettiğin sayfalar. "
                     L"Bu telefonda saklanır, hiçbir yere gönderilmez.</p>";
    if (g_bookmarks.empty()) return h + L"<div class=kart><div class=bos>Henüz yer imi yok.</div></div></div></body></html>";
    h += L"<div class=kart>";
    for (size_t i = g_bookmarks.size(); i-- > 0;) {
        const SavedItem& b = g_bookmarks[i];
        std::wstring t = b.title.empty() ? HostLabel(b.url) : b.title;
        h += L"<div class=s><a class=l href='" + HtmlEscape(b.url) + L"'><b>" + HtmlEscape(t) + L"</b><span>" + HtmlEscape(HostLabel(b.url)) +
             L"</span></a><a class=x href='about:bookmarks?sil=" + std::to_wstring(b.t) + L"'>×</a></div>";
    }
    return h + L"</div></div></body></html>";
}

std::wstring HistoryPage() {
    std::lock_guard<std::mutex> lk(g_dataMu);
    EnsureData();
    std::wstring h = L"<html><head><meta name=viewport content='width=device-width'><title>Geçmiş</title><style>" + Themed(kListCss) +
                     L"</style></head><body><div class=w><h1>Geçmiş</h1><p class=alt>Son 500 sayfa. Yalnızca bu telefonda saklanır.</p>"
                     L"<a class=cip href='about:history?temizle'>Geçmişi temizle</a><a class=cip href='about:history?cerezler'>Çerezleri ve oturumları sil</a>";
    if (g_historyItems.empty()) return h + L"<div class=kart><div class=bos>Geçmiş boş.</div></div></div></body></html>";
    std::wstring day;
    bool open = false;
    for (size_t i = g_historyItems.size(); i-- > 0;) {
        const SavedItem& it = g_historyItems[i];
        std::wstring d = DayLabel(it.t);
        if (d != day) {
            if (open) h += L"</div>";
            h += L"<div class=g>" + d + L"</div><div class=kart>";
            day = d;
            open = true;
        }
        std::wstring t = it.title.empty() ? HostLabel(it.url) : it.title;
        h += L"<div class=s><a class=l href='" + HtmlEscape(it.url) + L"'><b>" + HtmlEscape(t) + L"</b><span>" + ClockLabel(it.t) + L" · " +
             HtmlEscape(HostLabel(it.url)) + L"</span></a><a class=x href='about:history?sil=" + std::to_wstring(it.t) + L"'>×</a></div>";
    }
    if (open) h += L"</div>";
    return h + L"</div></body></html>";
}

// about:bookmarks?sil=<zaman> / about:history?sil=<zaman> | temizle | cerezler
void DataAction(const std::wstring& lurl) {
    size_t q = lurl.find(L'?');
    if (q == std::wstring::npos) return;
    std::wstring query = lurl.substr(q + 1);
    bool bm = StartsWith(lurl, L"about:bookmarks");
    std::lock_guard<std::mutex> lk(g_dataMu);
    EnsureData();
    if (StartsWith(query, L"sil=")) {
        long long t = _wtoll_safe(query.substr(4));
        auto& v = bm ? g_bookmarks : g_historyItems;
        v.erase(std::remove_if(v.begin(), v.end(), [t](const SavedItem& s) { return s.t == t; }), v.end());
        SaveList(bm ? "yerimleri.txt" : "gecmis.txt", v);
    } else if (!bm && query == L"temizle") {
        g_historyItems.clear();
        SaveList("gecmis.txt", g_historyItems);
    } else if (!bm && query == L"cerezler") {
        android::ClearCookies();
    }
}

std::wstring HomePage() {
    struct Tile { const wchar_t *name, *letter, *color, *url; };
    static const Tile tiles[] = {
        {L"YouTube", L"Y", L"#ff2741", L"https://www.youtube.com/"},
        {L"Vikipedi", L"V", L"#4b5563", L"https://tr.m.wikipedia.org/"},
        {L"DuckDuckGo", L"D", L"#de5833", L"https://html.duckduckgo.com/html/"},
        {L"GitHub", L"G", L"#24292f", L"https://github.com/"},
        {L"Ekşi Sözlük", L"E", L"#5aa02c", L"https://eksisozluk.com/"},
        {L"BBC Türkçe", L"B", L"#b80000", L"https://www.bbc.com/turkce"},
        {L"Hacker News", L"H", L"#ff6600", L"https://news.ycombinator.com/"},
        {L"Stack Overflow", L"S", L"#f48024", L"https://stackoverflow.com/"},
    };
    std::wstring h = L"<html><head><meta name=viewport content='width=device-width'><title>Yeni sekme</title><style>" +
        Themed(L"body{margin:0;background:$BG;color:$FG;font-family:sans-serif}.w{padding:64px 18px 36px}"
               L".logo{width:68px;height:68px;border-radius:22px;background:linear-gradient(135deg,#2856ff,#7c3aed);margin:0 auto 16px;"
               L"box-shadow:0 10px 28px rgba(60,70,240,.35);color:#fff;font-size:40px;font-weight:700;text-align:center;line-height:62px}"
               L"h1{text-align:center;font-size:25px;font-weight:700;margin:0}"
               L".alt{text-align:center;color:$MU;font-size:14px;margin:6px 0 30px}"
               L".ara{display:block;background:$CA;border:1px solid $LI;border-radius:28px;padding:16px 22px;color:$MU;font-size:16px;"
               L"text-decoration:none;box-shadow:0 4px 16px rgba(0,0,0,.06);margin:0 0 34px}"
               L".kis{display:flex;flex-wrap:wrap}"
               L".k{display:block;width:25%;text-align:center;margin:0 0 20px;color:$FG;font-size:12px;text-decoration:none;white-space:nowrap;overflow:hidden;text-overflow:ellipsis}"
               L".i{display:block;width:54px;height:54px;border-radius:18px;margin:0 auto 8px;color:#fff;font-size:22px;font-weight:700;line-height:54px;text-align:center}"
               L".kart{background:$CA;border:1px solid $LI;border-radius:22px;padding:18px;margin-top:12px}"
               L".kart b{display:block;font-size:16px;margin-bottom:4px}.kart p{color:$MU;font-size:13px;margin:0 0 10px}"
               L".cip{display:inline-block;background:$CH;color:$AC;border-radius:999px;padding:7px 12px;font-size:12px;font-weight:600;margin:6px 6px 0 0}"
               L".alt2{text-align:center;color:$MU;font-size:12px;margin-top:28px}") +
        L"</style></head><body><div class=w><div class=logo>m</div><h1>merOS Shield</h1><p class=alt>Hafif. Hızlı. Kendi motoru.</p>"
        L"<a class=ara href='meros:ara'>Ara ya da adres yaz</a><div class=kis>";
    for (const Tile& t : tiles)
        h += std::wstring(L"<a class=k href='") + t.url + L"'><span class=i style='background:" + t.color + L"'>" + t.letter + L"</span>" + t.name + L"</a>";
    {   // yer imleri: son eklenen 8 tanesi kisayol olarak
        std::lock_guard<std::mutex> lk(g_dataMu);
        EnsureData();
        if (!g_bookmarks.empty()) {
            static const wchar_t* renk[] = {L"#2856ff", L"#7c3aed", L"#0f9d8a", L"#e11d74", L"#f59e0b", L"#0ea5e9", L"#16a34a", L"#6b7280"};
            h += L"</div><p class=alt style='text-align:left;margin:6px 4px 14px'>Yer imleri · <a style='color:inherit' href='about:bookmarks'>Tümü</a></p><div class=kis>";
            int n = 0;
            for (size_t i = g_bookmarks.size(); i-- > 0 && n < 8; n++) {
                const SavedItem& b = g_bookmarks[i];
                std::wstring name = b.title.empty() ? HostLabel(b.url) : b.title, host = HostLabel(b.url);
                std::wstring letter = host.empty() ? L"•" : std::wstring(1, towupper(host[0]));
                h += L"<a class=k href='" + HtmlEscape(b.url) + L"'><span class=i style='background:" + renk[(host.size() + i) % 8] + L"'>" +
                     HtmlEscape(letter) + L"</span>" + HtmlEscape(name) + L"</a>";
            }
        }
    }
    h += L"</div><div class=kart><b>Koruma açık</b><p>Bu sayfa merOS Shield'ın kendi motoruyla çizildi.</p>"
         L"<span class=cip>İzleyici engelleme</span><span class=cip>İlk taraf çerezler</span><span class=cip>Hafif YouTube</span></div>"
         L"<p class=alt2>MerEngine + merJS · " + std::wstring(kAppVersion) + L"</p></div></body></html>";
    return h;
}

struct LoadReq {
    std::wstring url, method = L"GET", ctype;
    std::string body;
};

bool LoadPage(Page* p, const LoadReq& req) {
    std::wstring html;
    Url u = ParseUrl(req.url);
    if (u.ok && u.scheme == L"about") {
        std::wstring lu = ToLower(req.url);
        if (StartsWith(lu, L"about:update") || StartsWith(lu, L"about:guncelle")) {
            size_t q = lu.find(L'?');
            std::wstring query = q == std::wstring::npos ? L"" : lu.substr(q + 1);
            if (query.find(L"restart") != std::wstring::npos) upd::Restart();
            upd::HandleQuery(query);
            html = upd::PageHtml(true, true);
            p->updPage = true;
            p->updHtml = html;
            p->updDue = NowMs() + 700;
        } else if (StartsWith(lu, L"about:bookmarks") || StartsWith(lu, L"about:history")) {
            DataAction(lu);
            html = StartsWith(lu, L"about:bookmarks") ? BookmarksPage() : HistoryPage();
        } else html = HomePage();
        p->internal = true;
    } else {
        FetchOptions opt;
        opt.cookies = true;
        opt.method = req.method;
        opt.body = req.body;
        opt.contentType = req.ctype;
        bool youtube = IsYouTubeUrl(req.url) && g_ytLite;
        if (youtube) {
            opt.cookies = false;
            opt.userAgent = L"Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/130.0.0.0 Safari/537.36 merOSShield/0.3";
            opt.extraHeaders += L"Cookie: SOCS=CAI\r\n";
        }
        FetchResult f = Fetch(req.url, 24u << 20, nullptr, 0, &opt);
        if (p->quit) return false;
        if (!f.ok) {
            p->internal = true;
            html = MessagePage(L"Sayfa yüklenemedi", NetErrorText(f.error), req.url);
        } else {
            std::wstring ct = ToLower(f.contentType);
            html = DecodeBody(f.body, f.contentType);
            if (!ct.empty() && ct.find(L"html") == std::wstring::npos) {
                if (StartsWith(ct, L"image/"))
                    html = L"<html><body style='margin:0;background:#111;text-align:center'><img src=\"" + HtmlEscape(f.finalUrl) + L"\" style='max-width:100%'></body></html>";
                else
                    html = L"<html><body><pre style='white-space:pre-wrap'>" + HtmlEscape(html) + L"</pre></body></html>";
            }
            p->url = f.finalUrl;
            p->base = f.finalUrl;
            if (youtube && IsYouTubeUrl(f.finalUrl)) {
                std::wstring yt;
                if (BuildYouTubePage(html, f.finalUrl, true, yt)) {
                    // mobil: genis masaustu duzeni yerine dar ekran icin ek CSS
                    size_t he = yt.find(L"</head>");
                    if (he != std::wstring::npos)
                        yt.insert(he, L"<style>.izle{display:block}.sag{width:auto}.kap{padding:10px}.ust{padding:8px 10px;gap:8px}.rozet{display:none}"
                                      L".izgara{grid-template-columns:1fr;gap:18px}.oneri .kapak{flex:0 0 150px;width:150px}</style>");
                    html.swap(yt);
                    p->ytLite = true;
                }
            }
        }
    }
    p->doc = ParseHTML(html);
    Document& doc = *p->doc;
    if (!doc.baseHref.empty() && !p->internal) {
        Url bu = ParseUrl(ResolveUrl(p->base, doc.baseHref));
        if (bu.ok && (bu.scheme == L"https" || bu.scheme == L"http")) p->base = bu.ToString();
    }
    Url pu = ParseUrl(p->url);
    p->secure = pu.ok && pu.scheme == L"https";
    p->images.base = p->base;
    p->js = !p->internal;

    std::vector<Node*> scripts;
    std::vector<std::wstring> scriptUrls;
    {
        std::vector<Node*> st{doc.root.get()};
        while (!st.empty()) {
            Node* n = st.back();
            st.pop_back();
            if (n->kind == Node::Elem && n->name == L"script") {
                std::wstring type = n->Attr(L"type") ? ToLower(Trim(*n->Attr(L"type"))) : L"";
                if (type.empty() || type == L"text/javascript" || type == L"application/javascript" || type == L"module") {
                    scripts.push_back(n);
                    scriptUrls.push_back(n->Attr(L"src") ? ResolveUrl(p->base, *n->Attr(L"src")) : L"");
                }
                continue;
            }
            for (size_t i = n->kids.size(); i-- > 0;) st.push_back(n->kids[i].get());
        }
    }
    std::vector<std::wstring> scriptText(scripts.size());
    std::vector<char> scriptOk(scripts.size(), 0);
    std::vector<std::wstring> cssMissing;
    { StyleSheet tmp; BuildSheet(*p, tmp, &cssMissing, p->viewW, p->viewH); }
    if (!p->internal) {
        std::vector<std::thread> th;
        std::wstring docRef = p->url;
        std::vector<std::wstring> cssText(cssMissing.size());
        for (size_t i = 0; i < cssMissing.size(); i++) {
            if (!SubresourceAllowed(*p, cssMissing[i])) continue;
            th.emplace_back([&cssText, &cssMissing, &docRef, i]() {
                FetchOptions ro = SubresourceOpts(docRef, cssMissing[i]);
                FetchResult cf = Fetch(cssMissing[i], 4u << 20, nullptr, 0, &ro);
                if (cf.ok && cf.status < 400) cssText[i] = DecodeBody(cf.body, cf.contentType);
            });
        }
        if (p->js) {
            size_t ext = 0;
            for (size_t i = 0; i < scripts.size(); i++) {
                if (scriptUrls[i].empty()) continue;
                if (!SubresourceAllowed(*p, scriptUrls[i]) || ++ext > 48) continue;
                th.emplace_back([&scriptText, &scriptOk, &scriptUrls, &docRef, i]() {
                    FetchOptions ro = SubresourceOpts(docRef, scriptUrls[i]);
                    FetchResult sf = Fetch(scriptUrls[i], 48u << 20, nullptr, 0, &ro);
                    if (sf.ok && sf.status < 400 && !sf.truncated) { scriptText[i] = DecodeBody(sf.body, sf.contentType); scriptOk[i] = 1; }
                });
            }
        }
        for (auto& t : th) t.join();
        if (p->quit) return false;
        for (size_t i = 0; i < cssMissing.size(); i++) p->cssCache[cssMissing[i]] = cssText[i];
    }
    if (p->js) {
        p->rt.reset(new js::Runtime());
        p->rt->stackLimit = 6u * 1024 * 1024;
        p->rt->extInterrupt = &p->interrupt;
        p->rt->stepBudget = 600000000ull;
        p->rt->AttachDocument(p->doc.get(), &p->host);
        for (size_t i = 0; i < scripts.size(); i++) {
            Node* s = scripts[i];
            s->attrs.emplace_back(L"data-merjs-ran", L"1");
            std::wstring type = s->Attr(L"type") ? ToLower(Trim(*s->Attr(L"type"))) : L"";
            bool isMod = type == L"module";
            std::wstring name = scriptUrls[i].empty() ? p->base : scriptUrls[i];
            if (!scriptUrls[i].empty() && scriptOk[i] != 1) continue;
            const std::wstring& text = scriptUrls[i].empty() ? TextContent(s) : scriptText[i];
            if (isMod) p->rt->RunModule(scriptUrls[i].empty() ? TextContent(s) : text, name, s);
            else p->rt->RunScript(scriptUrls[i].empty() ? TextContent(s) : text, name, s);
            if (p->quit) return false;
            if (!p->rt->pendingNav.empty()) break;
        }
    }
    StyleSheet sheet;
    BuildSheet(*p, sheet, nullptr, p->viewW, p->viewH);
    p->styles = ComputeStyles(doc, sheet, MakeCtx(*p, p->viewW, p->viewH));
    p->styleW = p->viewW;
    p->title = doc.title;
    return !p->quit;
}

// ic sayfanin belgesini yerinde degistir (gecmise eklenmez)
void ReplaceInternal(Page& p, const std::wstring& html) {
    p.doc = ParseHTML(html);
    p.focused = nullptr;
    p.title = p.doc->title;
    Restyle(p, false);
    DoLayout(p);
}

// about:update: durum (denetleniyor / %ilerleme / hazir) degistikce belgeyi yeniden kur
void RefreshUpdatePage(Page& p, bool force) {
    p.updDue = NowMs() + (upd::IsLive() ? 500 : 1500);
    std::wstring html = upd::PageHtml(true, true);
    if (!force && html == p.updHtml) return;
    p.updHtml = html;
    p.doc = ParseHTML(html);
    p.focused = nullptr;
    p.title = p.doc->title;
    Restyle(p, false);
    DoLayout(p);
}

void RunTask(Page& p, const std::function<void()>& f) {
    try { f(); } catch (...) { PageLog(&p, 2, L"Beklenmeyen hata"); }
}

void PageThread(std::shared_ptr<Page> sp, LoadReq req) {
    Page& p = *sp;
    RunTask(p, [&]() {
        if (!LoadPage(&p, req)) return;
        PostTitle(p);
        android::PageUrl(p.handle, p.url);
        DoLayout(p);
        ScanImages(p);
        if (p.rt) {
            p.rt->FireLoadEvents();
            if (p.rt->dirty) Restyle(p, true);
            AfterJs(p);
        }
    });
    while (!p.quit) {
        double wait = -1;
        if (p.rt) {
            double due = p.rt->NextTimerDue();
            if (due >= 0) wait = std::max(4.0, due - p.rt->Now());
        }
        if (p.styleQueued) {
            double w2 = std::max(0.0, p.styleDue - NowMs());
            wait = wait < 0 ? w2 : std::min(wait, w2);
        }
        if (p.updPage) {
            double w3 = std::max(0.0, p.updDue - NowMs());
            wait = wait < 0 ? w3 : std::min(wait, w3);
        }
        if (p.layoutQueued) wait = 0;
        std::deque<std::function<void()>> tasks;
        {
            std::unique_lock<std::mutex> lk(p.qmu);
            if (p.q.empty() && !p.quit && wait != 0) {
                if (wait < 0) p.qcv.wait(lk);
                else p.qcv.wait_for(lk, std::chrono::milliseconds((long long)std::ceil(wait)));
            }
            tasks.swap(p.q);
        }
        for (auto& t : tasks) { if (p.quit) break; RunTask(p, t); }
        if (p.quit) break;
        if (p.rt) {
            double due = p.rt->NextTimerDue();
            if (due >= 0 && due <= p.rt->Now()) RunTask(p, [&p]() { p.rt->RunDueTimers(p.rt->Now()); AfterJs(p); });
        }
        if (p.styleQueued && NowMs() >= p.styleDue) RunTask(p, [&p]() { Restyle(p, true); });
        if (p.layoutQueued) RunTask(p, [&p]() { DoLayout(p); });
        if (p.updPage && NowMs() >= p.updDue) RunTask(p, [&p]() { RefreshUpdatePage(p, false); });
    }
    // temizlik bu is parcaciginda
    p.rt.reset();
    p.doc.reset();
    p.layout.reset();
}

} // namespace

// ---------------- Arayuzun kullandigi giris noktalari ----------------
namespace mer {
namespace engine {

void SetDark(bool dark) { g_dark = dark; }

// ---- yer imleri / gecmis (arayuz is parcacigindan cagrilir) ----
void SetDataDir(const std::wstring& dir) {
    std::lock_guard<std::mutex> lk(g_dataMu);
    g_dataDir = dir;
}

void HistoryAdd(const std::wstring& url, const std::wstring& title) {
    if (!Savable(url)) return;
    std::lock_guard<std::mutex> lk(g_dataMu);
    EnsureData();
    long long now = WallMs();
    if (!g_historyItems.empty() && g_historyItems.back().url == url) {   // ayni sayfa: basligi guncelle
        if (!title.empty()) g_historyItems.back().title = title;
    } else {
        SavedItem it;
        it.url = url; it.title = title; it.t = std::max(now, g_historyItems.empty() ? 0LL : g_historyItems.back().t + 1);
        g_historyItems.push_back(it);
        if (g_historyItems.size() > 500) g_historyItems.erase(g_historyItems.begin(), g_historyItems.begin() + (g_historyItems.size() - 500));
    }
    SaveList("gecmis.txt", g_historyItems);
}

bool IsBookmarked(const std::wstring& url) {
    std::lock_guard<std::mutex> lk(g_dataMu);
    EnsureData();
    for (auto& b : g_bookmarks) if (b.url == url) return true;
    return false;
}

bool BookmarkToggle(const std::wstring& url, const std::wstring& title) {
    if (!Savable(url)) return false;
    std::lock_guard<std::mutex> lk(g_dataMu);
    EnsureData();
    for (size_t i = 0; i < g_bookmarks.size(); i++)
        if (g_bookmarks[i].url == url) { g_bookmarks.erase(g_bookmarks.begin() + long(i)); SaveList("yerimleri.txt", g_bookmarks); return false; }
    SavedItem it;
    it.url = url; it.title = title; it.t = std::max(WallMs(), g_bookmarks.empty() ? 0LL : g_bookmarks.back().t + 1);
    g_bookmarks.push_back(it);
    SaveList("yerimleri.txt", g_bookmarks);
    return true;
}

long long OpenPage(const std::wstring& url, const std::wstring& method, const std::string& body, const std::wstring& ctype, float vw, float vh) {
    auto p = std::make_shared<Page>();
    p->handle = g_nextHandle++;
    p->host.page = p.get();
    LoadReq req;
    req.url = url;
    req.method = method.empty() ? L"GET" : method;
    req.body = body;
    req.ctype = ctype;
    p->url = p->base = url;
    p->viewW = vw;
    p->viewH = vh;
    {
        std::lock_guard<std::mutex> g(g_pagesMu);
        g_pages[p->handle] = p;
    }
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 16u * 1024 * 1024);   // JS ozyinelemesi icin genis yigin
    auto* arg = new std::pair<std::shared_ptr<Page>, LoadReq>(p, req);
    pthread_t th;
    if (pthread_create(&th, &attr, [](void* a) -> void* {
            std::unique_ptr<std::pair<std::shared_ptr<Page>, LoadReq>> x(static_cast<std::pair<std::shared_ptr<Page>, LoadReq>*>(a));
            PageThread(x->first, x->second);
            return nullptr;
        }, arg) == 0) pthread_detach(th);
    else delete arg;
    pthread_attr_destroy(&attr);
    return p->handle;
}

void ClosePage(long long h) {
    std::shared_ptr<Page> p;
    {
        std::lock_guard<std::mutex> g(g_pagesMu);
        auto it = g_pages.find(h);
        if (it == g_pages.end()) return;
        p = it->second;
        g_pages.erase(it);
    }
    p->interrupt = true;
    { std::lock_guard<std::mutex> g(p->qmu); p->quit = true; p->q.clear(); }
    p->qcv.notify_all();
}

void Viewport(long long h, float w, float vh) {
    auto p = FindPage(h);
    if (!p) return;
    p->viewW = w;
    p->viewH = vh;
    Page* raw = p.get();
    p->Post([raw]() { raw->layoutQueued = true; if (std::fabs(raw->viewW - raw->styleW) > 1.f) RequestRestyle(*raw, 100); });
}

void Scroll(long long h, float y) { if (auto p = FindPage(h)) p->scrollY = y; }
void Tap(long long h, float x, float y) { PostPage(h, [x, y](Page& p) { PageClick(p, x, y); }); }
void InputValue(long long h, const std::wstring& v) { PostPage(h, [v](Page& p) { SetInputValue(p, v); }); }
void InputSubmit(long long h) { PostPage(h, [](Page& p) { SubmitInput(p); }); }

void ImageReady(long long h, const std::wstring& u, int w, int ih, bool ok) {
    PostPage(h, [u, w, ih, ok](Page& p) {
        p.imagesInFlight = std::max(0, p.imagesInFlight - 1);
        {
            std::lock_guard<std::mutex> g(p.images.mu);
            ImgEntry& e = p.images.map[u];
            e.state = ok ? 1 : 2;
            e.w = float(w);
            e.h = float(ih);
        }
        PumpImages(p);
        if (ok) RequestRestyle(p, p.imagesInFlight ? 150 : 40);
    });
}

} // namespace engine
} // namespace mer
