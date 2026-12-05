// merOS Shield Browser - kendi motoru (MerEngine + merJS) ile güvenlik ve hız odaklı tarayıcı
// Pencere, adres cubugu, gecmis, gezinme, sekme is parcaciklari, formlar ve guvenlik politikalari burada.
// Yalitim: her sekmenin DOM'u, merJS'i ve yerlesimi kendi is parcaciginda calisir; arayuz hicbir zaman
// bir sekmeyi beklemez (donan sekme yalnizca kendisini dondurur).
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <objbase.h>
#include <winhttp.h>
#include <algorithm>
#include <cmath>
#include <cwctype>
#include <cstring>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <exception>
#include <functional>
#include <map>
#include <mutex>
#include <memory>
#include <set>
#include <string>
#include <thread>
#include <unordered_set>
#include <vector>
#include "blocklist.h"
#include "css.h"
#include "dom.h"
#include "images.h"
#include "js/js.h"
#include "net.h"
#include "style.h"
#include "url.h"
#include "util.h"
#include "svg.h"
#include "youtube.h"
#include "updater.h"
#include "version.h"
#include <shellapi.h>
#include <dwmapi.h>
#pragma comment(lib, "dwmapi.lib")
#include <dbghelp.h>
#pragma comment(lib, "dbghelp.lib")
#pragma comment(lib, "advapi32.lib")
#include <psapi.h>
#include "view.h"
#include "i18n.h"

#pragma comment(linker, "\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

using namespace mer;


namespace {

const wchar_t* kAppName = L"merOS Shield";
const UINT WM_APP_UI = WM_APP + 1;      // sekme is parcaciklarindan arayuz gorevleri (kuyruk)
const UINT WM_APP_VIDEO = WM_APP + 5;   // oynatici is parcacigindan yeni video karesi

// Video kareleri: oynatici is parcaciklari en son kareyi buraya birakir, arayuz tek mesajla toplar
// (kareler birikmez; arayuz yavassa ara kareler atlanir).
struct VideoMail { int w = 0, h = 0; std::shared_ptr<std::vector<uint8_t>> px; };
std::mutex g_vmMu;
std::map<std::pair<int, std::wstring>, VideoMail> g_vmLatest;
std::atomic<bool> g_vmPosted{false};
enum { ID_BACK = 101, ID_FWD, ID_RELOAD, ID_HOME, ID_ADDR, ID_SEC, ID_STATUS, ID_JS, ID_CONSOLE,
       ID_FIND_EDIT, ID_FIND_INFO, ID_FIND_PREV, ID_FIND_NEXT, ID_FIND_CLOSE,
       ID_HANG_TEXT, ID_HANG_WAIT, ID_HANG_STOP };
// sag tik menusu komutlari
enum { CM_OPEN_TAB = 1, CM_OPEN_BG, CM_COPY_LINK, CM_COPY, CM_SEARCH, CM_BACK, CM_FWD, CM_RELOAD, CM_SELECT_ALL,
       CM_FIND, CM_SOURCE, CM_SHOT, CM_CONSOLE, CM_NEW_TAB };
enum { T_REFRESH = 3, T_SNAPSHOT = 4, T_REPAINT = 5, T_WATCHDOG = 6 };

const size_t kMaxPage = 24u * 1024 * 1024, kMaxCss = 4u * 1024 * 1024, kMaxScript = 48u * 1024 * 1024, kMaxImage = 12u * 1024 * 1024;
const ULONGLONG kHangMs = 5000;   // bir sekme gorevi bu kadar surerse "yanit vermiyor" sayilir

HINSTANCE g_inst;
HWND g_frame, g_back, g_fwd, g_reload, g_home, g_addr, g_sec, g_status, g_js, g_console, g_consoleBtn;
bool g_hasFluentFont = false;
RECT g_urlPillRect{};
bool g_addrFocused = false; HBRUSH g_brUrlBg = CreateSolidBrush(RGB(28, 27, 34));
HBRUSH g_brNavBg = CreateSolidBrush(RGB(43, 42, 51));
HBRUSH g_brStatusBg = CreateSolidBrush(RGB(28, 27, 34));
HBRUSH g_brConBg = CreateSolidBrush(RGB(20, 19, 26));
HWND g_tabsWnd, g_findEdit, g_findInfo, g_findPrev, g_findNext, g_findClose;
HWND g_hangText, g_hangWait, g_hangStop;
bool g_findVisible = false;
bool g_hangVisible = false;
// Arayuz metni: Turkce / Ingilizce
inline const wchar_t* T(const wchar_t* tr, const wchar_t* en) { return i18n::GetCurrentLanguage() == i18n::Language::Turkish ? tr : en; }
HFONT g_uiFont, g_symFont, g_monoFont;
PageView g_view;
std::shared_ptr<DWriteMeasurer> g_measurer;   // tum sekmelerin yerlesimi icin ortak metin olcer (kilitli)

std::atomic<int> g_navId{0};          // benzersiz gezinme kimligi sayaci (iptal sekme bazli)
std::set<std::wstring> g_httpAllowed;   // kullanicinin bu oturumda HTTP'ye izin verdigi sunucular
bool g_jsEnabled = true;
std::atomic<bool> g_ytLiteMode{false};   // false: YouTube kendi arayuzuyle; true: hafif merOS YouTube gorunumu (about:youtube-lite)
std::atomic<bool> g_consoleVisible{false};
std::wstring g_hoverText;
std::wstring g_snapshotPath;   // --snapshot ile: sayfa yuklenince PNG kaydet ve cik
std::wstring g_logPath;        // --log ile: kapanirken gecerli sayfanin konsolunu dosyaya yaz
UINT g_snapshotWait = 4000;    // --wait <ms>

enum NavMode { NavPush, NavHistory, NavReload };

// Buyuk yiginla is parcacigi (JS ozyinelemesi icin 64 MB ayrilmis yigin)
void RunThread(std::function<void()> fn) {
    auto* heap = new std::function<void()>(std::move(fn));
    HANDLE h = CreateThread(nullptr, 64u * 1024 * 1024, [](LPVOID p) -> DWORD {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        std::unique_ptr<std::function<void()>> f(static_cast<std::function<void()>*>(p));
        try { (*f)(); } catch (...) {}
        CoUninitialize();
        return 0;
    }, heap, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
    if (h) CloseHandle(h);
    else delete heap;
}

// ---------------- Arayuz gorev kuyrugu ----------------
// Sekme is parcaciklari arayuze asla dogrudan dokunmaz (pencereler, sekme listesi, gorunum):
// isteklerini bu kuyruga birakir, arayuz is parcacigi WM_APP_UI ile hepsini sirayla calistirir.
// Arayuz ise hicbir zaman bir sekmeyi beklemez; bu yuzden donan bir sekme pencereyi donduramaz.
std::mutex g_uiMu;
std::vector<std::function<void()>> g_uiQ;
std::atomic<bool> g_uiPosted{false};
std::atomic<bool> g_shuttingDown{false};

void PostUi(std::function<void()> f) {
    if (g_shuttingDown) return;
    {
        std::lock_guard<std::mutex> g(g_uiMu);
        g_uiQ.push_back(std::move(f));
    }
    if (!g_uiPosted.exchange(true)) PostMessageW(g_frame, WM_APP_UI, 0, 0);
}

void DrainUi() {
    g_uiPosted = false;
    std::vector<std::function<void()>> q;
    {
        std::lock_guard<std::mutex> g(g_uiMu);
        q.swap(g_uiQ);
    }
    for (auto& f : q) {
        try { f(); } catch (...) {}
    }
}

// Yerel gelistirme sunuculari (localhost) HTTPS'e yukseltilmez (tarayicilarda oldugu gibi guvenli baglam sayilir)
bool IsLoopbackHost(const std::wstring& h) {
    return h == L"localhost" || h == L"127.0.0.1" || h == L"[::1]" || h == L"::1" || EndsWith(h, L".localhost");
}

// fileDir: sayfa yerel dosyaysa klasorunun adresi ("file:///C:/a/"); yerel sayfalar yalnizca
// kendi klasorlerindeki (ve alt klasorlerdeki) dosyalari yukleyebilir. Web sayfalari hicbir zaman.
bool SubresourceAllowed(const std::wstring& url, bool pageSecure, bool& blocked, const std::wstring& fileDir = L"", bool pageLocal = true) {
    blocked = false;
    Url u = ParseUrl(url);
    if (u.ok && u.scheme == L"file") {
        if (fileDir.empty()) return false;
        if (u.path.find(L"/../") != std::wstring::npos || EndsWith(u.path, L"/..")) return false;
        return StartsWith(ToLower(u.ToString()), ToLower(fileDir));
    }
    if (!u.ok || (u.scheme != L"https" && u.scheme != L"http")) return false;
    if (pageSecure && u.scheme == L"http" && !IsLoopbackHost(u.host)) return false;      // karisik icerik engeli
    if (!pageLocal && IsPrivateOrLocalHost(u.host)) { blocked = true; return false; }    // SSRF / ozel ag erisimi engeli
    if (IsBlockedHost(u.host)) { blocked = true; return false; } // izleyici / reklam
    return true;
}

// ---------------- Sayfa durumu ve JS ana bilgisayari ----------------

struct PageState;
using PagePtr = std::shared_ptr<PageState>;
void PageLog(PageState* p, int level, const std::wstring& msg);
bool PageNodeRect(PageState* p, const Node* n, double& x, double& y, double& w, double& h);
void PageRequestScript(PageState* p, Node* node, const std::wstring& url);
void PageSubmit(PageState* p, Node* form, Node* submitter, bool fromScript);
void PageSetUrl(PageState* p, const std::wstring& url);
void GoBack();
void GoForward();

struct PageHost : js::Host {
    PageState* page = nullptr;
    void Log(int level, const std::wstring& msg) override { PageLog(page, level, msg); }
    void Navigate(const std::wstring& url) override;
    std::wstring PageUrl() override;
    std::wstring Resolve(const std::wstring& rel) override;
    void ViewportSize(double& w, double& h) override;
    bool NodeRect(const Node* n, double& x, double& y, double& w, double& h) override { return PageNodeRect(page, n, x, y, w, h); }
    const Style* NodeStyle(const Node* n) override;
    bool NodeRectNoLayout(const Node* n, double& x, double& y, double& w, double& h) override;
    void SetUrlNoNav(const std::wstring& url) override { PageSetUrl(page, url); }
    void HistoryGo(int d) override;
    void RequestScript(Node* n, const std::wstring& url) override { PageRequestScript(page, n, url); }
    void SubmitForm(Node* f, Node* s) override { PageSubmit(page, f, s, true); }
    void UpdateVideoFrame(const std::wstring& key, uint32_t w, uint32_t h, const std::vector<uint8_t>& bgra) override;
    bool CheckRequest(const std::wstring& url) override;
    bool OverMemory() override;
    bool YouTubeStreamAllowed() override;
    std::function<void(int, int, std::shared_ptr<std::vector<uint8_t>>)> VideoSink(const Node* n) override;
    bool RunAsync(std::function<void()> work, std::function<void()> done) override;
};

// Bir sekmenin sayfasi. Her sayfanin kendi is parcacigi vardir (yukleyici is parcacigi yukleme
// bittikten sonra sayfanin olay dongusune donusur): DOM, stiller, merJS ve yerlesim yalnizca orada
// calisir. Arayuz yalnizca (1) yayimlanan degismez yerlesimi cizer, (2) atomik/kilitli ozet alanlari
// okur, (3) Post() ile gorev gonderir.
struct PageState {
    // --- sekme is parcacigi (yuklemeden sonra degismeyenler arayuzden de okunabilir: *) ---
    int id = 0;                                      // *
    std::wstring url, title;                         // arayuz Url()/Title() kopyalarini okur
    std::wstring base;                               // *
    bool secure = false, internal = false, js = false, localOrigin = false;   // *
    NavMode mode = NavPush;                          // *
    std::unique_ptr<Document> doc;
    std::vector<Style> styles;
    std::map<std::wstring, std::wstring> cssCache;   // harici CSS adres -> metin
    std::set<std::wstring> cssPending;
    std::unique_ptr<js::Runtime> rt;
    PageHost host;
    std::shared_ptr<ImageStore> images = std::make_shared<ImageStore>();   // arayuzle paylasilir (kilitli)
    std::vector<std::pair<Node*, std::wstring>> pendingScripts; // arka plandayken istenen dinamik betikler
    std::vector<std::wstring> imageQueue;
    std::wstring refreshUrl;                         // *
    double refreshDelay = -1;                        // *
    Node* focused = nullptr;
    std::vector<Node*> byId;
    std::wstring fileDir;                            // * yerel sayfa ise klasor adresi
    float styleW = 0;                                // stillerin hesaplandigi gorunur alan genisligi
    std::wstring source;                             // * sunucudan gelen ozgun HTML (dokum icin)
    bool ytLite = false;                             // * merOS YouTube gorunumu
    bool ytHybrid = false;                           // YouTube'un kendi arayuzu + merOS yerel oynaticisi
    bool needRestyle = false;                        // arka plandayken CSS/resim geldi
    bool activated = false;                          // ilk kez on plana alindi (load olaylari calisti)
    bool styleQueued = false;                        // stil yeniden hesaplamasi bekliyor (kisitlamali)
    double styleDue = 0;
    bool layoutQueued = false;                       // yeniden yerlesim bekliyor
    std::shared_ptr<const PageLayout> layout;        // sekmenin son yerlesimi
    bool layoutStale = false;                        // (kullanilmiyor) eski uyumluluk
    // getBoundingClientRect hizli yol: dugum kimligi -> Box isaretcisi (yerlesim degisince yeniden kurulur)
    const PageLayout* boxIdxOf = nullptr;
    std::unordered_map<int, size_t> boxIdx;
    double lastCompStyleMs = -1e9;                   // getComputedStyle icin son stil hesabi (kisitlama)
    int tabUid = 0;                                  // *
    std::shared_ptr<std::atomic<int>> token;         // * iptal belirteci (sekmenin gezinme kimligi)
    bool Alive() const { return token && token->load() == id; }

    // --- is parcacigi arasi ---
    std::mutex qmu;
    std::condition_variable qcv;
    std::deque<std::function<void()>> q;
    std::atomic<bool> quit{false};                   // is parcacigi kapanmali (sekme kapandi / yeni sayfa geldi)
    std::atomic<bool> active{false};                 // on planda (arayuz yazar)
    std::atomic<bool> ready{false};                  // yukleme bitti, sekmeye verildi
    std::atomic<bool> killed{false};                 // kullanici sayfanin betiklerini durdurdu
    std::atomic<bool> interrupt{false};              // calisan betigi kes (merJS her 4096 adimda okur)
    std::atomic<long long> busySince{0};             // calisan gorevin baslangici (GetTickCount64), 0 = bos
    std::atomic<long long> inputSince{0};            // islenmeyi bekleyen ilk kullanici girdisi (tik/tus)
    std::atomic<float> viewW{1280.f}, viewH{800.f}, scrollY{0.f};
    std::atomic<int> focusKind{0};                   // odakli alan: 0 yok, 1 input, 2 textarea
    std::atomic<int> jsErrors{0}, blocked{0}, imagesInFlight{0};
    std::atomic<bool> layoutPosted{false}, statusPosted{false};

    // --- arayuzle paylasilan (pubMu) ---
    mutable std::mutex pubMu;
    std::wstring pubUrl, pubTitle;
    std::vector<std::wstring> log;
    std::shared_ptr<const PageLayout> pubLayout;

    std::wstring Url() const { std::lock_guard<std::mutex> g(pubMu); return pubUrl; }
    std::wstring Title() const { std::lock_guard<std::mutex> g(pubMu); return pubTitle; }
    std::shared_ptr<const PageLayout> PubLayout() const { std::lock_guard<std::mutex> g(pubMu); return pubLayout; }
    std::vector<std::wstring> Log() const { std::lock_guard<std::mutex> g(pubMu); return log; }
    void SetUrl(const std::wstring& u) { url = u; std::lock_guard<std::mutex> g(pubMu); pubUrl = u; }
    void SetTitle(const std::wstring& t) { title = t; std::lock_guard<std::mutex> g(pubMu); pubTitle = t; }

    // Sekme is parcacigina gorev gonder (her is parcacigindan cagrilabilir)
    void Post(std::function<void()> f) {
        {
            std::lock_guard<std::mutex> g(qmu);
            if (quit) return;
            q.push_back(std::move(f));
        }
        qcv.notify_one();
    }
    // Is parcacigini durdur: calisan betik kesilir, dongu biter, DOM/JS orada serbest birakilir
    void Stop() {
        interrupt = true;
        {
            std::lock_guard<std::mutex> g(qmu);
            quit = true;
            q.clear();
        }
        qcv.notify_all();
    }
    // Donma: tek bir gorev kHangMs'den uzun suruyor ya da kullanicinin tiklamasi/tusu o kadar suredir bekliyor.
    // Donusu: o donma "olayinin" baslangici (Bekle dugmesi ayni olayi bir daha gostermemek icin saklar).
    long long HangKey() const {
        ULONGLONG now = GetTickCount64();
        long long b = busySince.load(), in = inputSince.load();
        if (b && now - ULONGLONG(b) > kHangMs) return b;
        if (in && now - ULONGLONG(in) > kHangMs) return in;
        return 0;
    }
    bool Hung() const { return HangKey() != 0; }
    void MarkInput() {
        long long z = 0, t = (long long)GetTickCount64();
        inputSince.compare_exchange_strong(z, t ? t : 1);
    }
};

// Calisan sayfa is parcaciklari (kimlik -> sayfa): ag/resim is parcaciklari sonuclarini buradan
// sayfanin kuyruguna birakir.
std::mutex g_pagesMu;
std::map<int, std::weak_ptr<PageState>> g_pages;
std::atomic<int> g_pageThreads{0};

PagePtr FindPage(int id) {
    std::lock_guard<std::mutex> g(g_pagesMu);
    auto it = g_pages.find(id);
    return it == g_pages.end() ? nullptr : it->second.lock();
}

void PostPageId(int id, std::function<void(PageState&)> f) {
    PagePtr p = FindPage(id);
    if (!p) return;
    PageState* raw = p.get();
    p->Post([raw, f]() { f(*raw); });
}

// Henuz sekmeye verilmemis (yuklenen) sayfanin betiklerini kes: kullanici baska yere gitti
void InterruptLoading(int jobId) {
    PagePtr p = FindPage(jobId);
    if (p && !p->ready) p->Stop();
}

// ---------------- Sekmeler (yalnizca arayuz is parcacigi) ----------------
struct Tab {
    int uid = 0;
    PagePtr page;
    std::vector<std::wstring> history;
    int histIdx = -1;
    std::shared_ptr<std::atomic<int>> nav = std::make_shared<std::atomic<int>>(0); // gecerli yukleme kimligi
    bool loading = false;
    std::wstring loadingUrl;
    float scroll = 0;
    bool activated = false;     // sayfa en az bir kez on plana alindi (yukleme olaylari calisti)
    bool hungShown = false;     // sekme seridinde "yanit vermiyor" gosterildi
};
std::vector<std::unique_ptr<Tab>> g_tabs;
size_t g_cur = 0;
int g_tabUid = 0;

Tab& CurTab() {
    static Tab empty;   // kapanis sirasinda (sekme yokken) guvenli bos sekme
    return g_tabs.empty() ? empty : *g_tabs[std::min(g_cur, g_tabs.size() - 1)];
}
PagePtr& CurPage() { return CurTab().page; }
void InvalidateTabs() { if (g_tabsWnd) InvalidateRect(g_tabsWnd, nullptr, FALSE); }
Tab* TabByUid(int uid) {
    for (auto& t : g_tabs) if (t->uid == uid) return t.get();
    return nullptr;
}
PageState* PageById(int id) {
    for (auto& t : g_tabs) if (t->page && t->page->id == id) return t->page.get();
    return nullptr;
}
Tab* TabOfPageId(int id) {
    for (auto& t : g_tabs) if (t->page && t->page->id == id) return t.get();
    return nullptr;
}
bool IsCurrentPage(int id) { return CurPage() && CurPage()->id == id; }

std::wstring PageHost::PageUrl() { return page->url; }
std::wstring PageHost::Resolve(const std::wstring& rel) { return ResolveUrl(page->base, rel); }
void PageHost::ViewportSize(double& w, double& h) { w = page->viewW.load(); h = page->viewH.load(); }
void PageHost::Navigate(const std::wstring& url) { if (page->rt) page->rt->pendingNav = url; }
void PageHost::HistoryGo(int d) {
    if (!page->active || d == 0) return;
    int pid = page->id;
    PostUi([pid, d]() {
        if (!IsCurrentPage(pid)) return;
        if (d < 0) GoBack();
        else GoForward();
    });
}

void PostVideoMail(int pid, const std::wstring& key, int w, int h, std::shared_ptr<std::vector<uint8_t>> px) {
    {
        std::lock_guard<std::mutex> g(g_vmMu);
        VideoMail& m = g_vmLatest[std::make_pair(pid, key)];
        m.w = w;
        m.h = h;
        m.px = std::move(px);
    }
    if (!g_vmPosted.exchange(true)) PostMessageW(g_frame, WM_APP_VIDEO, 0, 0);
}

void PageHost::UpdateVideoFrame(const std::wstring& key, uint32_t w, uint32_t h, const std::vector<uint8_t>& bgra) {
    if (!page) return;
    PostVideoMail(page->id, key, int(w), int(h), std::make_shared<std::vector<uint8_t>>(bgra));
}

std::function<void(int, int, std::shared_ptr<std::vector<uint8_t>>)> PageHost::VideoSink(const Node* n) {
    if (!page) return {};
    int pid = page->id;
    std::wstring key = VideoKey(n);
    return [pid, key](int w, int h, std::shared_ptr<std::vector<uint8_t>> px) { PostVideoMail(pid, key, w, h, std::move(px)); };
}

// Surec ozel bellegi fiziksel bellegin yarisini (en fazla 4 GB) asarsa calisan betik durdurulur.
// Boylece tek bir sekmenin bellek patlamasi tum bilgisayari ya da diger sekmeleri bogamaz.
// fetch / XHR: ag istegi arka plan is parcaciginda; sonuc sekmenin is parcacigina gorev olarak doner.
// Sekme kapandiysa ya da yeni sayfaya gecildiyse (kimlik bulunamaz) sonuc sessizce atilir.
std::atomic<int> g_asyncNetInFlight{0};
void AfterJs(PageState& p);
bool PageHost::RunAsync(std::function<void()> work, std::function<void()> done) {
    if (!page || g_shuttingDown) return false;
    if (g_asyncNetInFlight.load() > 64) return false;   // asiri yuk: eszamanli yola dus
    int id = page->id;
    js::Runtime* rt0 = page->rt.get();
    g_asyncNetInFlight++;
    RunThread([id, rt0, work, done]() {
        try { work(); } catch (...) {}
        g_asyncNetInFlight--;
        PostPageId(id, [rt0, done](PageState& p) {
            if (!p.rt || p.rt.get() != rt0) return;   // sayfa yenilendiyse yanit atilir
            done();   // Runtime::RunHostTask icinde (js_dom.cpp)
            AfterJs(p);
        });
    });
    return true;
}

bool PageHost::OverMemory() {
    static ULONGLONG limit = []() {
        MEMORYSTATUSEX ms{sizeof(ms)};
        ULONGLONG phys = GlobalMemoryStatusEx(&ms) ? ms.ullTotalPhys : (4ull << 30);
        return std::min<ULONGLONG>(phys / 2, 4ull << 30);
    }();
    PROCESS_MEMORY_COUNTERS_EX pmc{};
    pmc.cb = sizeof(pmc);
    if (!K32GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc), sizeof(pmc))) return false;
    // PrivateUsage: ayrilmis bellek (Wine bunu 0 bildirir; calisma kumesi de dikkate alinir)
    return std::max<ULONGLONG>(pmc.PrivateUsage, pmc.WorkingSetSize) > limit;
}

// merOS YouTube sayfalari; testlerde (MEROS_YT_API ortam degiskeni) yerel dosya sayfalari da
bool PageHost::YouTubeStreamAllowed() {
    if (!page) return false;
    if (page->ytLite) return true;
    // hibrit: YouTube'un kendi sayfasinda yalnizca bizim ekledigimiz oynatici (adres hala youtube.com)
    if (page->ytHybrid && IsYouTubeUrl(page->url)) return true;
    wchar_t v[8];
    return !page->fileDir.empty() && GetEnvironmentVariableW(L"MEROS_YT_API", v, 8) > 0;
}

bool PageHost::CheckRequest(const std::wstring& url) {
    if (!page) return false;
    bool blocked = false;
    bool ok = SubresourceAllowed(url, page->secure, blocked, page->fileDir, page->localOrigin);
    if (blocked) page->blocked++;
    return ok;
}

struct Job {
    int id = 0;
    int tabUid = 0;
    std::shared_ptr<std::atomic<int>> token;
    std::wstring url;
    std::wstring inlineHtml;     // dahili sayfalar icin hazir HTML
    std::wstring sourceTitle;    // kaynak goruntuleme sekmesi basligi
    bool upgradedFromHttp = false;
    std::wstring originalHttp;
    NavMode mode = NavPush;
    FetchOptions opt;
    bool js = true;
    bool ytLite = false;
    double viewW = 1280, viewH = 800;
};


// ---------------- Dahili sayfalar ----------------

std::wstring HomePage() {
    return i18n::GetHomePageHtml();
}

std::wstring EnginePage() {
    return i18n::GetEnginePageHtml();
}

std::wstring MessagePage(const std::wstring& title, const std::wstring& msg, const std::wstring& url, const std::wstring& extra = L"") {
    return std::wstring(L"<html><head><title>") + HtmlEscape(title) + L"</title>" + i18n::PageCss() +
           L"</head><body><div class=w><div class=hata>!</div><h1>" + HtmlEscape(title) + L"</h1><p class=alt>" + HtmlEscape(msg) +
           L"</p><div class=kart style='margin:0'><p class=u>" + HtmlEscape(url) + L"</p>" + extra + L"</div></div></body></html>";
}

// ---------------- about:update (Chrome'daki "Hakkinda" sayfasi gibi) ----------------
static std::wstring MB(uint64_t b) { wchar_t s[32]; swprintf(s, 32, L"%.1f MB", double(b) / (1024.0 * 1024.0)); return s; }
static std::wstring NotesHtml(const std::wstring& md) {
    // kucuk markdown: # baslik, - madde, **kalin**; geri kalan duz metin (HTML kacisli)
    std::wstring out, line;
    bool inList = false;
    auto inl = [](std::wstring t) {
        std::wstring e = HtmlEscape(t), r;
        bool b = false;
        for (size_t i = 0; i < e.size(); i++) {
            if (e[i] == L'*' && i + 1 < e.size() && e[i + 1] == L'*') { r += b ? L"</b>" : L"<b>"; b = !b; i++; }
            else r += e[i];
        }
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
        else if (l[0] == L'#') { size_t k = l.find_first_not_of(L'#'); out += L"<h3>" + inl(Trim(l.substr(k == std::wstring::npos ? l.size() : k))) + L"</h3>"; }
        else out += L"<p>" + inl(l) + L"</p>";
    };
    for (wchar_t c : md.substr(0, 20000)) { if (c == L'\n') { flush(line); line.clear(); } else if (c != L'\r') line += c; }
    flush(line);
    if (inList) out += L"</ul>";
    return out;
}

std::wstring UpdatePage(const std::wstring& query) {
    auto TT = [](const wchar_t* a, const wchar_t* b) { return std::wstring(T(a, b)); };
    using namespace upd;
    if (query.find(L"check") != std::wstring::npos) CheckAsync(false);
    else if (query.find(L"install") != std::wstring::npos) InstallAsync();
    else if (query.find(L"restart") != std::wstring::npos) {
        PostUi([]() { if (upd::Restart()) PostMessageW(g_frame, WM_CLOSE, 0, 0); });
    }
    Status s = Get();
    // ilk ziyaret ya da 10 dakikadan eski sonuc: kendiliginden denetle
    if (query.empty() && (s.state == State::Idle || ((s.state == State::UpToDate || s.state == State::Error) && double(GetTickCount64()) - s.checkedAt > 600000))) {
        CheckAsync(false);
        s = Get();
    }
    bool live = s.state == State::Checking || s.state == State::Downloading;
    std::wstring css =
        L"<style>body{margin:0;background:#0f1117;color:#e8eaf0;font-family:'Segoe UI',sans-serif}"
        L".u{max-width:720px;margin:0 auto;padding:56px 28px}"
        L".bas{display:flex;align-items:center;gap:18px;margin-bottom:28px}"
        L".logo{width:64px;height:64px;border-radius:16px;background:linear-gradient(135deg,#5b6cff,#a855f7);display:flex;align-items:center;justify-content:center;font-size:34px;font-weight:700;color:#fff}"
        L"h1{font-size:28px;margin:0;font-weight:600}.alt{color:#9aa1ad;margin:4px 0 0}"
        L".kart{background:#181b23;border:1px solid #262a35;border-radius:14px;padding:22px 24px;margin-top:16px}"
        L".dur{display:flex;align-items:center;gap:14px;font-size:17px}.ik{width:34px;height:34px;border-radius:50%;display:flex;align-items:center;justify-content:center;font-size:19px;flex:none}"
        L".ok{background:#123522;color:#4ade80}.yeni{background:#1d2a55;color:#8ea6ff}.uyari{background:#3a2a12;color:#fbbf24}.bekle{background:#262a35;color:#cbd5e1}"
        L".dugme{display:inline-block;background:#5b6cff;color:#fff;text-decoration:none;padding:10px 22px;border-radius:22px;font-weight:600;margin-top:16px}"
        L".ikinci{display:inline-block;color:#8ea6ff;text-decoration:none;padding:10px 12px;margin-top:16px}"
        L".cubuk{height:8px;background:#262a35;border-radius:4px;margin-top:16px;overflow:hidden}.dolu{height:8px;background:#5b6cff;border-radius:4px}"
        L".not{color:#cbd5e1;font-size:14px;line-height:1.55}.not h3{font-size:15px;margin:14px 0 6px;color:#e8eaf0}.not ul{margin:6px 0;padding-left:22px}"
        L".kucuk{color:#7b8291;font-size:13px;margin-top:10px}</style>";
    std::wstring h = L"<html><head><title>" + TT(L"merOS Shield Hakkında", L"About merOS Shield") + L"</title>";
    if (live) h += L"<meta http-equiv=refresh content=\"1;url=about:update\">";
    h += css + L"</head><body><div class=u><div class=bas><div class=logo>M</div><div><h1>merOS Shield</h1><p class=alt>" +
         TT(L"Sürüm ", L"Version ") + HtmlEscape(s.current) + L" (64 bit) · MerEngine + merJS</p></div></div><div class=kart>";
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
        h += L"<a class=ikinci href='about:update?check'>" + TT(L"Tekrar denetle", L"Check again") + L"</a>";
        break;
    case State::Available:
        row(L"yeni", L"↑", std::wstring(TT(L"Yeni sürüm hazır: ", L"Update available: ")) + L"<b>" + HtmlEscape(s.latest) + L"</b>" +
            (s.published.empty() ? L"" : L" <span class=alt>· " + HtmlEscape(s.published) + L"</span>"));
        if (s.error.empty()) {
            h += L"<a class=dugme href='about:update?install'>" + TT(L"Şimdi güncelle", L"Update now") + L"</a>";
            if (s.assetSize) h += L"<span class=kucuk style='margin-left:12px'>" + HtmlEscape(s.assetName) + L" · " + MB(s.assetSize) + L"</span>";
        } else h += L"<div class=kucuk>" + HtmlEscape(s.error) + L"</div>";
        if (!s.releaseUrl.empty()) h += L"<a class=ikinci href='" + HtmlEscape(s.releaseUrl) + L"'>" + TT(L"Sürüm sayfası", L"Release page") + L"</a>";
        break;
    case State::Downloading: {
        int pct = s.total ? int(std::min<uint64_t>(100, s.got * 100 / s.total)) : 0;
        row(L"yeni", L"↓", std::wstring(TT(L"Güncelleme indiriliyor… ", L"Downloading update… ")) + (s.total ? std::to_wstring(pct) + L"%" : L""));
        h += L"<div class=cubuk><div class=dolu style='width:" + std::to_wstring(s.total ? pct : 8) + L"%'></div></div>";
        h += L"<div class=kucuk>" + MB(s.got) + (s.total ? L" / " + MB(s.total) : L"") + L"</div>";
        break;
    }
    case State::Ready:
        row(L"ok", L"✓", TT(L"Güncelleme yüklendi. Bitirmek için merOS Shield'ı yeniden başlatın.", L"Update installed. Relaunch merOS Shield to finish."));
        h += L"<a class=dugme href='about:update?restart'>" + TT(L"Yeniden başlat", L"Relaunch") + L"</a>";
        break;
    case State::Error:
        row(L"uyari", L"!", TT(L"Güncelleme denetlenemedi", L"Couldn't check for updates"));
        h += L"<div class=kucuk>" + HtmlEscape(s.error) + L"</div>";
        h += L"<a class=ikinci href='about:update?check'>" + TT(L"Tekrar dene", L"Try again") + L"</a>";
        break;
    }
    h += L"</div>";
    if ((s.state == State::Available || s.state == State::Downloading || s.state == State::Ready) && !s.notes.empty())
        h += std::wstring(L"<div class=kart><div class=alt style='margin:0 0 6px'>") + TT(L"Bu sürümde yenilikler", L"What's new") +
             (s.releaseName.empty() ? L"" : L" — " + HtmlEscape(s.releaseName)) + L"</div><div class=not>" + NotesHtml(s.notes) + L"</div></div>";
    h += std::wstring(L"<div class=kucuk style='margin-top:22px'>") + TT(L"Güncellemeler GitHub Releases'tan alınır: ", L"Updates come from GitHub Releases: ") +
         L"<a style='color:#8ea6ff' href='https://github.com/" + HtmlEscape(s.repo) + L"/releases'>github.com/" + HtmlEscape(s.repo) + L"</a>. " +
         TT(L"İndirilen dosya GitHub'daki SHA-256 özetiyle doğrulanır.", L"The download is verified against GitHub's SHA-256 digest.") + L"</div>";
    h += L"</div></body></html>";
    return h;
}

std::wstring InternalPage(const std::wstring& url) {
    std::wstring p = ToLower(url);
    if (StartsWith(p, L"about:update") || StartsWith(p, L"about:guncelle")) {
        size_t q = p.find(L'?');
        return UpdatePage(q == std::wstring::npos ? L"" : p.substr(q + 1));
    }
    if (StartsWith(p, L"about:lang")) {
        if (p.find(L"tr") != std::wstring::npos) {
            i18n::SetCurrentLanguage(i18n::Language::Turkish);
        } else if (p.find(L"en") != std::wstring::npos) {
            i18n::SetCurrentLanguage(i18n::Language::English);
        }
        return HomePage();
    }
    if (p == L"about:home" || p == L"about:newtab") return HomePage();
    if (p == L"about:blank") return L"<html><head><title>about:blank</title></head><body></body></html>";
    if (p == L"about:motor" || p == L"about:engine") return EnginePage();
    if (StartsWith(p, L"about:youtube")) {
        if (p.find(L"ac") != std::wstring::npos || p.find(L"on") != std::wstring::npos) g_ytLiteMode = true;
        else if (p.find(L"kapat") != std::wstring::npos || p.find(L"off") != std::wstring::npos) g_ytLiteMode = false;
        bool lite = g_ytLiteMode;
        std::wstring body = lite ? T(L"Şu an: <b>hafif merOS görünümü</b>. YouTube sayfaları kendi verisinden merOS tarafından çizilir; videolar sayfa içinde merOS'un kendi oynatıcısıyla oynar (H.264/AAC, 1080p'ye kadar).",
                                     L"Now: <b>lightweight merOS view</b>. YouTube pages are drawn by merOS from their data; videos play in the page with merOS's own player (H.264/AAC, up to 1080p).")
                                 : T(L"Şu an: <b>YouTube'un kendi arayüzü</b>. Site kendi JavaScript'iyle çalıştırılır (deneysel).",
                                     L"Now: <b>YouTube's own interface</b>. The site runs with its own JavaScript (experimental).");
        return std::wstring(L"<html><head><title>YouTube</title>") + i18n::PageCss() + L"</head><body><div class=w><h1>YouTube</h1><p class=alt>" + body +
               L"</p><div class=kart style='margin:0'><p><a href='about:youtube?ac'>" + T(L"Hafif görünümü aç", L"Use lightweight view") +
               L"</a> · <a href='about:youtube?kapat'>" + T(L"Kendi arayüzünü kullan", L"Use YouTube's own interface") +
               L"</a></p><p><a href='https://www.youtube.com/'>youtube.com</a></p></div></div></body></html>";
    }
    return MessagePage(i18n::Get(i18n::StringId::PageNotFoundTitle), i18n::Get(i18n::StringId::PageNotFoundBody), url);
}

std::wstring BodyToHtml(const FetchResult& f, const std::wstring& url) {
    std::wstring ct = ToLower(f.contentType);
    if (ct.empty() || ct.find(L"text/html") != std::wstring::npos || ct.find(L"xhtml") != std::wstring::npos)
        return DecodeBody(f.body, f.contentType);
    if (StartsWith(ct, L"text/") || ct.find(L"json") != std::wstring::npos || ct.find(L"xml") != std::wstring::npos || ct.find(L"javascript") != std::wstring::npos)
        return L"<html><head><title>" + HtmlEscape(url) + L"</title></head><body><pre>" + HtmlEscape(DecodeBody(f.body, f.contentType)) + L"</pre></body></html>";
    if (StartsWith(ct, L"image/"))
        return L"<html><head><title>" + HtmlEscape(url) + L"</title></head><body style='margin:0;background:#1f2430;text-align:center'><img src=\"" + HtmlEscape(url) + L"\" style='max-width:100%'></body></html>";
    wchar_t fbuf[512];
    swprintf(fbuf, 512, i18n::Get(i18n::StringId::UnsupportedFileBody), f.contentType.c_str());
    return MessagePage(i18n::Get(i18n::StringId::UnsupportedFileTitle), fbuf, url);
}

// ---------------- Stil yeniden hesaplama ----------------

// Belgedeki <style> ve <link rel=stylesheet> sirasina gore stil sayfasi kurar.
// Henuz indirilmemis harici CSS adreslerini (@import dahil) 'missing'e ekler.
void BuildSheet(PageState& p, StyleSheet& sheet, std::vector<std::wstring>* missing, float vw, float vh) {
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

StyleContext MakeCtx(const PageState& p, float vw, float vh) {
    StyleContext c;
    c.vw = vw;
    c.vh = vh;
    c.scripting = p.js;
    return c;
}

// ---------------- Sekme is parcacigi: gunluk, ileri bildirimler ----------------

void DoLayout(PageState& p);
void Restyle(PageState& p, bool fetchMissing);
void RequestRestyle(PageState& p, double ms);
void ScanImages(PageState& p);
void AfterJs(PageState& p);
void PostStatus(PageState& p);
void Navigate(const std::wstring& input, NavMode mode, const FetchOptions* opt, bool fromUser, Tab* tab);
void OpenTab(const std::wstring& url, bool foreground, bool fromUser);
void UpdateStatus();

double NowMs() { return double(GetTickCount64()); }

void PageLog(PageState* p, int level, const std::wstring& msg) {
    if (!p) return;
    if (level >= 2) p->jsErrors++;
    std::wstring line = (level >= 2 ? L"✖ " : level == 1 ? L"⚠ " : L"") + msg;
    {
        std::lock_guard<std::mutex> g(p->pubMu);
        if (p->log.size() >= 4000) return;
        p->log.push_back(line);
    }
    if (p->active && g_consoleVisible) {
        int pid = p->id;
        PostUi([pid, line]() {
            if (!IsCurrentPage(pid) || !g_consoleVisible) return;
            std::wstring l = line + L"\r\n";
            int len = GetWindowTextLengthW(g_console);
            SendMessageW(g_console, EM_SETSEL, len, len);
            SendMessageW(g_console, EM_REPLACESEL, FALSE, LPARAM(l.c_str()));
        });
    }
    if (level >= 2) PostStatus(*p);
}


// Sayfayi indirir, ayristirir, betiklerini calistirir, stilleri ve ilk yerlesimi hesaplar.
// Bu, sayfanin kendi is parcacigidir; false: iptal edildi.
bool LoadPage(const Job& job, PageState* p) {
    std::atomic<int>* tok = job.token.get();
    std::wstring html;
    Url u = ParseUrl(job.url);

    if (!job.inlineHtml.empty()) {
        html = job.inlineHtml;
        p->internal = true;
    } else if (u.ok && u.scheme == L"about") {
        html = InternalPage(job.url);
        p->internal = true;
    } else {
        FetchOptions opt = job.opt;
        opt.cookies = true; // ust duzey belge: birinci taraf oturum cerezleri
        bool youtube = IsYouTubeUrl(job.url) && job.ytLite;
        if (youtube) {
            // YouTube: masaustu sayfa verisini al; cerez izni penceresini "tumunu reddet" ile gec, oturum/izleyici cerezi yok
            opt.cookies = false;
            opt.userAgent = L"Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/130.0.0.0 Safari/537.36 merOSShield/0.3";
            opt.extraHeaders += L"Cookie: SOCS=CAI\r\n";
        }
        FetchResult f = Fetch(job.url, kMaxPage, tok, job.id, &opt);
        if (tok->load() != job.id || p->quit) return false;
        if (!f.ok) {
            p->internal = true;
            if (job.upgradedFromHttp && f.error != ERROR_WINHTTP_NAME_NOT_RESOLVED) {
                std::wstring link = L"<p><a href=\"meros-allow-http:" + HtmlEscape(job.originalHttp) +
                                    L"\">" + i18n::Get(i18n::StringId::InsecureWarningAction) + L"</a></p>";
                html = MessagePage(i18n::Get(i18n::StringId::InsecureWarningTitle),
                                   i18n::Get(i18n::StringId::InsecureWarningBody),
                                   job.originalHttp, link);
                p->SetUrl(job.originalHttp);
            } else {
                html = MessagePage(i18n::Get(i18n::StringId::PageLoadFailedTitle), NetErrorText(f.error), job.url);
            }
        } else {
            html = BodyToHtml(f, f.finalUrl);
            p->SetUrl(f.finalUrl);
            p->base = f.finalUrl;
            if (youtube && IsYouTubeUrl(f.finalUrl)) {
                std::wstring yt;
                if (BuildYouTubePage(html, f.finalUrl, i18n::GetCurrentLanguage() == i18n::Language::Turkish, yt)) {
                    html.swap(yt);
                    p->ytLite = true;
                }
            }
            if (f.truncated) html += i18n::Get(i18n::StringId::PageTruncated);
        }
    }

    if (!p->internal) p->source = html;
    // YouTube'un kendi arayuzu: video alanina motorun yerel oynaticisini yerlestiren betik
    p->ytHybrid = false;
    if (!p->internal && !p->ytLite && job.js && IsYouTubeUrl(p->url)) {
        html += L"<script>" + YouTubeHybridScript(i18n::GetCurrentLanguage() == i18n::Language::Turkish) + L"</script>";
        p->ytHybrid = true;
    }
    p->doc = ParseHTML(html);
    Document& doc = *p->doc;
    if (!doc.baseHref.empty() && !p->internal) {
        Url bu = ParseUrl(ResolveUrl(p->base, doc.baseHref));
        if (bu.ok && (bu.scheme == L"https" || bu.scheme == L"http")) p->base = bu.ToString();
    }
    Url pageUrl = ParseUrl(p->url);
    p->secure = pageUrl.ok && pageUrl.scheme == L"https";
    p->localOrigin = p->internal || (pageUrl.ok && (pageUrl.scheme == L"file" || pageUrl.scheme == L"about" || IsPrivateOrLocalHost(pageUrl.host)));
    if (pageUrl.ok && pageUrl.scheme == L"file" && !p->internal) {
        std::wstring fu = pageUrl.ToString();
        p->fileDir = fu.substr(0, fu.rfind(L'/') + 1);
    }
    p->images->base = p->base;
    // dahili sayfalarda yalnizca kendi betiklerimiz calisir (about:engine): hata sayfalari ve
    // satir ici HTML'ler (orn. kaynak gorunumu) hicbir zaman betik calistirmaz
    p->js = job.js && (!p->internal || ToLower(p->url) == L"about:motor" || ToLower(p->url) == L"about:engine");

    // Betikleri ve CSS'i topla (belge sirasiyla)
    std::vector<Node*> scripts;
    std::vector<std::wstring> scriptUrls;
    {
        std::vector<Node*> st{doc.root.get()};
        while (!st.empty()) {
            Node* n = st.back();
            st.pop_back();
            if (n->kind == Node::Elem && n->name == L"script") {
                std::wstring type = n->Attr(L"type") ? ToLower(Trim(*n->Attr(L"type"))) : L"";
                bool isMod = (type == L"module");
                bool classic = type.empty() || type == L"text/javascript" || type == L"application/javascript" || type == L"text/ecmascript" || type == L"application/x-javascript";
                if (classic || isMod) {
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
    {
        StyleSheet tmp;
        BuildSheet(*p, tmp, &cssMissing, float(job.viewW), float(job.viewH));
    }
    if (!p->internal) {
        // CSS ve betikler paralel indirilir (hiz)
        std::vector<std::thread> th;
        const std::wstring docRef = p->url;
        std::vector<std::wstring> cssText(cssMissing.size());
        for (size_t i = 0; i < cssMissing.size(); i++) {
            bool blocked;
            if (!SubresourceAllowed(cssMissing[i], p->secure, blocked, p->fileDir, p->localOrigin)) { if (blocked) p->blocked++; continue; }
            int id = job.id;
            th.emplace_back([&cssText, &cssMissing, &docRef, i, id, tok]() {
                FetchOptions ro = SubresourceOpts(docRef, cssMissing[i]);
                FetchResult cf = Fetch(cssMissing[i], kMaxCss, tok, id, &ro);
                if (cf.ok && cf.status < 400) cssText[i] = DecodeBody(cf.body, cf.contentType);
            });
        }
        if (p->js) {
            size_t ext = 0;
            for (size_t i = 0; i < scripts.size(); i++) {
                if (scriptUrls[i].empty()) continue;
                bool blocked;
                if (!SubresourceAllowed(scriptUrls[i], p->secure, blocked, p->fileDir, p->localOrigin) || ++ext > 48) { if (blocked) p->blocked++; continue; }
                int id = job.id;
                th.emplace_back([&scriptText, &scriptOk, &scriptUrls, &docRef, i, id, tok]() {
                    FetchOptions ro = SubresourceOpts(docRef, scriptUrls[i]);
                    FetchResult sf = Fetch(scriptUrls[i], kMaxScript, tok, id, &ro);
                    // Yarim kalan betik calistirilmaz (eskiden 6 MB'ta kesilip "'}' bekleniyordu" hatasi veriyordu)
                    if (sf.ok && sf.status < 400 && !sf.truncated) { scriptText[i] = DecodeBody(sf.body, sf.contentType); scriptOk[i] = 1; }
                    else if (sf.truncated) scriptOk[i] = 2;
                });
            }
        }
        for (auto& t : th) t.join();
        if (tok->load() != job.id || p->quit) return false;
        for (size_t i = 0; i < cssMissing.size(); i++) p->cssCache[cssMissing[i]] = cssText[i];
        // @import ile gelen CSS dosyalari (en fazla 2 tur)
        for (int round = 0; round < 2; round++) {
            std::vector<std::wstring> more;
            StyleSheet tmp;
            BuildSheet(*p, tmp, &more, float(job.viewW), float(job.viewH));
            if (more.empty()) break;
            std::vector<std::wstring> texts(more.size());
            std::vector<std::thread> th2;
            for (size_t i = 0; i < more.size() && i < 16; i++) {
                bool blocked;
                if (!SubresourceAllowed(more[i], p->secure, blocked, p->fileDir, p->localOrigin)) { if (blocked) p->blocked++; continue; }
                int id = job.id;
                th2.emplace_back([&texts, &more, &docRef, i, id, tok]() {
                    FetchOptions ro = SubresourceOpts(docRef, more[i]);
                    FetchResult cf = Fetch(more[i], kMaxCss, tok, id, &ro);
                    if (cf.ok && cf.status < 400) texts[i] = DecodeBody(cf.body, cf.contentType);
                });
            }
            for (auto& t : th2) t.join();
            if (tok->load() != job.id || p->quit) return false;
            for (size_t i = 0; i < more.size(); i++) p->cssCache[more[i]] = texts[i];
        }
    }

    // JavaScript: sayfa betiklerini belge sirasiyla calistir (bu is parcaciginda; arayuz donmaz)
    if (p->js) {
        p->rt.reset(new js::Runtime());
        p->rt->stackLimit = 40u * 1024 * 1024;
        p->rt->extInterrupt = &p->interrupt;   // "Sayfayi durdur" / sekme kapandi
        // Sekmeler yalitildigi icin uzun gorevler arayuzu dondurmez; adim butcesi yalnizca son guvenlik agi
        // (Chrome'daki gibi asil karar kullanicinin: "Sayfa yanit vermiyor -> Sayfayi durdur").
        p->rt->stepBudget = 1500000000ull;
        p->rt->AttachDocument(p->doc.get(), &p->host);
        for (size_t i = 0; i < scripts.size(); i++) {
            if (p->killed) break;
            Node* s = scripts[i];
            struct BusyMark {
                PageState* p;
                explicit BusyMark(PageState* q) : p(q) { long long t = (long long)GetTickCount64(); p->busySince = t ? t : 1; }
                ~BusyMark() { p->busySince = 0; }
            } busy(p);
            s->attrs.emplace_back(L"data-merjs-ran", L"1");
            std::wstring type = s->Attr(L"type") ? ToLower(Trim(*s->Attr(L"type"))) : L"";
            bool isMod = (type == L"module");
            std::wstring name = scriptUrls[i].empty() ? (isMod ? p->base : i18n::Get(i18n::StringId::InlineScript)) : scriptUrls[i];
            if (isMod) {
                if (!scriptUrls[i].empty()) {
                    if (scriptOk[i] != 1) continue;
                    p->rt->RunModule(scriptText[i], scriptUrls[i], s);
                } else {
                    p->rt->RunModule(TextContent(s), p->base, s);
                }
            } else {
                if (!scriptUrls[i].empty()) {
                    if (scriptOk[i] == 2) PageLog(p, 2, L"Betik boyut s\u0131n\u0131r\u0131n\u0131 a\u015ft\u0131, \u00e7al\u0131\u015ft\u0131r\u0131lmad\u0131 (" + std::to_wstring(kMaxScript / (1024 * 1024)) + L" MB): " + scriptUrls[i]);
                    if (scriptOk[i] != 1) continue;
                    p->rt->RunScript(scriptText[i], name, s);
                } else {
                    p->rt->RunScript(TextContent(s), name, s);
                }
            }
            if (tok->load() != job.id || p->quit) return false;
            if (!p->rt->pendingNav.empty()) break;
        }
    }

    // <meta http-equiv=refresh>
    {
        std::vector<Node*> st{doc.root.get()};
        while (!st.empty()) {
            Node* n = st.back();
            st.pop_back();
            if (n->kind == Node::Elem && n->name == L"meta") {
                auto* he = n->Attr(L"http-equiv");
                auto* c = n->Attr(L"content");
                if (he && c && ToLower(*he) == L"refresh") {
                    double d = _wtof(c->c_str());
                    std::wstring lc = ToLower(*c);
                    size_t up = lc.find(L"url=");
                    if (up != std::wstring::npos && d >= 0 && d <= 30) {
                        std::wstring t = Trim(c->substr(up + 4));
                        while (!t.empty() && (t[0] == L'\'' || t[0] == L'"')) t.erase(0, 1);
                        while (!t.empty() && (t.back() == L'\'' || t.back() == L'"')) t.pop_back();
                        Url ru = ParseUrl(ResolveUrl(p->base, t));
                        if (p->internal && ToLower(t) == L"about:update") {
                            p->refreshUrl = L"about:update";   // guncelleme sayfasi: ilerleme yenilemesi
                            p->refreshDelay = d;
                        } else if (ru.ok && (ru.scheme == L"https" || (ru.scheme == L"http" && !p->secure)) && (p->localOrigin || !IsPrivateOrLocalHost(ru.host))) {
                            p->refreshUrl = ru.ToString();
                            p->refreshDelay = d;
                        }
                    }
                }
            }
            for (auto& k : n->kids) st.push_back(k.get());
        }
    }

    StyleSheet sheet;
    if (p->js && p->rt) {
        auto drainDynamicScripts = [&]() {
            int dynCount = 0;
            while (!p->pendingScripts.empty() && !p->killed && p->rt->pendingNav.empty() && dynCount < 32) {
                if (tok->load() != job.id || p->quit) return;
                auto ps = p->pendingScripts.front();
                p->pendingScripts.erase(p->pendingScripts.begin());
                dynCount++;
                bool blocked = false;
                if (!SubresourceAllowed(ps.second, p->secure, blocked, p->fileDir, p->localOrigin)) {
                    if (blocked) p->blocked++;
                    p->rt->ScriptLoaded(ps.first, false);
                    continue;
                }
                FetchOptions ro = SubresourceOpts(p->url, ps.second);
                FetchResult sf = Fetch(ps.second, kMaxScript, tok, job.id, &ro);
                if (tok->load() != job.id || p->quit) return;
                bool good = sf.ok && sf.status < 400 && !sf.truncated;
                if (good) {
                    std::wstring code = DecodeBody(sf.body, sf.contentType);
                    std::wstring stype = (ps.first && ps.first->Attr(L"type")) ? ToLower(Trim(*ps.first->Attr(L"type"))) : L"";
                    if (stype == L"module") p->rt->RunModule(code, ps.second, ps.first);
                    else p->rt->RunScript(code, ps.second, ps.first);
                }
                p->rt->ScriptLoaded(ps.first, good);
            }
        };
        drainDynamicScripts();
        if (tok->load() != job.id || p->quit) return false;
        if (!p->killed && p->rt->pendingNav.empty()) {
            p->activated = true;
            p->rt->FireLoadEvents();
            drainDynamicScripts();
        }
        if (tok->load() != job.id || p->quit) return false;
    }
    if (!p->internal) {
        std::vector<std::wstring> dynCss;
        StyleSheet tmp;
        BuildSheet(*p, tmp, &dynCss, float(job.viewW), float(job.viewH));
        for (size_t i = 0; i < dynCss.size() && i < 16; i++) {
            bool blocked = false;
            if (!SubresourceAllowed(dynCss[i], p->secure, blocked, p->fileDir, p->localOrigin)) { if (blocked) p->blocked++; continue; }
            FetchOptions ro = SubresourceOpts(p->url, dynCss[i]);
            FetchResult cf = Fetch(dynCss[i], kMaxCss, tok, job.id, &ro);
            if (tok->load() != job.id || p->quit) return false;
            p->cssCache[dynCss[i]] = (cf.ok && cf.status < 400) ? DecodeBody(cf.body, cf.contentType) : L"";
        }
    }
    BuildSheet(*p, sheet, nullptr, float(job.viewW), float(job.viewH));
    p->styles = ComputeStyles(doc, sheet, MakeCtx(*p, float(job.viewW), float(job.viewH)));
    p->styleW = float(job.viewW);
    p->SetTitle(doc.title);

    if (tok->load() != job.id || p->quit) return false;
    DoLayout(*p);   // ilk yerlesim: sekme ilk cizimi hemen yapabilsin
    return true;
}


// ---------------- Sekme is parcacigi: arayuze bildirimler ----------------

// Durum cubugu (engellenen, JS hatalari, resimler): birlestirilmis tek istek
void PostStatus(PageState& p) {
    if (!p.ready || !p.active || p.statusPosted.exchange(true)) return;
    int pid = p.id;
    PostUi([pid]() {
        PageState* pp = PageById(pid);
        if (pp) pp->statusPosted = false;
        if (IsCurrentPage(pid)) UpdateStatus();
    });
}

void PostTitle(PageState& p) {
    if (!p.ready) return;
    int pid = p.id;
    PostUi([pid]() {
        Tab* t = TabOfPageId(pid);
        if (!t) return;
        if (t == &CurTab()) {
            std::wstring title = t->page->Title();
            SetWindowTextW(g_frame, ((title.empty() ? t->page->Url() : title) + L" — " + kAppName).c_str());
        }
        InvalidateTabs();
    });
}

// Sayfadan gezinme istegi (baglanti, form, location.href): arayuz sekmenin gezinmesini baslatir
void PageNavigate(PageState& p, const std::wstring& url, NavMode mode, const FetchOptions* opt) {
    int pid = p.id;
    std::shared_ptr<FetchOptions> o(opt ? new FetchOptions(*opt) : nullptr);
    PostUi([pid, url, mode, o]() {
        Tab* t = TabOfPageId(pid);
        if (t) Navigate(url, mode, o.get(), false, t);
    });
}

void PostFocus(PageState& p, int nodeId) {
    int pid = p.id;
    PostUi([pid, nodeId]() { if (IsCurrentPage(pid)) g_view.SetFocusNode(nodeId); });
}

// ---------------- Sekme is parcacigi: stil, yerlesim ----------------

// Yerlesimi hesaplar ve arayuze yayimlar (degismez kopya; arayuz eskisini cizmeye devam edebilir)
void DoLayout(PageState& p) {
    p.layoutQueued = false;
    p.layoutStale = false;
    std::shared_ptr<DWriteMeasurer> tm = g_measurer;
    if (!p.doc || !tm) return;
    float vw = p.viewW, vh = p.viewH;
    auto L = std::make_shared<PageLayout>();
    LayoutPage(*p.doc, p.styles, std::max(200.f, vw), *tm, *L, p.images.get(), vh);
    L->viewW = vw;
    p.layout = L;
    {
        std::lock_guard<std::mutex> g(p.pubMu);
        p.pubLayout = L;
    }
    if (p.ready && p.active && !p.layoutPosted.exchange(true)) {
        int pid = p.id;
        PostUi([pid]() {
            PageState* pp = PageById(pid);
            if (!pp) return;
            pp->layoutPosted = false;
            if (IsCurrentPage(pid)) g_view.SetLayout(pp->PubLayout(), true);
        });
    }
}

// Stil yeniden hesaplamasi en fazla ~20/sn (DOM degisiklikleri, gelen CSS/resimler)
void RequestRestyle(PageState& p, double ms) {
    if (p.styleQueued) return;
    p.styleQueued = true;
    p.styleDue = NowMs() + ms;
}

void Restyle(PageState& p, bool fetchMissing) {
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
            bool blocked;
            if (!SubresourceAllowed(u, p.secure, blocked, p.fileDir, p.localOrigin)) { if (blocked) p.blocked++; p.cssCache[u] = L""; continue; }
            p.cssPending.insert(u);
            int id = p.id;
            auto tok = p.token;
            std::wstring docRef = p.url;
            RunThread([u, id, tok, docRef]() {
                FetchOptions ro = SubresourceOpts(docRef, u);
                FetchResult cf = Fetch(u, kMaxCss, tok.get(), id, &ro);
                std::wstring text = cf.ok && cf.status < 400 ? DecodeBody(cf.body, cf.contentType) : L"";
                PostPageId(id, [u, text](PageState& p) {
                    p.cssCache[u] = text;
                    p.cssPending.erase(u);
                    // JS ile eklenen <link>: CSS geldi -> 'load' (loadCSS / onload="this.media='all'" kaliplari)
                    if (p.rt && p.ready) { p.rt->FireLinkLoads(&u); AfterJs(p); }
                    if (p.active) RequestRestyle(p, 30);
                    else p.needRestyle = true;
                });
            });
        }
    }
    ScanImages(p);
}

Node* NodeById(PageState& p, int id) {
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

// Her JS gorevinden sonra: DOM degistiyse yeniden stil (en fazla ~20/sn), gezinme istekleri, baslik
void AfterJs(PageState& p) {
    if (p.rt) {
        if (!p.rt->pendingNav.empty()) {
            std::wstring nav;
            nav.swap(p.rt->pendingNav);
            PageNavigate(p, nav, NavPush, nullptr);
            return;
        }
        if (p.rt->dirty) RequestRestyle(p, 50);
        if (p.doc && p.doc->title != p.title) {
            p.SetTitle(p.doc->title);
            PostTitle(p);
        }
    }
    PostStatus(p);
}

// ---------------- Resimler ----------------

struct ImageResult { std::wstring url; UINT w = 0, h = 0; float natW = 0, natH = 0; std::vector<uint8_t> px; bool ok = false, blocked = false; };

void OnImageResult(PageState& p, ImageResult& r);

void PumpImages(PageState& p) {
    while (p.imagesInFlight < 6 && !p.imageQueue.empty()) {
        std::wstring u = p.imageQueue.front();
        p.imageQueue.erase(p.imageQueue.begin());
        p.imagesInFlight++;
        int id = p.id;
        bool secure = p.secure;
        bool localOrigin = p.localOrigin;
        std::wstring fileDir = p.fileDir;
        // satir ici SVG: metni is parcacigina ver
        std::wstring svgText;
        uint32_t svgColor = 0xFF000000;
        {
            std::lock_guard<std::recursive_mutex> lk(p.images->Mu());
            auto sit = p.images->svgSource.find(u);
            if (sit != p.images->svgSource.end()) {
                svgText.swap(sit->second);
                p.images->svgSource.erase(sit);
                auto cit = p.images->svgColor.find(u);
                if (cit != p.images->svgColor.end()) svgColor = cit->second;
            }
        }
        auto tok = p.token;
        RunThread([u, id, secure, localOrigin, fileDir, svgText, svgColor, tok]() {
            std::shared_ptr<ImageResult> r(new ImageResult());
            r->url = u;
            std::string bytes;
            if (!svgText.empty()) {
                uint32_t W = 0, H = 0;
                r->ok = RasterizeSvg(svgText, 2.f, svgColor, W, H, r->natW, r->natH, r->px);
                r->w = W; r->h = H;
            } else if (StartsWith(ToLower(u.substr(0, 5)), L"data:")) {
                DecodeDataUrl(u, bytes);
            } else {
                bool blocked;
                if (SubresourceAllowed(u, secure, blocked, fileDir, localOrigin)) {
                    FetchResult f = Fetch(u, kMaxImage, tok.get(), id);
                    if (f.ok && f.status < 400) bytes.swap(f.body);
                } else r->blocked = blocked;
            }
            if (!bytes.empty()) r->ok = DecodeImage(bytes, r->w, r->h, r->px, &r->natW, &r->natH);
            PostPageId(id, [r](PageState& p) { OnImageResult(p, *r); });
        });
    }
}

void OnImageResult(PageState& p, ImageResult& r) {
    p.imagesInFlight = std::max(0, p.imagesInFlight - 1);
    if (r.blocked) p.blocked++;
    p.images->SetResult(r.url, r.ok, r.w, r.h, r.natW, r.natH, r.px);
    PumpImages(p);
    if (r.ok) {
        if (p.active) RequestRestyle(p, p.imagesInFlight ? 120 : 30);
        else p.needRestyle = true;
    }
    PostStatus(p);
}

// FNV-1a (satir ici SVG anahtari icin)
uint64_t Hash64(const std::wstring& t) {
    uint64_t h = 1469598103934665603ull;
    for (wchar_t c : t) { h ^= uint64_t(c); h *= 1099511628211ull; }
    return h;
}

// images->Mu() kilitliyken cagrilir
void QueueImage(PageState& p, const std::wstring& u) {
    ImageStore& im = *p.images;
    if (u.empty() || im.map.count(u) || im.map.size() >= 1200) return;
    std::wstring lu = ToLower(u.substr(0, std::min<size_t>(u.size(), 12)));
    if (!StartsWith(lu, L"data:") && !StartsWith(lu, L"http") && !StartsWith(lu, L"file:")) return;
    im.map[u].state = 0;
    p.imageQueue.push_back(u);
}

void QueueCssImages(PageState& p, const Style& s) {
    if (s.bgImage) QueueImage(p, s.bgImage->url);
    if (s.mask) QueueImage(p, s.mask->url);
    if (s.pseudo) {
        for (auto* ps : {s.pseudo->before.get(), s.pseudo->after.get()}) {
            if (!ps) continue;
            if (ps->bgImage) QueueImage(p, ps->bgImage->url);
            if (ps->mask) QueueImage(p, ps->mask->url);
        }
    }
}

void ScanImages(PageState& p) {
    if (!p.doc) return;
    {
        ImageStore& im = *p.images;
        std::lock_guard<std::recursive_mutex> lk(im.Mu());
        im.svgKeys.clear();
        std::vector<Node*> st{p.doc->root.get()};
        while (!st.empty()) {
            Node* n = st.back();
            st.pop_back();
            if (n->kind == Node::Elem) {
                bool shown = n->id >= 0 && size_t(n->id) < p.styles.size() && p.styles[size_t(n->id)].display != Style::None;
                if (n->id >= 0 && size_t(n->id) < p.styles.size() && !shown) continue;
                if (shown) QueueCssImages(p, p.styles[size_t(n->id)]);
                if (n->name == L"img" || (n->name == L"input" && n->Attr(L"type") && ToLower(*n->Attr(L"type")) == L"image")) {
                    if (shown) QueueImage(p, im.UrlOf(n));
                } else if (n->name == L"svg") {
                    if (shown) {
                        std::wstring markup = SerializeHTML(n, true);
                        if (markup.size() < 2u * 1024 * 1024) {
                            uint32_t color = p.styles[size_t(n->id)].color;
                            wchar_t buf[48];
                            swprintf(buf, 48, L"svg:%016llx:%08x", (unsigned long long)Hash64(markup), color);
                            std::wstring key = buf;
                            im.svgKeys[n] = key;
                            if (!im.map.count(key) && im.map.size() < 1200) {
                                im.map[key].state = 0;
                                im.svgSource[key] = markup;
                                im.svgColor[key] = color;
                                p.imageQueue.push_back(key);
                            }
                        }
                    }
                    continue; // SVG icerigi ayrica taranmaz
                }
            }
            for (auto& k : n->kids) st.push_back(k.get());
            if (n->shadow) st.push_back(n->shadow.get());
        }
    }
    PumpImages(p);
}

// ---------------- Dinamik betikler ----------------

struct ScriptResult { Node* node; std::wstring url, text; bool ok; };

void OnScriptResult(PageState& p, const ScriptResult& r) {
    if (!p.rt || p.killed) return;
    if (r.ok) {
        std::wstring stype = (r.node && r.node->Attr(L"type")) ? ToLower(Trim(*r.node->Attr(L"type"))) : L"";
        if (stype == L"module") p.rt->RunModule(r.text, r.url, r.node);
        else p.rt->RunScript(r.text, r.url, r.node);
    }
    else PageLog(&p, 1, std::wstring(i18n::Get(i18n::StringId::ScriptLoadFailed)) + r.url);
    if (!p.rt) return;
    p.rt->ScriptLoaded(r.node, r.ok);
    if (p.active) AfterJs(p);
    else if (p.rt->dirty) p.needRestyle = true;
}

void FetchScript(PageState* p, Node* node, const std::wstring& url) {
    bool blocked;
    if (!SubresourceAllowed(url, p->secure, blocked, p->fileDir, p->localOrigin)) {
        if (blocked) { p->blocked++; PageLog(p, 0, L"[engellendi] " + url); }
        auto res = std::make_shared<ScriptResult>(ScriptResult{node, url, L"", false});
        p->Post([p, res]() { OnScriptResult(*p, *res); });
        return;
    }
    int id = p->id;
    auto tok = p->token;
    std::wstring docRef = p->url;
    RunThread([node, url, id, tok, docRef]() {
        FetchOptions ro = SubresourceOpts(docRef, url);
        FetchResult f = Fetch(url, kMaxScript, tok.get(), id, &ro);
        bool good = f.ok && f.status < 400 && !f.truncated;   // yarim kalan betik calistirilmaz
        auto res = std::make_shared<ScriptResult>(ScriptResult{node, url, good ? DecodeBody(f.body, f.contentType) : L"", good});
        PostPageId(id, [res](PageState& p) { OnScriptResult(p, *res); });
    });
}

void PageRequestScript(PageState* p, Node* node, const std::wstring& url) {
    if (!p) return;
    if (!p->ready || !p->active) { p->pendingScripts.emplace_back(node, url); return; }
    FetchScript(p, node, url);
}

// ---------------- Formlar ----------------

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

bool JsOn(const PageState& p) { return p.rt && !p.killed; }

void PageSubmit(PageState* p, Node* form, Node* submitter, bool fromScript) {
    if (!p || !p->ready || !form) return;
    if (!fromScript && JsOn(*p)) {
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
    Url cur = ParseUrl(p->url), dst = ParseUrl(action);
    if (!dst.ok) return;
    if (dst.scheme != L"http" && dst.scheme != L"https") {
        if (!(dst.scheme == L"file" && !p->fileDir.empty() && StartsWith(ToLower(dst.ToString()), ToLower(p->fileDir)))) return;
    }
    if (post) {
        FetchOptions opt;
        opt.method = L"POST";
        opt.body = ToUtf8(q);
        opt.contentType = L"application/x-www-form-urlencoded";
        if (IsSameOrigin(cur, dst)) opt.referer = cur.Origin() + L"/"; // bazi siteler CSRF icin ister (yalnizca koken)
        PageNavigate(*p, action, NavPush, &opt);
    } else {
        size_t qm = action.find(L'?');
        if (qm != std::wstring::npos) action = action.substr(0, qm);
        size_t hs = action.find(L'#');
        if (hs != std::wstring::npos) action = action.substr(0, hs);
        PageNavigate(*p, action + L"?" + q, NavPush, nullptr);
    }
}

Node* FormOf(Node* n) {
    for (Node* p = n; p; p = p->parent) if (p->kind == Node::Elem && p->name == L"form") return p;
    return nullptr;
}

// ---------------- Etkilesim (sekme is parcacigi) ----------------

void Unfocus(PageState& p) {
    p.focused = nullptr;
    p.focusKind = 0;
    PostFocus(p, -1);
}

void FocusField(PageState& p, Node* c) {
    p.focused = c;
    p.focusKind = c->name == L"textarea" ? 2 : 1;
    PostFocus(p, c->id);
}

void PageLinkHref(PageState& p, const std::wstring& href, bool ctrl, bool shift) {
    std::wstring h = Trim(href);
    if (StartsWith(ToLower(h), L"meros-allow-http:")) {
        if (!p.internal) return; // yalnizca kendi uyari sayfamiz bu izni verebilir
        Url u = ParseUrl(h.substr(17));
        if (u.ok && u.scheme == L"http") {
            std::wstring host = u.host, target = u.ToString();
            int pid = p.id;
            PostUi([pid, host, target]() {
                g_httpAllowed.insert(host);
                Tab* t = TabOfPageId(pid);
                if (t) Navigate(target, NavPush, nullptr, false, t);
            });
        }
        return;
    }
    if (StartsWith(ToLower(h), L"meros-yt-play:")) {
        // Yalnizca merOS YouTube gorunumunun kendi "oynat" dugmesi; hedef her zaman youtube.com/watch
        std::wstring target;
        if ((p.ytLite || p.ytHybrid) && YouTubeExternalTarget(h, target))
            PostUi([target]() { ShellExecuteW(g_frame, L"open", target.c_str(), nullptr, nullptr, SW_SHOWNORMAL); });
        return;
    }
    if (h.empty() || h[0] == L'#') return;
    if (StartsWith(ToLower(h), L"javascript:")) return;
    std::wstring abs = ResolveUrl(p.base, h);
    if (ctrl) { PostUi([abs, shift]() { OpenTab(abs, shift, false); }); return; }   // Ctrl+tik: arka plan sekmesi
    PageNavigate(p, abs, NavPush, nullptr);
}

void PageClick(PageState& p, int nodeId, int link, bool ctrl, bool shift, float docX = -1, float docY = -1) {
    Node* n = NodeById(p, nodeId);
    const PageLayout* L = p.layout.get();
    if (!n) {
        Unfocus(p);
        if (L && link >= 0 && size_t(link) < L->links.size()) PageLinkHref(p, L->links[size_t(link)], ctrl, shift);
        return;
    }
    bool allowDefault = true;
    if (JsOn(p)) {
        allowDefault = docX >= 0 ? p.rt->DispatchClickAt(n, docX, docY - p.scrollY.load(), docX, docY) : p.rt->DispatchClick(n);
        if (!p.rt->pendingNav.empty()) { AfterJs(p); return; }
    }
    if (p.quit) return;
    bool js = JsOn(p);
    if (allowDefault) {
        bool handled = false;
        for (Node* c = n; c && !handled; c = c->parent ? c->parent : (c->kind == Node::Shadow ? c->host : nullptr)) {
            if (c->kind != Node::Elem) continue;
            const std::wstring& t = c->name;
            if (t == L"a" && c->Attr(L"href")) { Unfocus(p); PageLinkHref(p, *c->Attr(L"href"), ctrl, shift); return; }
            if (t == L"video" && c->Attr(L"controls") && js) { js::MediaTogglePlay(*p.rt, c); AfterJs(p); return; }   // yerlesik denetimler: tikla oynat/duraklat
            if (t == L"input") {
                std::wstring type = c->Attr(L"type") ? ToLower(*c->Attr(L"type")) : L"text";
                if (type == L"checkbox") { c->checked = !IsChecked(c); c->dirtyChecked = true; handled = true; if (js) p.rt->DispatchSimple(c, L"change", true); }
                else if (type == L"radio") {
                    Node* f = FormOf(c);
                    std::wstring nm = c->Attr(L"name") ? *c->Attr(L"name") : L"";
                    std::vector<Node*> st{f ? f : p.doc->root.get()};
                    while (!st.empty()) {
                        Node* x = st.back();
                        st.pop_back();
                        if (x->name == L"input" && x->Attr(L"name") && *x->Attr(L"name") == nm) { x->checked = false; x->dirtyChecked = true; }
                        for (auto& k : x->kids) st.push_back(k.get());
                    }
                    c->checked = true;
                    c->dirtyChecked = true;
                    handled = true;
                    if (js) p.rt->DispatchSimple(c, L"change", true);
                } else if (type == L"submit" || type == L"image") { Unfocus(p); PageSubmit(&p, FormOf(c), c, false); return; }
                else if (type == L"button" || type == L"reset" || type == L"hidden") handled = true;
                else {
                    FocusField(p, c);
                    if (js) p.rt->DispatchSimple(c, L"focus", false);
                    AfterJs(p);
                    return;
                }
            } else if (t == L"textarea") {
                FocusField(p, c);
                AfterJs(p);
                return;
            } else if (t == L"button") {
                std::wstring type = c->Attr(L"type") ? ToLower(*c->Attr(L"type")) : L"submit";
                if (type == L"submit" && FormOf(c)) { Unfocus(p); PageSubmit(&p, FormOf(c), c, false); return; }
                handled = true;
            } else if (t == L"select") {
                // sonraki secenege gec (basit acilir liste)
                std::vector<Node*> opts;
                std::vector<Node*> st{c};
                while (!st.empty()) {
                    Node* x = st.back();
                    st.pop_back();
                    if (x->name == L"option") opts.push_back(x);
                    for (size_t i = x->kids.size(); i-- > 0;) st.push_back(x->kids[i].get());
                }
                if (!opts.empty()) {
                    size_t cur = 0;
                    for (size_t i = 0; i < opts.size(); i++) if (opts[i]->Attr(L"selected")) cur = i;
                    for (auto* o : opts) for (size_t i = 0; i < o->attrs.size(); i++) if (o->attrs[i].first == L"selected") { o->attrs.erase(o->attrs.begin() + long(i)); break; }
                    opts[(cur + 1) % opts.size()]->attrs.emplace_back(L"selected", L"");
                    c->dirtyValue = false;
                    if (js) p.rt->DispatchSimple(c, L"change", true);
                }
                handled = true;
            } else if (t == L"label") {
                Node* target = nullptr;
                if (auto* f = c->Attr(L"for")) {
                    std::vector<Node*> st{p.doc->root.get()};
                    while (!st.empty() && !target) {
                        Node* x = st.back();
                        st.pop_back();
                        if (x->idAttr == *f) target = x;
                        for (auto& k : x->kids) st.push_back(k.get());
                    }
                }
                if (target && target != n) { PageClick(p, target->id, -1, ctrl, shift); return; }
            }
        }
    }
    if (L && link >= 0 && allowDefault && size_t(link) < L->links.size()) { PageLinkHref(p, L->links[size_t(link)], ctrl, shift); return; }
    Unfocus(p);
    if (p.rt) p.rt->dirty = true;
    AfterJs(p);
    p.layoutQueued = true;
}

void EditFocused(PageState& p, const std::wstring& insert, bool backspace) {
    Node* n = p.focused;
    if (!n) return;
    if (!n->dirtyValue) { n->value = FieldValue(n); n->dirtyValue = true; }
    if (backspace) {
        if (!n->value.empty()) {
            size_t cut = 1;
            if (n->value.size() >= 2 && n->value.back() >= 0xDC00 && n->value.back() <= 0xDFFF) cut = 2;
            n->value.erase(n->value.size() - cut);
        }
    } else {
        if (n->value.size() + insert.size() > 100000) return;
        n->value += insert;
    }
    p.layoutQueued = true;
    if (JsOn(p)) { p.rt->DispatchSimple(n, L"input", true); AfterJs(p); }
}

void PageChar(PageState& p, wchar_t ch) {
    if (!p.focused) return;
    if (ch == 8) { EditFocused(p, L"", true); return; }
    if (ch == L'\r') {
        if (p.focused->name == L"textarea") EditFocused(p, L"\n", false);
        return;
    }
    if (ch < 32) return;
    EditFocused(p, std::wstring(1, ch), false);
}

// Odakli alanda ozel tuslar (arayuz hangi tuslarin buraya gelecegine karar verir; pano arayuzde okunur)
void PageKey(PageState& p, UINT vk, const std::wstring& clip) {
    Node* n = p.focused;
    if (!n) return;
    if (vk == VK_ESCAPE || vk == VK_TAB) { Unfocus(p); return; }
    if (vk == VK_RETURN && n->name != L"textarea") {
        if (JsOn(p)) {
            bool ok = p.rt->DispatchKey(n, L"keydown", L"Enter");
            p.rt->DispatchSimple(n, L"change", true);
            if (!ok || !p.rt->pendingNav.empty()) { AfterJs(p); return; }
        }
        if (Node* f = FormOf(n)) { Unfocus(p); PageSubmit(&p, f, nullptr, false); }
        else AfterJs(p);
        return;
    }
    if (vk == 'V') {
        std::wstring s = clip;
        if (n->name != L"textarea") for (auto& c : s) if (c == L'\r' || c == L'\n') c = L' ';
        EditFocused(p, s.substr(0, 20000), false);
    }
}

// getBoundingClientRect: sekmenin kendi son yerlesiminden
// Dugumun kutusu mevcut yerlesimden (yeniden yerlesim yapmadan). Box isaretcisi indeksle O(1).
static bool NodeRectFromLayout(PageState* p, const Node* n, double& x, double& y, double& w, double& h) {
    if (!p->layout) return false;
    const PageLayout* L = p->layout.get();
    if (p->boxIdxOf != L) {
        p->boxIdx.clear();
        for (size_t i = 0; i < L->items.size(); i++) {
            const DisplayItem& d = L->items[i];
            if (d.kind == DisplayItem::Box && d.node >= 0) p->boxIdx.emplace(d.node, i);
        }
        p->boxIdxOf = L;
    }
    auto it = p->boxIdx.find(n->id);
    if (it != p->boxIdx.end() && it->second < L->items.size()) {
        const DisplayItem& d = L->items[it->second];
        x = d.x; y = d.y - p->scrollY.load(); w = d.w; h = d.h;
        return true;
    }
    return false;
}

// getComputedStyle icin: yerlesimi zorlamadan (eski olabilir) kutu
bool PageNodeRectNoLayout(PageState* p, const Node* n, double& x, double& y, double& w, double& h) {
    if (!p || !n) return false;
    return NodeRectFromLayout(p, n, x, y, w, h);
}

bool PageNodeRect(PageState* p, const Node* n, double& x, double& y, double& w, double& h) {
    if (!p || !n) return false;
    if ((!p->layout || p->layoutStale || (p->rt && p->rt->dirty)) && p->doc && g_measurer) {
        StyleSheet sheet;
        float vw = p->viewW.load(), vh = p->viewH.load();
        BuildSheet(*p, sheet, nullptr, vw, vh);
        p->styles = ComputeStyles(*p->doc, sheet, MakeCtx(*p, vw, vh));
        p->styleW = vw;
        if (p->rt) p->rt->dirty = false;
        DoLayout(*p);
        p->layoutStale = false;
    }
    if (!p->layout) return false;
    // blok kutusu varsa dogrudan onu kullan (kenarlik kutusu); alt agac taranmaz
    if (NodeRectFromLayout(p, n, x, y, w, h)) return true;
    std::unordered_set<int> ids;
    std::vector<const Node*> st{n};
    while (!st.empty() && ids.size() < 200000) {
        const Node* c = st.back();
        st.pop_back();
        ids.insert(c->id);
        for (auto& k : c->kids) st.push_back(k.get());
    }
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    for (const auto& d : p->layout->items) {
        if (d.node < 0 || !ids.count(d.node) || d.kind == DisplayItem::Box) continue;
        x0 = std::min(x0, d.x); y0 = std::min(y0, d.y);
        x1 = std::max(x1, d.x + d.w); y1 = std::max(y1, d.y + d.h);
    }
    if (x1 < x0) {
        if (n->name == L"html" || n->name == L"body") {
            x = 0; y = 0; w = p->viewW.load(); h = std::max(p->layout->height, p->viewH.load());
            return true;
        }
        return false;
    }
    x = x0;
    y = y0 - p->scrollY.load();
    w = x1 - x0;
    h = y1 - y0;
    return true;
}

bool PageHost::NodeRectNoLayout(const Node* n, double& x, double& y, double& w, double& h) { return PageNodeRectNoLayout(page, n, x, y, w, h); }

// getComputedStyle: gerekirse yeniden stil hesapla, dugumun hesaplanmis stili
const Style* PageHost::NodeStyle(const Node* n) {
    PageState* p = page;
    if (!p || !n || !p->doc || n->id < 0) return nullptr;
    // Tam stil hesabi pahali: sayfalar (YouTube) getComputedStyle'i dongude binlerce kez cagirir.
    // Yalnizca stil yoksa ya da sayfa degistiyse ve son hesaptan 400 ms gectiyse yeniden hesapla;
    // aksi halde son hesaplanan stil (biraz eski olabilir). 'dirty' bayragina dokunulmaz: olagan
    // yeniden stil/yerlesim/cizim akisi aynen calisir.
    double now = NowMs();
    bool need = p->styles.empty() || size_t(n->id) >= p->styles.size();
    if (need || (p->rt && p->rt->dirty)) {
        if (now - p->lastCompStyleMs > 400) {
            StyleSheet sheet;
            float vw = p->viewW.load(), vh = p->viewH.load();
            BuildSheet(*p, sheet, nullptr, vw, vh);
            p->styles = ComputeStyles(*p->doc, sheet, MakeCtx(*p, vw, vh));
            p->styleW = vw;
            p->byId.clear();
            p->lastCompStyleMs = NowMs();
        }
    }
    if (size_t(n->id) >= p->styles.size()) return nullptr;
    return &p->styles[size_t(n->id)];
}

void PageSetUrl(PageState* p, const std::wstring& url) {
    if (!p || !p->ready) return;
    Url u = ParseUrl(url);
    Url cur = ParseUrl(p->url);
    if (!IsSameOrigin(u, cur)) return; // pushState yalnizca ayni HTTP(S) koken
    p->SetUrl(url);
    int pid = p->id;
    PostUi([pid, url]() {
        Tab* t = TabOfPageId(pid);
        if (!t) return;
        if (t->histIdx >= 0 && size_t(t->histIdx) < t->history.size()) t->history[size_t(t->histIdx)] = url;
        if (t == &CurTab()) SetWindowTextW(g_addr, url.c_str());
    });
}

// Sekme on plana geldi (arayuz gorunume bagladi)
void PageActivate(PageState& p) {
    if (!p.doc) return;
    if (p.needRestyle || p.styleQueued || std::fabs(p.viewW - p.styleW) > 1.f) { p.needRestyle = false; Restyle(p, true); }
    else {
        ScanImages(p);
        if (!p.layout || std::fabs(p.layout->viewW - p.viewW) > 0.5f) p.layoutQueued = true;
    }
    bool first = !p.activated;
    p.activated = true;
    if (JsOn(p)) {
        if (!p.rt->pendingNav.empty()) { AfterJs(p); return; }
        for (auto& ps : p.pendingScripts) FetchScript(&p, ps.first, ps.second);
        p.pendingScripts.clear();
        if (first) {
            p.rt->FireLoadEvents();
            if (p.rt->dirty) Restyle(p, true);
        }
        AfterJs(p);
    } else {
        PostStatus(p);
    }
}

// Gorunur alan degisti (pencere boyutu / yakinlastirma)
void PageResized(PageState& p) {
    p.layoutQueued = true;
    if (std::fabs(p.viewW - p.styleW) > 1.f) RequestRestyle(p, 120);
}

// ---------------- Sekme is parcacigi: olay dongusu ----------------

void RunPageTask(PageState& p, const std::function<void()>& f) {
    long long t = (long long)GetTickCount64();
    p.busySince = t ? t : 1;
    try {
        f();
    } catch (const std::bad_alloc&) {
        PageLog(&p, 2, L"Bellek yetersiz: görev durduruldu");
    } catch (...) {
        PageLog(&p, 2, L"Beklenmeyen hata: görev durduruldu");
    }
    p.busySince = 0;
}

// Gorevler (arayuz olaylari, ag sonuclari), zamanlayicilar (yalnizca on plandayken), kisitlamali
// stil ve yerlesim. Bir gorev uzun surerse yalnizca bu sekme bekler.
void PageLoop(PageState& p) {
    while (!p.quit) {
        double wait = -1;
        bool fg = p.active;
        if (fg && JsOn(p)) {
            double due = p.rt->NextTimerDue();
            if (due >= 0) wait = std::max(4.0, due - p.rt->Now());
        }
        if (fg && p.styleQueued) {
            double w2 = std::max(0.0, p.styleDue - NowMs());
            wait = wait < 0 ? w2 : std::min(wait, w2);
        }
        if (fg && p.layoutQueued) wait = 0;
        std::deque<std::function<void()>> tasks;
        {
            std::unique_lock<std::mutex> lk(p.qmu);
            if (p.q.empty() && !p.quit && wait != 0) {
                if (wait < 0) p.qcv.wait(lk);
                else p.qcv.wait_for(lk, std::chrono::milliseconds((long long)std::ceil(wait)));
            }
            tasks.swap(p.q);
        }
        for (auto& t : tasks) {
            if (p.quit) break;
            RunPageTask(p, t);
        }
        if (p.quit) break;
        fg = p.active;
        if (fg && JsOn(p)) {
            double due = p.rt->NextTimerDue();
            if (due >= 0 && due <= p.rt->Now()) RunPageTask(p, [&p]() { p.rt->RunDueTimers(p.rt->Now()); AfterJs(p); });
        }
        if (fg && p.styleQueued && NowMs() >= p.styleDue) RunPageTask(p, [&p]() { Restyle(p, true); });
        if (fg && p.layoutQueued) RunPageTask(p, [&p]() { DoLayout(p); });
    }
}

void OnPageReady(PagePtr p);

// Sayfa is parcacigi: yukle, sekmeye ver, sonra sekme kapanana / yeni sayfa gelene kadar olay dongusu
void LoadJob(Job job) {
    PagePtr sp = std::make_shared<PageState>();
    PageState* p = sp.get();
    p->id = job.id;
    p->tabUid = job.tabUid;
    p->token = job.token;
    p->mode = job.mode;
    p->SetUrl(job.url);
    p->base = job.url;
    p->host.page = p;
    p->viewW = float(job.viewW);
    p->viewH = float(job.viewH);
    g_pageThreads++;
    {
        std::lock_guard<std::mutex> g(g_pagesMu);
        g_pages[p->id] = sp;
    }
    bool ok = false;
    try {
        ok = LoadPage(job, p);
    } catch (...) {
        ok = false;
    }
    if (ok && !p->quit && !g_shuttingDown) {
        p->ready = true;
        PostUi([sp]() { OnPageReady(sp); });
        PageLoop(*p);
    }
    // temizlik bu is parcaciginda: merJS, DOM ve oynaticilar sekmeyle birlikte kapanir
    p->quit = true;
    {
        std::lock_guard<std::mutex> g(p->qmu);
        p->q.clear();
    }
    try {
        p->rt.reset();
        p->doc.reset();
        p->styles.clear();
        p->layout.reset();
    } catch (...) {}
    {
        std::lock_guard<std::mutex> g(g_pagesMu);
        auto it = g_pages.find(p->id);
        if (it != g_pages.end() && it->second.lock().get() == p) g_pages.erase(it);
    }
    g_pageThreads--;
}


// ---------------- Gezinme ----------------

std::wstring NormalizeInput(const std::wstring& in) {
    std::wstring t = Trim(in);
    if (t.empty()) return L"";
    std::wstring lower = ToLower(t);
    if (StartsWith(lower, L"about:")) return lower;
    if (t.size() >= 3 && iswalpha(t[0]) && t[1] == L':' && (t[2] == L'\\' || t[2] == L'/')) {
        std::wstring f = t;
        for (auto& c : f) if (c == L'\\') c = L'/';
        return L"file:///" + f;
    }
    if (lower.find(L"://") != std::wstring::npos) return t;
    bool looksLikeHost = t.find(L' ') == std::wstring::npos &&
                         (t.find(L'.') != std::wstring::npos || StartsWith(lower, L"localhost"));
    if (!looksLikeHost) return L"https://html.duckduckgo.com/html/?q=" + UrlEncodeComponent(t);
    return L"https://" + t;
}

// ---------------- Arayuz: durum, gezinme ----------------

void UpdateStatus() {
    std::wstring s = g_hoverText;
    if (s.empty() && CurPage()) {
        PageState& p = *CurPage();
        std::wstring right;
        if (int b = p.blocked.load()) {
            wchar_t trk[64];
            swprintf(trk, 64, i18n::Get(i18n::StringId::BlockedTrackers), b);
            right += trk;
        }
        if (p.js) {
            if (p.killed) {
                right += T(L"  ·  Betikler durduruldu", L"  ·  Scripts stopped");
            } else if (int e = p.jsErrors.load()) {
                wchar_t errs[64];
                swprintf(errs, 64, i18n::Get(i18n::StringId::JsErrors), e);
                right += errs;
            } else {
                right += i18n::Get(i18n::StringId::JsOk);
            }
        } else {
            right += i18n::Get(i18n::StringId::JsDisabled);
        }
        if (int im = p.imagesInFlight.load()) {
            wchar_t imgb[64];
            swprintf(imgb, 64, i18n::Get(i18n::StringId::LoadingImages), im);
            right = imgb + right;
        }
        s = right;
    }
    SetWindowTextW(g_status, s.c_str());
}

void SetStatus(const std::wstring& s) { g_hoverText = s; UpdateStatus(); }

void UpdateButtons() {
    EnableWindow(g_back, CurTab().histIdx > 0);
    EnableWindow(g_fwd, CurTab().histIdx >= 0 && CurTab().histIdx + 1 < int(CurTab().history.size()));
    if (g_back) InvalidateRect(g_back, nullptr, FALSE);
    if (g_fwd) InvalidateRect(g_fwd, nullptr, FALSE);
}

void StartJob(Job job, Tab* tab = nullptr) {
    if (!tab) tab = &CurTab();
    InterruptLoading(tab->nav->load());   // ayni sekmenin onceki (bitmemis) yuklemesinin betiklerini kes
    job.id = ++g_navId;
    job.tabUid = tab->uid;
    job.token = tab->nav;
    tab->nav->store(job.id);   // sekmenin onceki yuklemesi iptal
    tab->loading = true;
    tab->loadingUrl = job.url;
    job.js = g_jsEnabled;
    job.ytLite = g_ytLiteMode;
    job.viewW = g_view.ViewW();
    job.viewH = g_view.ViewH();
    if (tab == &CurTab()) {
        KillTimer(g_frame, T_REFRESH);
        SetStatus(std::wstring(i18n::Get(i18n::StringId::Loading)) + job.url);
    }
    InvalidateTabs();
    RunThread([job]() { LoadJob(job); });
}

// fromUser: adres cubugu, komut satiri ya da gecmis. Web sayfalari yerel dosyalara gidemez.
void Navigate(const std::wstring& input, NavMode mode, const FetchOptions* opt = nullptr, bool fromUser = false, Tab* tab = nullptr) {
    std::wstring target = NormalizeInput(input);
    if (target.empty()) return;
    // yerel dosya izni: istegi yapan sayfa (sekmenin kendi sayfasi; yeni sekmede acan sayfa)
    const PageState* opener = (tab && tab->page) ? tab->page.get() : CurPage().get();
    Job job;
    job.mode = mode;
    if (opt) job.opt = *opt;
    Url u = ParseUrl(target);
    if (!u.ok) {
        job.url = L"about:hata";
        job.inlineHtml = MessagePage(i18n::Get(i18n::StringId::InvalidAddressTitle), i18n::Get(i18n::StringId::InvalidAddressBody), target);
    } else if (u.scheme == L"file" && !fromUser && !(opener && !opener->fileDir.empty() && StartsWith(ToLower(u.ToString()), ToLower(opener->fileDir)))) {
        // yerel sayfa yalnizca kendi klasorundeki dosyalara gidebilir; web sayfalari hicbirine
        job.url = L"about:engellendi";
        job.inlineHtml = MessagePage(T(L"Engellendi", L"Blocked"), T(L"Bu sayfa bilgisayarındaki bu dosyayı açamaz.", L"This page can't open that file on your computer."), target);
    } else if (u.scheme == L"about" && !fromUser && !(opener && opener->internal) && ToLower(u.ToString()) != L"about:blank") {
        // dis web sayfalari dahili ayar sayfalarina (about:lang, about:youtube vb.) yonlendiremez
        job.url = L"about:engellendi";
        job.inlineHtml = MessagePage(T(L"Engellendi", L"Blocked"), T(L"Web sayfaları dahili tarayıcı sayfalarını açamaz.", L"Web pages cannot open internal browser pages."), target);
    } else if (u.scheme == L"file") {
        job.url = u.ToString();
    } else if (IsYouTubeUrl(u.ToString())) {
        job.url = NormalizeYouTubeUrl(u.ToString());
    } else if (u.scheme != L"http" && u.scheme != L"https" && u.scheme != L"about") {
        job.url = L"about:engellendi";
        wchar_t bbuf[256];
        swprintf(bbuf, 256, i18n::Get(i18n::StringId::BlockedSchemeBody), u.scheme.c_str());
        job.inlineHtml = MessagePage(i18n::Get(i18n::StringId::BlockedSchemeTitle), bbuf, target);
    } else if (u.scheme == L"http" && !g_httpAllowed.count(u.host) && !IsLoopbackHost(u.host)) {
        // HTTPS-Oncelikli mod: once guvenli surum denenir
        Url s = u;
        s.scheme = L"https";
        if (s.port == 80) s.port = 443;
        job.url = s.ToString();
        job.upgradedFromHttp = true;
        job.originalHttp = u.ToString();
    } else {
        job.url = u.ToString();
    }
    if (u.ok && u.hadUserInfo) {
        job.url = L"about:uyari";
        wchar_t sbuf[512];
        swprintf(sbuf, 512, i18n::Get(i18n::StringId::SuspiciousAddressBody), u.host.c_str());
        wchar_t abuf[256];
        swprintf(abuf, 256, i18n::Get(i18n::StringId::SuspiciousAddressAction), u.host.c_str());
        std::wstring link = L"<p><a href=\"https://" + HtmlEscape(u.host) + L"/\">" + abuf + L"</a></p>";
        job.inlineHtml = MessagePage(i18n::Get(i18n::StringId::SuspiciousAddressTitle), sbuf, target, link);
    }
    StartJob(std::move(job), tab);
}

void GoBack() { if (CurTab().histIdx > 0) { CurTab().histIdx--; UpdateButtons(); Navigate(CurTab().history[size_t(CurTab().histIdx)], NavHistory, nullptr, true); } }
void GoForward() { if (CurTab().histIdx + 1 < int(CurTab().history.size())) { CurTab().histIdx++; UpdateButtons(); Navigate(CurTab().history[size_t(CurTab().histIdx)], NavHistory, nullptr, true); } }
void Reload() { if (CurPage()) Navigate(CurPage()->Url(), NavReload, nullptr, true); }

// ---------------- Arayuz: gorunum olaylari -> sekme is parcacigi ----------------
// Tiklama, yazma, tuslar kuyruga girer; sekme mesgulse (betik calisiyor) sirasi gelince islenir.

PageState* CurRaw() { return CurPage() ? CurPage().get() : nullptr; }

void OnViewClick(int nodeId, int link, bool ctrl, float x, float y) {
    PageState* p = CurRaw();
    if (!p) return;
    bool shift = GetKeyState(VK_SHIFT) < 0;
    p->MarkInput();
    p->Post([p, nodeId, link, ctrl, shift, x, y]() { p->inputSince = 0; PageClick(*p, nodeId, link, ctrl, shift, x, y); });
}

void OnViewChar(wchar_t ch) {
    PageState* p = CurRaw();
    if (!p || g_view.FocusNode() < 0) return;
    p->MarkInput();
    p->Post([p, ch]() { p->inputSince = 0; PageChar(*p, ch); });
}

bool OnViewKey(UINT vk) {
    PageState* p = CurRaw();
    if (!p || g_view.FocusNode() < 0) return false;
    bool ctrlV = vk == 'V' && GetKeyState(VK_CONTROL) < 0;
    bool enter = vk == VK_RETURN && p->focusKind.load() != 2;   // textarea'da Enter yeni satirdir (WM_CHAR)
    if (vk != VK_ESCAPE && vk != VK_TAB && !enter && !ctrlV) return false;
    std::wstring clip;
    if (ctrlV && OpenClipboard(g_frame)) {
        if (HANDLE h = GetClipboardData(CF_UNICODETEXT)) {
            if (const wchar_t* t = static_cast<const wchar_t*>(GlobalLock(h))) {
                clip = t;
                GlobalUnlock(h);
            }
        }
        CloseClipboard();
    }
    if (vk == VK_ESCAPE || vk == VK_TAB) g_view.SetFocusNode(-1);   // aninda gorsel geri bildirim
    p->MarkInput();
    p->Post([p, vk, clip]() { p->inputSince = 0; PageKey(*p, vk, clip); });
    return true;
}

// Gorunur alan boyutu degisti: sekme yeni yerlesimi kendi is parcaciginda hesaplar
void RequestViewLayout() {
    PageState* p = CurRaw();
    if (!p) return;
    p->viewW = g_view.ViewW();
    p->viewH = g_view.ViewH();
    p->Post([p]() { PageResized(*p); });
}


// ---------------- Sayfa etkinlestirme (arayuz) ----------------

void LayoutFrame();

// "Sayfa yanit vermiyor" cubugu: gecerli sekmenin bir gorevi kHangMs'den uzun suruyorsa
long long g_hangAck = 0;   // kullanicinin "Bekle" dedigi mesguliyetin baslangici

// Gecerli sekmenin izlenecek sayfasi: yuklenmekte olan (betikleri calisan) sayfa varsa o, yoksa gosterilen
PagePtr WatchedPage() {
    Tab& t = CurTab();
    if (t.loading) {
        PagePtr lp = FindPage(t.nav->load());
        if (lp && !lp->ready) return lp;
    }
    return t.page;
}

void UpdateHangBar() {
    bool show = false;
    if (PagePtr p = WatchedPage()) {
        long long k = p->HangKey();
        show = k && k != g_hangAck;
    }
    if (show == g_hangVisible) return;
    g_hangVisible = show;
    LayoutFrame();
}

void HangWait() {
    if (PagePtr p = WatchedPage()) g_hangAck = p->HangKey();
    UpdateHangBar();
}

// Sayfanin betiklerini durdur: calisan betik kesilir, bundan sonra bu sayfada JS calismaz.
// Sayfa gorunur ve kaydirilabilir kalir; baglantilar ve formlar betiksiz calisir.
void StopPageScripts() {
    PagePtr sp = WatchedPage();
    if (!sp) return;
    PageState* p = sp.get();
    p->killed = true;
    p->interrupt = true;
    g_hangAck = p->HangKey();
    p->Post([p]() {
        PageLog(p, 1, T(L"Sayfa yanıt vermediği için betikleri durduruldu.", L"Page scripts were stopped because the page was not responding."));
        PostStatus(*p);
    });
    UpdateHangBar();
    UpdateStatus();
    InvalidateTabs();
}

// Gecerli sekmeden ayrilirken: kaydirma konumunu sakla, sayfa arka plana (zamanlayicilar durur)
void LeaveCurrentTab() {
    Tab& t = CurTab();
    t.scroll = g_view.ScrollY();
    if (t.page) t.page->active = false;
    KillTimer(g_frame, T_REFRESH);
    g_view.ClearSelection();
}

void UpdateSecLabel(const PageState* pg) {
    if (!pg) { SetWindowTextW(g_sec, L""); if (g_frame) InvalidateRect(g_frame, &g_urlPillRect, FALSE); return; }
    Url u = ParseUrl(pg->Url());
    if ((u.ok && u.scheme == L"about") || pg->internal) SetWindowTextW(g_sec, L" merOS");
    else if (u.ok && u.scheme == L"file") SetWindowTextW(g_sec, T(L" Dosya", L" File"));
    else if (pg->secure) SetWindowTextW(g_sec, L" HTTPS");
    else SetWindowTextW(g_sec, L" HTTP");
    if (g_frame) InvalidateRect(g_frame, &g_urlPillRect, FALSE);
}

void RefreshFind();

// Gecerli sekmeyi gorunume baglar. fresh: sayfa yeni geldi (kaydirma basa).
void ShowCurrentTab(bool fresh) {
    Tab& t = CurTab();
    UpdateButtons();
    InvalidateTabs();
    g_hoverText.clear();
    if (!t.page) {
        g_view.SetPage(ViewPage());
        if (GetFocus() != g_addr) SetWindowTextW(g_addr, t.loadingUrl == L"about:home" ? L"" : t.loadingUrl.c_str());
        SetWindowTextW(g_frame, kAppName);
        UpdateSecLabel(nullptr);
        SetStatus(t.loading ? std::wstring(i18n::Get(i18n::StringId::Loading)) + t.loadingUrl : L"");
        UpdateHangBar();
        return;
    }
    PageState& pg = *t.page;
    pg.viewW = g_view.ViewW();
    pg.viewH = g_view.ViewH();
    pg.active = true;
    std::wstring url = pg.Url(), title = pg.Title();
    std::wstring shownUrl = t.loading ? t.loadingUrl : url;
    if (shownUrl == L"about:home") shownUrl.clear();
    if (GetFocus() != g_addr || fresh) SetWindowTextW(g_addr, shownUrl.c_str());
    SetWindowTextW(g_frame, ((title.empty() ? url : title) + L" — " + kAppName).c_str());
    UpdateSecLabel(&pg);
    ViewPage vp;
    vp.images = pg.images;
    vp.layout = pg.PubLayout();
    pg.layoutPosted = false;
    g_view.SetPage(vp);
    if (g_consoleVisible) {
        std::wstring all;
        for (auto& l : pg.Log()) all += l + L"\r\n";
        SetWindowTextW(g_console, all.c_str());
    }
    if (!fresh) g_view.ScrollTo(t.scroll);
    pg.scrollY = g_view.ScrollY();
    bool first = !t.activated;
    t.activated = true;
    if (g_findVisible) RefreshFind();
    PageState* raw = &pg;
    pg.Post([raw]() { PageActivate(*raw); });
    UpdateStatus();
    UpdateHangBar();
    SetTimer(g_frame, T_REPAINT, 250, nullptr);   // ilk cizim pencere eslenmeden once kaybolursa
    if (first) {
        if (pg.refreshDelay >= 0 && !pg.refreshUrl.empty()) SetTimer(g_frame, T_REFRESH, UINT(pg.refreshDelay * 1000) + 1, nullptr);
        if (!g_snapshotPath.empty()) SetTimer(g_frame, T_SNAPSHOT, g_snapshotWait, nullptr);
    }
}

// Sekme is parcacigi yuklemeyi bitirdi
void OnPageReady(PagePtr p) {
    Tab* t = TabByUid(p->tabUid);
    if (!t || !p->Alive()) { p->Stop(); return; }   // sekme kapandi ya da yeni bir gezinme basladi
    std::wstring url = p->Url();
    if (p->mode == NavPush) {
        if (t->histIdx + 1 < int(t->history.size())) t->history.resize(size_t(t->histIdx + 1));
        if (t->history.empty() || t->history.back() != url) t->history.push_back(url);
        t->histIdx = int(t->history.size()) - 1;
    } else if (p->mode == NavHistory && t->histIdx >= 0 && size_t(t->histIdx) < t->history.size()) {
        t->history[size_t(t->histIdx)] = url;
    }
    t->loading = false;
    t->loadingUrl.clear();
    t->activated = false;
    t->scroll = 0;
    bool current = t == &CurTab();
    if (current) {
        KillTimer(g_frame, T_REFRESH);
        g_view.SetPage(ViewPage());
    }
    if (t->page) t->page->Stop();   // eski sayfanin is parcacigi DOM/JS'i kendisi serbest birakir
    t->page = std::move(p);
    if (current) ShowCurrentTab(true);
    else InvalidateTabs();
}

// ---------------- Sekme islemleri ----------------

std::vector<std::wstring> g_closedTabs;   // Ctrl+Shift+T ile geri acilabilir

Tab* InsertTab(size_t pos) {
    std::unique_ptr<Tab> t(new Tab());
    t->uid = ++g_tabUid;
    Tab* raw = t.get();
    pos = std::min(pos, g_tabs.size());
    g_tabs.insert(g_tabs.begin() + long(pos), std::move(t));
    if (!g_tabs.empty() && pos <= g_cur && g_tabs.size() > 1) g_cur++;
    return raw;
}

size_t TabIndex(const Tab* t) {
    for (size_t i = 0; i < g_tabs.size(); i++) if (g_tabs[i].get() == t) return i;
    return g_cur;
}

void ActivateTab(size_t i) {
    if (i >= g_tabs.size() || i == g_cur) return;
    LeaveCurrentTab();
    g_cur = i;
    ShowCurrentTab(false);
}

// Baglantilar: gecerli sekmenin hemen sagina; yeni bos sekme: en sona
size_t g_openerRun = 0;   // ayni sekmeden art arda acilan arka plan sekmeleri sirayla dizilir
void OpenTab(const std::wstring& url, bool foreground, bool fromUser) {
    size_t pos = fromUser ? g_tabs.size() : std::min(g_tabs.size(), g_cur + 1 + g_openerRun);
    Tab* t = InsertTab(pos);
    if (!fromUser && !foreground) g_openerRun++;
    if (foreground) { g_openerRun = 0; LeaveCurrentTab(); g_cur = TabIndex(t); }
    Navigate(url, NavPush, nullptr, fromUser, t);
    if (foreground) ShowCurrentTab(false);
    InvalidateTabs();
}

void NewTab() {
    OpenTab(L"about:home", true, true);
    SetFocus(g_addr);
}

void CloseTab(size_t i) {
    if (i >= g_tabs.size()) return;
    if (g_tabs.size() == 1) { DestroyWindow(g_frame); return; }   // son sekme: pencereyi kapat
    Tab& t = *g_tabs[i];
    if (t.page && !t.page->internal) g_closedTabs.push_back(t.page->Url());
    if (g_closedTabs.size() > 25) g_closedTabs.erase(g_closedTabs.begin());
    InterruptLoading(t.nav->load());
    t.nav->store(0);   // bekleyen yuklemeleri iptal et
    bool wasCur = i == g_cur;
    if (wasCur) { LeaveCurrentTab(); g_view.SetPage(ViewPage()); }
    if (t.page) t.page->Stop();   // donmus olsa bile: betik kesilir, is parcacigi kendini kapatir
    g_tabs.erase(g_tabs.begin() + long(i));
    g_openerRun = 0;
    if (wasCur) {
        g_cur = std::min(i, g_tabs.size() - 1);
        ShowCurrentTab(false);
    } else if (i < g_cur) {
        g_cur--;
    }
    InvalidateTabs();
}

void ReopenClosedTab() {
    if (g_closedTabs.empty()) return;
    std::wstring u = g_closedTabs.back();
    g_closedTabs.pop_back();
    OpenTab(u, true, true);
}


// Sayfa kaynagi (Ctrl+U): yeni sekmede satir numarali, renklendirilmis kaynak
void OpenSourceTab(std::wstring src, const std::wstring& pageUrl) {
    if (src.size() > 3u * 1024 * 1024) src.resize(3u * 1024 * 1024);
    std::wstring html = L"<html><head><title>" + HtmlEscape(T(L"Kaynak: ", L"Source: ") + pageUrl) + L"</title><style>"
        L"body{margin:0;background:#fff;color:#1f2430;font:13px Consolas,monospace}"
        L"table{border-collapse:collapse}td{padding:0 10px;white-space:pre-wrap;vertical-align:top}"
        L"td.n{color:#9aa1ad;text-align:right;background:#f6f7f9;border-right:1px solid #e3e6eb;user-select:none;white-space:pre}"
        L".t{color:#8b1fa9}.a{color:#9a3412}.v{color:#1d4ed8}.c{color:#6b7280}</style></head><body><table>";
    size_t line = 1, i = 0;
    std::wstring row;
    auto flush = [&]() {
        html += L"<tr><td class=n>" + std::to_wstring(line++) + L"</td><td>" + row + L"</td></tr>";
        row.clear();
    };
    // basit renklendirme: etiket, oznitelik, deger, yorum
    int state = 0;   // 0 metin, 1 etiket, 2 yorum, 3 deger
    wchar_t quote = 0;
    for (; i < src.size() && line < 60000; i++) {
        wchar_t c = src[i];
        if (c == L'\r') continue;
        if (c == L'\n') {
            if (state == 1) row += L"</span>";
            else if (state == 2) row += L"</span>";
            else if (state == 3) row += L"</span>";
            flush();
            if (state == 1) row += L"<span class=t>";
            else if (state == 2) row += L"<span class=c>";
            else if (state == 3) row += L"<span class=v>";
            continue;
        }
        std::wstring e = c == L'<' ? L"&lt;" : c == L'>' ? L"&gt;" : c == L'&' ? L"&amp;" : std::wstring(1, c);
        if (state == 0 && c == L'<') {
            if (src.compare(i, 4, L"<!--") == 0) { row += L"<span class=c>&lt;"; state = 2; }
            else { row += L"<span class=t>&lt;"; state = 1; }
        } else if (state == 2) {
            row += e;
            if (c == L'>' && i >= 2 && src[i - 1] == L'-' && src[i - 2] == L'-') { row += L"</span>"; state = 0; }
        } else if (state == 1) {
            if (c == L'"' || c == L'\'') { quote = c; row += L"<span class=v>" + e; state = 3; }
            else if (c == L'>') { row += L"&gt;</span>"; state = 0; }
            else row += e;
        } else if (state == 3) {
            row += e;
            if (c == quote) { row += L"</span>"; state = 1; }
        } else row += e;
    }
    if (state) row += L"</span>";
    flush();
    html += L"</table></body></html>";
    size_t pos = std::min(g_tabs.size(), g_cur + 1);
    Tab* t = InsertTab(pos);
    LeaveCurrentTab();
    g_cur = TabIndex(t);
    Job job;
    job.url = L"view-source:" + pageUrl;
    job.inlineHtml = html;
    StartJob(std::move(job), t);
    ShowCurrentTab(false);
}

void ViewSource() {
    PageState* p = CurRaw();
    if (!p) return;
    if (!p->source.empty()) { OpenSourceTab(p->source, p->Url()); return; }
    // kaynak yok (dahili sayfa): DOM'u sekmenin kendi is parcacigi yazar
    p->Post([p]() {
        if (!p->doc) return;
        std::wstring src = L"<!DOCTYPE html>\n" + SerializeHTML(p->doc->root.get(), false);
        std::wstring u = p->url;
        PostUi([src, u]() { OpenSourceTab(src, u); });
    });
}


void SaveScreenshot() {
    if (!CurPage()) return;
    wchar_t dir[MAX_PATH] = {0};
    DWORD n = GetEnvironmentVariableW(L"USERPROFILE", dir, MAX_PATH);
    std::wstring folder = (n > 0 && n < MAX_PATH) ? std::wstring(dir) + L"\\Pictures" : L".";
    SYSTEMTIME t;
    GetLocalTime(&t);
    wchar_t name[96];
    swprintf(name, 96, L"\\merOS-Shield-%04d%02d%02d-%02d%02d%02d.png", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    std::wstring path = folder + name;
    if (g_view.SaveSnapshot(path)) SetStatus(std::wstring(i18n::Get(i18n::StringId::SnapshotSaved)) + path);
    else SetStatus(i18n::Get(i18n::StringId::SnapshotFailed));
}

// Sayfa dokumu (Ctrl+Shift+D): hata ayiklama icin HTML, CSS, konsol ve goruntu bir klasore yazilir.
bool WriteUtf8File(const std::wstring& path, const std::wstring& text) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    std::string u = ToUtf8(text);
    DWORD wr = 0;
    bool ok = WriteFile(h, u.data(), DWORD(u.size()), &wr, nullptr) && wr == u.size();
    CloseHandle(h);
    return ok;
}

// Sayfa dokumu (Ctrl+Shift+D): hata ayiklama icin HTML, CSS, konsol ve goruntu bir klasore yazilir.
// Arayuz klasoru ve ekran goruntusunu, sekme is parcacigi DOM/CSS dosyalarini yazar.
void SavePageDump() {
    PageState* p = CurRaw();
    if (!p) return;
    wchar_t dir[MAX_PATH] = {0};
    DWORD n = GetEnvironmentVariableW(L"USERPROFILE", dir, MAX_PATH);
    std::wstring base = (n > 0 && n < MAX_PATH) ? std::wstring(dir) + L"\\Documents" : L".";
    SYSTEMTIME t;
    GetLocalTime(&t);
    wchar_t name[96];
    swprintf(name, 96, L"\\merOS-Dokum-%04d%02d%02d-%02d%02d%02d", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    std::wstring folder = base + name;
    if (!CreateDirectoryW(folder.c_str(), nullptr)) { SetStatus(L"Döküm klasörü oluşturulamadı: " + folder); return; }
    g_view.SaveSnapshot(folder + L"\\goruntu.png");
    std::wstring view = std::to_wstring(int(g_view.ViewW())) + L" x " + std::to_wstring(int(g_view.ViewH()));
    size_t items = g_view.Layout().items.size();
    SetStatus(L"Sayfa dökümü yazılıyor: " + folder);
    p->Post([p, folder, view, items]() {
        PageState& pg = *p;
        std::wstring info = L"Adres: " + pg.url + L"\r\nTaban: " + pg.base + L"\r\nGörünür alan: " + view +
                            L"\r\nJS: " + (pg.js ? (pg.killed ? L"durduruldu" : L"açık") : L"kapalı") + L", hata: " + std::to_wstring(pg.jsErrors.load()) +
                            L"\r\nDüğüm: " + std::to_wstring(pg.doc ? pg.doc->count : 0) + L", çizim öğesi: " + std::to_wstring(items) +
                            L"\r\nMotor: MerEngine 0.3 / merJS 0.1\r\n\r\nCSS dosyaları:\r\n";
        int i = 0;
        for (auto& kv : pg.cssCache) {
            std::wstring fn = L"stil-" + std::to_wstring(++i) + L".css";
            info += fn + L"  <-  " + kv.first + L"\r\n";
            WriteUtf8File(folder + L"\\" + fn, kv.second);
        }
        info += L"\r\nResimler:\r\n";
        {
            std::lock_guard<std::recursive_mutex> lk(pg.images->Mu());
            for (auto& kv : pg.images->map) {
                if (StartsWith(kv.first, L"data:") || StartsWith(kv.first, L"svg:")) continue;
                info += (kv.second.state == 1 ? L"[tamam] " : kv.second.state == 2 ? L"[HATA]  " : L"[bekle] ") + kv.first + L"\r\n";
            }
        }
        WriteUtf8File(folder + L"\\bilgi.txt", info);
        if (!pg.source.empty()) WriteUtf8File(folder + L"\\kaynak.html", pg.source);
        if (pg.doc) WriteUtf8File(folder + L"\\dom.html", L"<!DOCTYPE html>\n" + SerializeHTML(pg.doc->root.get(), false));
        std::wstring log;
        for (auto& l : pg.Log()) log += l + L"\r\n";
        WriteUtf8File(folder + L"\\konsol.txt", log);
        PostUi([folder]() { SetStatus(L"Sayfa dökümü kaydedildi: " + folder); });
    });
}


// ---------------- Pencere ----------------

float Scale() { return float(GetDpiForWindow(g_frame)) / 96.f; }

static bool FontExists(const wchar_t* face) {
    bool found = false;
    HDC dc = GetDC(nullptr);
    LOGFONTW lf{};
    lf.lfCharSet = DEFAULT_CHARSET;
    wcsncpy_s(lf.lfFaceName, face, _TRUNCATE);
    EnumFontFamiliesExW(dc, &lf, [](const LOGFONTW*, const TEXTMETRICW*, DWORD, LPARAM lp) -> int {
        *reinterpret_cast<bool*>(lp) = true;
        return 0;
    }, reinterpret_cast<LPARAM>(&found), 0);
    ReleaseDC(nullptr, dc);
    return found;
}

// ---------------- merOS cercevesi: tema, Direct2D yardimcilari, ikonlar ----------------
// Tasarim dili Android surumuyle ortaktir: kalkan-m logosu, mavi-mor vurgu, yuvarlak "hap" ogeler,
// adres satirinin altinda sekme seridi. Tema Windows'un uygulama temasini (acik/koyu) izler.

struct ChromeTheme {
    uint32_t bg, surface, line, text, muted, icon, hover, press, accent, accentSoft, ok, warn, danger, consoleBg, consoleText, hangBg, hangText;
};
const ChromeTheme kLightTheme = {0xEEF1F7, 0xFFFFFF, 0xD9DEE8, 0x171A21, 0x667085, 0x2F3440, 0xE2E6EF, 0xD3D9E6,
                                 0x3550F0, 0xE3E9FF, 0x12A150, 0xB54708, 0xD92D20, 0xF8F9FC, 0x1F2430, 0xFFF4E5, 0x7A2E0E};
const ChromeTheme kDarkTheme = {0x14161C, 0x1F222A, 0x2C303A, 0xE8EAF0, 0x98A0AE, 0xD4D7DE, 0x2A2E37, 0x343945,
                                0x8EA6FF, 0x242E52, 0x3CCB7F, 0xF5A524, 0xF97066, 0x101216, 0xD4D7DE, 0x3A2612, 0xFCD9B4};
bool g_darkUi = false;
ChromeTheme g_th = kLightTheme;
HBRUSH g_brHang = nullptr;
COLORREF Cr(uint32_t rgb) { return RGB((rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255); }

bool SystemPrefersDark() {
    DWORD v = 1, sz = sizeof(v);
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"AppsUseLightTheme",
                     RRF_RT_REG_DWORD, nullptr, &v, &sz) != ERROR_SUCCESS)
        return false;
    return v == 0;
}

ID2D1Factory* g_chromeD2D = nullptr;
IDWriteFactory* g_chromeDW = nullptr;
ID2D1DCRenderTarget* g_chromeRT = nullptr;
ID2D1StrokeStyle* g_roundStroke = nullptr;
HWND g_menuBtn = nullptr;
enum { ID_CONSOLE_BTN = 198, ID_MENU = 199 };

bool EnsureChromeD2D() {
    if (!g_chromeD2D) {
        if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &g_chromeD2D))) return false;
    }
    if (!g_chromeDW) {
        if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(&g_chromeDW)))) return false;
    }
    if (!g_roundStroke && g_chromeD2D) {
        D2D1_STROKE_STYLE_PROPERTIES ssp = D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND,
                                                                       D2D1_LINE_JOIN_ROUND, 10.0f, D2D1_DASH_STYLE_SOLID, 0.0f);
        g_chromeD2D->CreateStrokeStyle(ssp, nullptr, 0, &g_roundStroke);
    }
    if (!g_chromeRT && g_chromeD2D) {
        D2D1_RENDER_TARGET_PROPERTIES rtp = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT,
                                                                         D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE), 96.0f, 96.0f);
        if (FAILED(g_chromeD2D->CreateDCRenderTarget(&rtp, &g_chromeRT))) return false;
    }
    return g_chromeRT != nullptr;
}

ID2D1DCRenderTarget* BindChromeDC(HDC dc, const RECT& rc) {
    if (!EnsureChromeD2D()) return nullptr;
    if (FAILED(g_chromeRT->BindDC(dc, &rc))) return nullptr;
    g_chromeRT->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    g_chromeRT->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE);
    return g_chromeRT;
}

D2D1_COLOR_F D2DCol(uint32_t rgb, float a = 1.0f) {
    return D2D1::ColorF(((rgb >> 16) & 0xFF) / 255.0f, ((rgb >> 8) & 0xFF) / 255.0f, (rgb & 0xFF) / 255.0f, a);
}

void DrawD2DText(ID2D1RenderTarget* rt, const std::wstring& txt, const D2D1_RECT_F& r, float pxSize, D2D1_COLOR_F col,
                 DWRITE_FONT_WEIGHT weight = DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_LEADING,
                 bool trimEllipsis = true, const wchar_t* family = L"Segoe UI") {
    if (txt.empty() || !g_chromeDW || r.right <= r.left) return;
    IDWriteTextFormat* fmt = nullptr;
    if (FAILED(g_chromeDW->CreateTextFormat(family, nullptr, weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, pxSize, L"", &fmt)) || !fmt) return;
    fmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    fmt->SetTextAlignment(align);
    IDWriteInlineObject* ell = nullptr;
    if (trimEllipsis && SUCCEEDED(g_chromeDW->CreateEllipsisTrimmingSign(fmt, &ell)) && ell) {
        DWRITE_TRIMMING tr{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
        fmt->SetTrimming(&tr, ell);
    }
    ID2D1SolidColorBrush* br = nullptr;
    if (SUCCEEDED(rt->CreateSolidColorBrush(col, &br)) && br) {
        rt->DrawText(txt.c_str(), UINT32(txt.size()), fmt, r, br, D2D1_DRAW_TEXT_OPTIONS_CLIP);
        br->Release();
    }
    if (ell) ell->Release();
    fmt->Release();
}

// Kisa omurlu D2D firca
struct D2Brush {
    ID2D1SolidColorBrush* b = nullptr;
    D2Brush(ID2D1RenderTarget* rt, uint32_t c, float a = 1.f) { rt->CreateSolidColorBrush(D2DCol(c, a), &b); }
    ~D2Brush() { if (b) b->Release(); }
    D2Brush(const D2Brush&) = delete;
    D2Brush& operator=(const D2Brush&) = delete;
};

void FillRR(ID2D1RenderTarget* rt, const D2D1_RECT_F& r, float rad, uint32_t c, float a = 1.f) {
    D2Brush b(rt, c, a);
    if (b.b) rt->FillRoundedRectangle(D2D1::RoundedRect(r, rad, rad), b.b);
}
void StrokeRR(ID2D1RenderTarget* rt, const D2D1_RECT_F& r, float rad, uint32_t c, float w, float a = 1.f) {
    D2Brush b(rt, c, a);
    if (b.b) rt->DrawRoundedRectangle(D2D1::RoundedRect(r, rad, rad), b.b, w);
}
D2D1_RECT_F RF(const RECT& r) { return D2D1::RectF(float(r.left), float(r.top), float(r.right), float(r.bottom)); }

// ---- Cizgi ikonlar (24 birimlik kutu; Android surumundeki ikonlarla ayni tanimlar) ----
// Komutlar: M x y | L x y | Q cx cy x y | O cx cy r | D cx cy r (dolu) | R x0 y0 x1 y1 r | A x0 y0 x1 y1 baslangic tarama | E
enum ChromeIcon { CiBack, CiFwd, CiReload, CiHome, CiLock, CiInfo, CiShield, CiClose, CiPlus, CiChevron, CiConsole, CiWarn, CiFile,
                  CiMin, CiMax, CiRestore, CiUp, CiDown };
enum : int { OpM = 1, OpL, OpQ, OpO, OpD, OpR, OpA, OpE };
const float kChromeIcons[][56] = {
    /*Back*/ {OpM, 20, 12, OpL, 4, 12, OpM, 10.5f, 5.5f, OpL, 4, 12, OpL, 10.5f, 18.5f, OpE},
    /*Fwd*/ {OpM, 4, 12, OpL, 20, 12, OpM, 13.5f, 5.5f, OpL, 20, 12, OpL, 13.5f, 18.5f, OpE},
    /*Reload*/ {OpA, 5, 5, 19, 19, 40, 290, OpM, 19.2f, 4.6f, OpL, 18.6f, 9.0f, OpL, 14.2f, 8.4f, OpE},
    /*Home*/ {OpM, 3.5f, 11, OpL, 12, 3.8f, OpL, 20.5f, 11, OpM, 6, 9.5f, OpL, 6, 20, OpL, 18, 20, OpL, 18, 9.5f, OpM, 10, 20, OpL, 10, 14.5f, OpL, 14, 14.5f, OpL, 14, 20, OpE},
    /*Lock*/ {OpR, 5.5f, 10.5f, 18.5f, 20.5f, 2.5f, OpM, 8.5f, 10.5f, OpL, 8.5f, 7.5f, OpA, 8.5f, 4, 15.5f, 11, 180, 180, OpL, 15.5f, 10.5f, OpE},
    /*Info*/ {OpO, 12, 12, 9, OpM, 12, 11, OpL, 12, 16.5f, OpD, 12, 7.8f, 1.2f, OpE},
    /*Shield*/ {OpM, 12, 3, OpL, 19.5f, 5.8f, OpL, 19.5f, 11, OpQ, 19.5f, 17.5f, 12, 21, OpQ, 4.5f, 17.5f, 4.5f, 11, OpL, 4.5f, 5.8f, OpL, 12, 3, OpE},
    /*Close*/ {OpM, 6, 6, OpL, 18, 18, OpM, 18, 6, OpL, 6, 18, OpE},
    /*Plus*/ {OpM, 12, 5, OpL, 12, 19, OpM, 5, 12, OpL, 19, 12, OpE},
    /*Chevron*/ {OpM, 6, 9.5f, OpL, 12, 15.5f, OpL, 18, 9.5f, OpE},
    /*Console*/ {OpR, 3, 5, 21, 19, 2.5f, OpM, 7, 10, OpL, 10, 12.5f, OpL, 7, 15, OpM, 12.5f, 15.5f, OpL, 17, 15.5f, OpE},
    /*Warn*/ {OpM, 12, 4, OpL, 21, 19.5f, OpL, 3, 19.5f, OpL, 12, 4, OpM, 12, 10, OpL, 12, 14, OpD, 12, 16.8f, 1.1f, OpE},
    /*File*/ {OpM, 6, 3.5f, OpL, 14, 3.5f, OpL, 18.5f, 8, OpL, 18.5f, 20.5f, OpL, 6, 20.5f, OpL, 6, 3.5f, OpM, 14, 3.5f, OpL, 14, 8, OpL, 18.5f, 8, OpE},
    /*Min*/ {OpM, 6, 12, OpL, 18, 12, OpE},
    /*Max*/ {OpR, 6.5f, 6.5f, 17.5f, 17.5f, 1.5f, OpE},
    /*Restore*/ {OpR, 5.5f, 8.5f, 15.5f, 18.5f, 1.5f, OpM, 8.5f, 5.5f, OpL, 17, 5.5f, OpQ, 18.5f, 5.5f, 18.5f, 7, OpL, 18.5f, 15.5f, OpE},
    /*Up*/ {OpM, 6, 14.5f, OpL, 12, 8.5f, OpL, 18, 14.5f, OpE},
    /*Down*/ {OpM, 6, 9.5f, OpL, 12, 15.5f, OpL, 18, 9.5f, OpE},
};

// Egri ve yaylar kisa dogru parcalarina bolunur; her parca yuvarlak uclu cizgiyle cizilir (uclar birlesim gorevi de gorur).
// Boylece cizim yalnizca DrawLine/DrawEllipse'e dayanir: tum D2D surumlerinde (Wine dahil) ayni gorunur.
void PaintIcon(ID2D1RenderTarget* rt, int id, float cx, float cy, float size, uint32_t color, float stroke = 1.8f, float alpha = 1.f) {
    if (id < 0 || id >= int(sizeof(kChromeIcons) / sizeof(kChromeIcons[0]))) return;
    const float* p = kChromeIcons[id];
    float k = size / 24.f;
    auto X = [&](float x) { return cx + (x - 12) * k; };
    auto Y = [&](float y) { return cy + (y - 12) * k; };
    D2Brush br(rt, color, alpha);
    if (!br.b) return;
    float sw = stroke * k;
    bool have = false;
    D2D1_POINT_2F cur = D2D1::Point2F(cx, cy);
    auto lineTo = [&](D2D1_POINT_2F q) {
        if (have) rt->DrawLine(cur, q, br.b, sw, g_roundStroke);
        cur = q;
        have = true;
    };
    for (int i = 0; i < 56 && int(p[i]) != OpE;) {
        switch (int(p[i])) {
        case OpM: cur = D2D1::Point2F(X(p[i + 1]), Y(p[i + 2])); have = true; i += 3; break;
        case OpL: lineTo(D2D1::Point2F(X(p[i + 1]), Y(p[i + 2]))); i += 3; break;
        case OpQ: {
            D2D1_POINT_2F p0 = cur, c = D2D1::Point2F(X(p[i + 1]), Y(p[i + 2])), e = D2D1::Point2F(X(p[i + 3]), Y(p[i + 4]));
            for (int n = 1; n <= 10; n++) {
                float t = n / 10.f, u = 1 - t;
                lineTo(D2D1::Point2F(u * u * p0.x + 2 * u * t * c.x + t * t * e.x, u * u * p0.y + 2 * u * t * c.y + t * t * e.y));
            }
            i += 5;
            break;
        }
        case OpO: rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(X(p[i + 1]), Y(p[i + 2])), p[i + 3] * k, p[i + 3] * k), br.b, sw); i += 4; break;
        case OpD: rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(X(p[i + 1]), Y(p[i + 2])), p[i + 3] * k, p[i + 3] * k), br.b); i += 4; break;
        case OpR:
            rt->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(X(p[i + 1]), Y(p[i + 2]), X(p[i + 3]), Y(p[i + 4])), p[i + 5] * k, p[i + 5] * k), br.b, sw);
            i += 6;
            break;
        case OpA: {
            float x0 = X(p[i + 1]), y0 = Y(p[i + 2]), x1 = X(p[i + 3]), y1 = Y(p[i + 4]);
            float ecx = (x0 + x1) / 2, ecy = (y0 + y1) / 2, rx = (x1 - x0) / 2, ry = (y1 - y0) / 2;
            float a0 = p[i + 5] * 3.14159265f / 180.f, sweep = p[i + 6] * 3.14159265f / 180.f;
            int steps = std::max(6, int(std::fabs(p[i + 6]) / 10.f));
            D2D1_POINT_2F s0 = D2D1::Point2F(ecx + rx * std::cos(a0), ecy + ry * std::sin(a0));
            if (have) lineTo(s0);
            else { cur = s0; have = true; }
            for (int n = 1; n <= steps; n++) {
                float a = a0 + sweep * float(n) / float(steps);
                lineTo(D2D1::Point2F(ecx + rx * std::cos(a), ecy + ry * std::sin(a)));
            }
            i += 7;
            break;
        }
        default: i = 56; break;
        }
    }
}

// merOS logosu: mavi-mor kare uzerinde beyaz kalkan ve "m" (Android uygulama simgesiyle ayni)
void DrawLogo(ID2D1RenderTarget* rt, float x, float y, float size, float alpha = 1.f) {
    if (!g_chromeD2D) return;
    D2D1_GRADIENT_STOP stops[2] = {{0.0f, D2DCol(0x2856FF, alpha)}, {1.0f, D2DCol(0x7C3AED, alpha)}};
    ID2D1GradientStopCollection* gsc = nullptr;
    if (SUCCEEDED(rt->CreateGradientStopCollection(stops, 2, &gsc)) && gsc) {
        ID2D1LinearGradientBrush* lgb = nullptr;
        if (SUCCEEDED(rt->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(x, y), D2D1::Point2F(x + size, y + size)), gsc, &lgb)) && lgb) {
            rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x, y, x + size, y + size), size * 0.28f, size * 0.28f), lgb);
            lgb->Release();
        }
        gsc->Release();
    }
    float cx = x + size / 2, w = size * 0.60f, h = size * 0.68f, top = y + (size - h) / 2, half = w / 2, rc = w * 0.12f, side = top + h * 0.40f;
    ID2D1PathGeometry* pg = nullptr;
    if (SUCCEEDED(g_chromeD2D->CreatePathGeometry(&pg)) && pg) {
        ID2D1GeometrySink* sk = nullptr;
        if (SUCCEEDED(pg->Open(&sk)) && sk) {
            sk->BeginFigure(D2D1::Point2F(cx - half + rc, top), D2D1_FIGURE_BEGIN_FILLED);
            sk->AddLine(D2D1::Point2F(cx + half - rc, top));
            sk->AddQuadraticBezier(D2D1::QuadraticBezierSegment(D2D1::Point2F(cx + half, top), D2D1::Point2F(cx + half, top + rc)));
            sk->AddLine(D2D1::Point2F(cx + half, side));
            sk->AddQuadraticBezier(D2D1::QuadraticBezierSegment(D2D1::Point2F(cx + half, top + h * 0.80f), D2D1::Point2F(cx, top + h)));
            sk->AddQuadraticBezier(D2D1::QuadraticBezierSegment(D2D1::Point2F(cx - half, top + h * 0.80f), D2D1::Point2F(cx - half, side)));
            sk->AddLine(D2D1::Point2F(cx - half, top + rc));
            sk->AddQuadraticBezier(D2D1::QuadraticBezierSegment(D2D1::Point2F(cx - half, top), D2D1::Point2F(cx - half + rc, top)));
            sk->EndFigure(D2D1_FIGURE_END_CLOSED);
            sk->Close();
            sk->Release();
            D2Brush wb(rt, 0xFFFFFF, alpha);
            if (wb.b) rt->FillGeometry(pg, wb.b);
        }
        pg->Release();
    }
    // "m": dikme, kemer, dikme, kemer, dikme (yaylar parcali)
    float mw = w * 0.56f, x0 = cx - mw / 2, r = mw / 4, y0 = top + h * 0.30f, y1 = top + h * 0.64f, sw = size * 0.075f;
    D2Brush mb(rt, 0x3A48F5, alpha);
    if (mb.b) {
        for (int k = 0; k < 2; k++) {
            float ax = x0 + 2 * r * k, acx = ax + r, acy = y0 + r;
            D2D1_POINT_2F prev = D2D1::Point2F(ax, y1), q = D2D1::Point2F(ax, acy);
            rt->DrawLine(prev, q, mb.b, sw, g_roundStroke);
            prev = q;
            for (int n = 1; n <= 16; n++) {
                float a = 3.14159265f + 3.14159265f * float(n) / 16.f;
                q = D2D1::Point2F(acx + r * std::cos(a), acy + r * std::sin(a));
                rt->DrawLine(prev, q, mb.b, sw, g_roundStroke);
                prev = q;
            }
            rt->DrawLine(prev, D2D1::Point2F(ax + 2 * r, y1), mb.b, sw, g_roundStroke);
        }
    }
}

const wchar_t* g_fluentFontName = L"Segoe UI Symbol";

void MakeFonts() {
    for (HFONT f : {g_uiFont, g_symFont, g_monoFont}) if (f) DeleteObject(f);
    int dpi = int(GetDpiForWindow(g_frame));
    g_uiFont = CreateFontW(-MulDiv(10, dpi, 72), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");

    g_fluentFontName = L"Segoe UI Symbol";
    g_hasFluentFont = false;
    if (FontExists(L"Segoe Fluent Icons")) { g_fluentFontName = L"Segoe Fluent Icons"; g_hasFluentFont = true; }
    else if (FontExists(L"Segoe MDL2 Assets")) { g_fluentFontName = L"Segoe MDL2 Assets"; g_hasFluentFont = true; }
    g_symFont = CreateFontW(-MulDiv(11, dpi, 72), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, g_fluentFontName);

    g_monoFont = CreateFontW(-MulDiv(9, dpi, 72), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Consolas");
    for (HWND h : {g_addr, g_status, g_findEdit, g_findInfo, g_hangText, g_hangWait, g_hangStop}) if (h) SendMessageW(h, WM_SETFONT, WPARAM(g_uiFont), TRUE);
    for (HWND h : {g_back, g_fwd, g_reload, g_home, g_sec, g_js, g_consoleBtn, g_menuBtn, g_findPrev, g_findNext, g_findClose}) if (h) SendMessageW(h, WM_SETFONT, WPARAM(g_symFont), TRUE);
    SendMessageW(g_console, WM_SETFONT, WPARAM(g_monoFont), TRUE);
}

// ---------------- Cerceve yerlesimi ----------------
// 1. satir (komuta seridi): logo/menu, gezinme kapsulu, adres alani (guvenlik simgesi + Kalkan sayaci),
//    JS ve konsol dugmeleri, pencere dugmeleri. 2. satir: sekmeler. Yer imi cubugu yok: kisayollar ana sayfada.

struct ChromeGeo { int navH, tabsH, pad, btn; };
ChromeGeo Geo() {
    float s = Scale();
    return {int(52 * s), int(40 * s), int(10 * s), int(34 * s)};
}
RECT g_navCapsule{}, g_capMin{}, g_capMax{}, g_capClose{}, g_shieldChip{}, g_secIconRect{};
int g_capHover = 0;      // 1 simge durumu, 2 buyut, 3 kapat
int g_shownBlocked = -1; // Kalkan sayacinda gosterilen deger

bool ShouldShowStatusBar() {
    if (!g_hoverText.empty()) return true;
    if (CurPage() && CurPage()->imagesInFlight.load() > 0) return true;
    return false;
}

int BarBottom() {
    float s = Scale();
    ChromeGeo g = Geo();
    return g.navH + g.tabsH + (g_findVisible ? int(42 * s) : 0) + (g_hangVisible ? int(44 * s) : 0);
}

void LayoutFrame() {
    RECT rc;
    GetClientRect(g_frame, &rc);
    float s = Scale();
    ChromeGeo g = Geo();
    int con = g_consoleVisible ? int(180 * s) : 0;
    bool showSb = ShouldShowStatusBar();
    int sb = showSb ? int(24 * s) : 0;
    int cy = g.navH / 2;
    int by = cy - g.btn / 2;

    // pencere dugmeleri (cerceve cizer)
    int cw = int(46 * s), ch = int(36 * s);
    g_capClose = RECT{rc.right - cw, 0, rc.right, ch};
    g_capMax = RECT{rc.right - 2 * cw, 0, rc.right - cw, ch};
    g_capMin = RECT{rc.right - 3 * cw, 0, rc.right - 2 * cw, ch};

    int x = g.pad;
    if (g_menuBtn) MoveWindow(g_menuBtn, x, by, g.btn, g.btn, TRUE);
    x += g.btn + int(12 * s);
    // gezinme kapsulu: dort dugme tek bir yuvarlak kutuda
    int capPad = int(12 * s);
    g_navCapsule = RECT{x, by - int(2 * s), x + 4 * g.btn + 2 * capPad, by + g.btn + int(2 * s)};
    int bx = x + capPad;
    for (HWND b : {g_back, g_fwd, g_reload, g_home}) { MoveWindow(b, bx, by, g.btn, g.btn, TRUE); bx += g.btn; }
    x = g_navCapsule.right + int(12 * s);

    int right = g_capMin.left - int(10 * s);
    if (g_consoleBtn) { MoveWindow(g_consoleBtn, right - g.btn, by, g.btn, g.btn, TRUE); right -= g.btn + int(6 * s); }
    int jsW = int(54 * s);
    if (g_js) { MoveWindow(g_js, right - jsW, by, jsW, g.btn, TRUE); right -= jsW + int(12 * s); }

    int fh = int(38 * s);
    g_urlPillRect = RECT{x, cy - fh / 2, std::max(x + int(220 * s), right), cy + fh / 2};
    int secW = int(38 * s), chipW = int(66 * s);
    g_secIconRect = RECT{g_urlPillRect.left, g_urlPillRect.top, g_urlPillRect.left + secW, g_urlPillRect.bottom};
    g_shieldChip = RECT{g_urlPillRect.right - chipW - int(5 * s), g_urlPillRect.top + int(5 * s), g_urlPillRect.right - int(5 * s), g_urlPillRect.bottom - int(5 * s)};
    ShowWindow(g_sec, SW_HIDE);
    // tek satirlik EDIT dikey ortalanmaz: yuksekligi yazi tipi satirina esitle
    int editH = int(20 * s);
    if (HDC tdc = GetDC(g_addr)) {
        HGDIOBJ of = SelectObject(tdc, g_uiFont);
        TEXTMETRICW tm{};
        if (GetTextMetricsW(tdc, &tm)) editH = int(tm.tmHeight) + 2;
        SelectObject(tdc, of);
        ReleaseDC(g_addr, tdc);
    }
    int editL = g_secIconRect.right;
    MoveWindow(g_addr, editL, cy - editH / 2, std::max(40, int(g_shieldChip.left - int(8 * s) - editL)), editH, TRUE);

    MoveWindow(g_tabsWnd, 0, g.navH, rc.right, g.tabsH, TRUE);
    int top = g.navH + g.tabsH;

    int findH = g_findVisible ? int(42 * s) : 0;
    if (g_findVisible) {
        int fy = top + int(6 * s), fhh = int(30 * s);
        int fw = int(260 * s), iw = int(90 * s), bw2 = int(30 * s);
        int fx = std::max(g.pad, int(rc.right) - g.pad - fw - iw - 3 * bw2 - int(16 * s));
        MoveWindow(g_findEdit, fx + int(12 * s), fy + (fhh - editH) / 2, fw - int(24 * s), editH, TRUE);
        MoveWindow(g_findInfo, fx + fw + int(8 * s), fy + (fhh - editH) / 2 + int(2 * s), iw, editH, TRUE);
        int bx2 = fx + fw + iw + int(8 * s);
        MoveWindow(g_findPrev, bx2, fy, bw2, fhh, TRUE);
        MoveWindow(g_findNext, bx2 + bw2 + int(2 * s), fy, bw2, fhh, TRUE);
        MoveWindow(g_findClose, bx2 + 2 * bw2 + int(6 * s), fy, bw2, fhh, TRUE);
    }
    for (HWND f : {g_findEdit, g_findInfo, g_findPrev, g_findNext, g_findClose}) ShowWindow(f, g_findVisible ? SW_SHOW : SW_HIDE);
    top += findH;
    int hangH = g_hangVisible ? int(44 * s) : 0;
    if (g_hangVisible) {
        int hy = top + int(7 * s), hh = int(30 * s), bw2 = int(130 * s);
        MoveWindow(g_hangStop, int(rc.right) - g.pad - bw2, hy, bw2, hh, TRUE);
        MoveWindow(g_hangWait, int(rc.right) - g.pad - 2 * bw2 - int(8 * s), hy, bw2, hh, TRUE);
        MoveWindow(g_hangText, g.pad + int(34 * s), hy + int(6 * s), std::max(50, int(rc.right) - 2 * bw2 - 3 * g.pad - int(50 * s)), hh - int(10 * s), TRUE);
    }
    for (HWND hw : {g_hangText, g_hangWait, g_hangStop}) ShowWindow(hw, g_hangVisible ? SW_SHOW : SW_HIDE);
    top += hangH;
    MoveWindow(g_view.Hwnd(), 0, top, rc.right, std::max(0, int(rc.bottom) - top - sb - con), TRUE);
    MoveWindow(g_console, 0, int(rc.bottom) - sb - con, rc.right, con, TRUE);
    ShowWindow(g_console, g_consoleVisible ? SW_SHOW : SW_HIDE);
    if (showSb) {
        MoveWindow(g_status, g.pad, rc.bottom - sb + int(4 * s), rc.right - 2 * g.pad, sb - int(6 * s), TRUE);
        ShowWindow(g_status, SW_SHOW);
    } else {
        ShowWindow(g_status, SW_HIDE);
    }
    InvalidateTabs();
    InvalidateRect(g_frame, nullptr, FALSE);
}

// Tema degisikligi (Windows acik/koyu): fircalar, pencere cercevesi, dahili sayfalar
void ApplyChromeTheme(bool dark) {
    g_darkUi = dark;
    g_th = dark ? kDarkTheme : kLightTheme;
    i18n::SetDarkTheme(dark);
    for (HBRUSH* b : {&g_brNavBg, &g_brUrlBg, &g_brStatusBg, &g_brConBg, &g_brHang})
        if (*b) { DeleteObject(*b); *b = nullptr; }
    g_brNavBg = CreateSolidBrush(Cr(g_th.bg));
    g_brUrlBg = CreateSolidBrush(Cr(g_th.surface));
    g_brStatusBg = CreateSolidBrush(Cr(g_th.bg));
    g_brConBg = CreateSolidBrush(Cr(g_th.consoleBg));
    g_brHang = CreateSolidBrush(Cr(g_th.hangBg));
    if (g_frame) {
        BOOL d = dark ? TRUE : FALSE;
        DwmSetWindowAttribute(g_frame, 20 /*DWMWA_USE_IMMERSIVE_DARK_MODE*/, &d, sizeof(d));
        RedrawWindow(g_frame, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
    }
}

void ToggleConsole() {
    g_consoleVisible = !g_consoleVisible.load();
    if (g_consoleVisible && CurPage()) {
        std::wstring all;
        for (auto& l : CurPage()->Log()) all += l + L"\r\n";
        SetWindowTextW(g_console, all.c_str());
    }
    if (g_consoleBtn) InvalidateRect(g_consoleBtn, nullptr, FALSE);
    LayoutFrame();
}

// ---------------- Sekme seridi & merOS Shield baslik cubugu (Direct2D) ----------------

struct TabGeom { RECT tab; RECT close; };
int g_tabHover = -1, g_tabHoverClose = -1;
bool g_tabPlusHover = false;
int g_winBtnHover = 0; // 0: none, 1: min, 2: max, 3: close, 4: chevron

std::wstring TabTitle(const Tab& t) {
    std::wstring pre = t.hungShown ? std::wstring(T(L"(Yanıt vermiyor) ", L"(Not responding) ")) : std::wstring();
    if (t.loading && t.hungShown) return pre + (t.loadingUrl.empty() ? std::wstring() : t.loadingUrl);
    if (t.page) {
        std::wstring title = t.page->Title(), url = t.page->Url();
        if (!title.empty()) return pre + title;
        if (url == L"about:home") return pre + T(L"Yeni Sekme", L"New Tab");
        return pre + url;
    }
    if (t.loadingUrl == L"about:home") return T(L"Yeni Sekme", L"New Tab");
    return t.loadingUrl.empty() ? std::wstring(T(L"Yeni Sekme", L"New Tab")) : t.loadingUrl;
}

// Sekmeler: adres satirinin altinda, yuvarlak "hap" kartlar. Sag uc: tum sekmeler listesi.
void TabLayout(std::vector<TabGeom>& out, RECT& plus, RECT& list) {
    RECT rc;
    GetClientRect(g_tabsWnd, &rc);
    float s = Scale();
    int left = int(10 * s), top = int(5 * s), bottom = int(rc.bottom) - int(7 * s);
    int ph = bottom - top;
    list = RECT{int(rc.right) - int(10 * s) - ph, top, int(rc.right) - int(10 * s), bottom};
    int gap = int(6 * s);
    int avail = std::max(80, int(list.left) - left - ph - 3 * gap);
    int n = int(std::max<size_t>(1, g_tabs.size()));
    int w = std::min(int(230 * s), std::max(int(84 * s), avail / n - gap));
    out.clear();
    for (int i = 0; i < int(g_tabs.size()); i++) {
        TabGeom g;
        int tx = left + i * (w + gap);
        g.tab = RECT{tx, top, tx + w, bottom};
        int cs = int(20 * s);
        int cx = g.tab.right - int(7 * s) - cs, cy = (top + bottom - cs) / 2;
        g.close = RECT{cx, cy, cx + cs, cy + cs};
        out.push_back(g);
    }
    int px = left + int(g_tabs.size()) * (w + gap);
    plus = RECT{px, top, px + ph, bottom};
}

void PaintTabs(HWND h) {
    PAINTSTRUCT ps;
    HDC wdc = BeginPaint(h, &ps);
    RECT rc;
    GetClientRect(h, &rc);
    HDC dc = CreateCompatibleDC(wdc);
    HBITMAP bmp = CreateCompatibleBitmap(wdc, rc.right, rc.bottom);
    HGDIOBJ oldBmp = SelectObject(dc, bmp);
    float s = Scale();
    const ChromeTheme& th = g_th;
    if (ID2D1DCRenderTarget* rt = BindChromeDC(dc, rc)) {
        rt->BeginDraw();
        rt->Clear(D2DCol(th.bg));
        std::vector<TabGeom> geo;
        RECT plus, list;
        TabLayout(geo, plus, list);
        for (size_t i = 0; i < geo.size(); i++) {
            const Tab& t = *g_tabs[i];
            bool active = i == g_cur, hover = int(i) == g_tabHover;
            D2D1_RECT_F rf = RF(geo[i].tab);
            float rad = (rf.bottom - rf.top) / 2;
            if (active) {
                FillRR(rt, rf, rad, th.surface);
                StrokeRR(rt, D2D1::RectF(rf.left + 0.5f, rf.top + 0.5f, rf.right - 0.5f, rf.bottom - 0.5f), rad, th.line, 1.f);
            } else if (hover) {
                FillRR(rt, rf, rad, th.hover);
            }
            // site rozeti: harf dairesi; yukleniyorsa vurgu halkasi, dahili sayfada logo
            float icx = rf.left + 17.f * s, icy = (rf.top + rf.bottom) / 2, ir = 8.f * s;
            bool internal = !t.page || t.page->internal || StartsWith(ToLower(t.page->Url()), L"about:");
            if (t.loading) {
                D2Brush lb(rt, th.accent);
                if (lb.b) rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(icx, icy), ir - s, ir - s), lb.b, 2.f * s);
            } else if (internal) {
                DrawLogo(rt, icx - ir, icy - ir, 2 * ir);
            } else {
                Url u = ParseUrl(t.page->Url());
                uint32_t col = th.accent;
                if (t.hungShown) col = th.warn;
                else if (t.page->ytLite) col = 0xE5252A;
                else if (!t.page->secure) col = th.muted;
                D2Brush fb(rt, col);
                if (fb.b) rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(icx, icy), ir, ir), fb.b);
                std::wstring letter = L"•";
                if (u.ok && !u.host.empty()) {
                    std::wstring host = u.host;
                    if (StartsWith(host, L"www.")) host = host.substr(4);
                    if (!host.empty()) letter = std::wstring(1, wchar_t(towupper(host[0])));
                }
                DrawD2DText(rt, letter, D2D1::RectF(icx - ir, icy - ir, icx + ir, icy + ir), 10.f * s, D2DCol(0xFFFFFF),
                            DWRITE_FONT_WEIGHT_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER, false);
            }
            bool showClose = active || hover;
            std::wstring title = TabTitle(t);
            float tr = showClose ? float(geo[i].close.left) - 2.f * s : rf.right - 12.f * s;
            DrawD2DText(rt, title, D2D1::RectF(icx + ir + 8.f * s, rf.top, tr, rf.bottom), 12.5f * s, D2DCol(active ? th.text : th.muted),
                        active ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_NORMAL);
            if (showClose) {
                D2D1_RECT_F crf = RF(geo[i].close);
                if (int(i) == g_tabHoverClose) FillRR(rt, crf, (crf.bottom - crf.top) / 2, th.press);
                PaintIcon(rt, CiClose, (crf.left + crf.right) / 2, (crf.top + crf.bottom) / 2, 14.f * s, th.icon, 2.2f);
            }
        }
        // yeni sekme
        D2D1_RECT_F pf = RF(plus);
        if (g_tabPlusHover) FillRR(rt, pf, (pf.bottom - pf.top) / 2, th.hover);
        PaintIcon(rt, CiPlus, (pf.left + pf.right) / 2, (pf.top + pf.bottom) / 2, 18.f * s, th.icon, 2.f);
        // tum sekmeler listesi
        D2D1_RECT_F lf = RF(list);
        if (g_winBtnHover == 4) FillRR(rt, lf, (lf.bottom - lf.top) / 2, th.hover);
        PaintIcon(rt, CiChevron, (lf.left + lf.right) / 2, (lf.top + lf.bottom) / 2, 16.f * s, th.icon, 2.f);
        // alt cizgi: cerceve ile sayfa arasi
        D2Brush ln(rt, th.line);
        if (ln.b) rt->DrawLine(D2D1::Point2F(0, float(rc.bottom) - 0.5f), D2D1::Point2F(float(rc.right), float(rc.bottom) - 0.5f), ln.b, 1.f);
        rt->EndDraw();
    }
    BitBlt(wdc, 0, 0, rc.right, rc.bottom, dc, 0, 0, SRCCOPY);
    SelectObject(dc, oldBmp);
    DeleteObject(bmp);
    DeleteDC(dc);
    EndPaint(h, &ps);
}

// listBtn: 4 = tum sekmeler listesi
void TabHit(int x, int y, int& tab, int& close, bool& plusHit, int& listBtn) {
    std::vector<TabGeom> geo;
    RECT plus, list;
    TabLayout(geo, plus, list);
    POINT pt{x, y};
    listBtn = PtInRect(&list, pt) ? 4 : 0;
    tab = close = -1;
    plusHit = listBtn == 0 && PtInRect(&plus, pt) != 0;
    if (listBtn) return;
    for (size_t i = 0; i < geo.size(); i++) {
        if (PtInRect(&geo[i].tab, pt)) {
            tab = int(i);
            RECT c = geo[i].close;
            InflateRect(&c, 3, 3);
            if ((i == g_cur || int(i) == g_tabHover) && PtInRect(&c, pt)) close = int(i);
        }
    }
}

LRESULT CALLBACK TabsProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: PaintTabs(h); return 0;
    case WM_NCHITTEST: {
        // bos alan: pencereyi surukleme icin cerceveye birak
        POINT pt{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
        ScreenToClient(h, &pt);
        int t, c, lb;
        bool p;
        TabHit(pt.x, pt.y, t, c, p, lb);
        if (t < 0 && !p && lb == 0) return HTTRANSPARENT;
        return HTCLIENT;
    }
    case WM_MOUSEMOVE: {
        int t, c, lb;
        bool p;
        TabHit(GET_X_LPARAM(l), GET_Y_LPARAM(l), t, c, p, lb);
        if (t != g_tabHover || c != g_tabHoverClose || p != g_tabPlusHover || lb != g_winBtnHover) {
            g_tabHover = t; g_tabHoverClose = c; g_tabPlusHover = p; g_winBtnHover = lb;
            InvalidateRect(h, nullptr, FALSE);
            TRACKMOUSEEVENT te{sizeof(te), TME_LEAVE, h, 0};
            TrackMouseEvent(&te);
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        g_tabHover = g_tabHoverClose = -1;
        g_tabPlusHover = false;
        g_winBtnHover = 0;
        InvalidateRect(h, nullptr, FALSE);
        return 0;
    case WM_LBUTTONDOWN: {
        int t, c, lb;
        bool p;
        TabHit(GET_X_LPARAM(l), GET_Y_LPARAM(l), t, c, p, lb);
        if (lb == 4) {
            HMENU tm = CreatePopupMenu();
            for (size_t i = 0; i < g_tabs.size(); i++)
                AppendMenuW(tm, MF_STRING | (i == g_cur ? MF_CHECKED : 0), UINT_PTR(1000 + i), TabTitle(*g_tabs[i]).c_str());
            std::vector<TabGeom> geo;
            RECT plus, list;
            TabLayout(geo, plus, list);
            POINT spt{list.right, list.bottom};
            ClientToScreen(h, &spt);
            int sel = TrackPopupMenu(tm, TPM_RETURNCMD | TPM_RIGHTALIGN | TPM_NONOTIFY, spt.x, spt.y, 0, g_frame, nullptr);
            DestroyMenu(tm);
            if (sel >= 1000 && size_t(sel - 1000) < g_tabs.size()) ActivateTab(size_t(sel - 1000));
            return 0;
        }
        if (p) NewTab();
        else if (c >= 0) CloseTab(size_t(c));
        else if (t >= 0) { ActivateTab(size_t(t)); SetFocus(g_view.Hwnd()); }
        return 0;
    }
    case WM_LBUTTONDBLCLK: {
        int t, c, lb;
        bool p;
        TabHit(GET_X_LPARAM(l), GET_Y_LPARAM(l), t, c, p, lb);
        if (t < 0 && !p && lb == 0) NewTab();
        return 0;
    }
    case WM_MBUTTONUP: {
        int t, c, lb;
        bool p;
        TabHit(GET_X_LPARAM(l), GET_Y_LPARAM(l), t, c, p, lb);
        if (t >= 0) CloseTab(size_t(t));
        return 0;
    }
    case WM_MOUSEWHEEL: {
        int d = GET_WHEEL_DELTA_WPARAM(w);
        if (g_tabs.size() > 1) ActivateTab((g_cur + (d < 0 ? 1 : g_tabs.size() - 1)) % g_tabs.size());
        return 0;
    }
    }
    return DefWindowProcW(h, m, w, l);
}

// ---------------- Modern dugme hover alt sinifi ----------------

LRESULT CALLBACK ModernBtnProc(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR) {
    if (m == WM_MOUSEMOVE) {
        if (!GetPropW(h, L"merHover")) {
            SetPropW(h, L"merHover", HANDLE(1));
            InvalidateRect(h, nullptr, FALSE);
            TRACKMOUSEEVENT te{sizeof(te), TME_LEAVE, h, 0};
            TrackMouseEvent(&te);
        }
    } else if (m == WM_MOUSELEAVE) {
        RemovePropW(h, L"merHover");
        InvalidateRect(h, nullptr, FALSE);
    }
    return DefSubclassProc(h, m, w, l);
}

// ---------------- Sayfada bul ----------------

std::wstring WindowText(HWND h) {
    int n = GetWindowTextLengthW(h);
    std::wstring t(size_t(n) + 1, L'\0');
    GetWindowTextW(h, &t[0], n + 1);
    t.resize(size_t(n));
    return t;
}

void UpdateFindInfo(int count) {
    std::wstring q = WindowText(g_findEdit);
    wchar_t buf[64] = L"";
    if (!q.empty()) {
        if (count == 0) swprintf(buf, 64, L"%ls", T(L"Bulunamadı", L"No results"));
        else swprintf(buf, 64, L"%d/%d", g_view.FindCurrent() + 1, count);
    }
    SetWindowTextW(g_findInfo, buf);
    InvalidateRect(g_findEdit, nullptr, TRUE);
    InvalidateRect(g_frame, nullptr, FALSE);
}

void RefreshFind() { UpdateFindInfo(g_view.Find(WindowText(g_findEdit), 0)); }
void FindStep(int dir) { UpdateFindInfo(g_view.Find(WindowText(g_findEdit), dir)); }

void LayoutFrame();
void ShowFind(bool show) {
    g_findVisible = show;
    if (show) {
        std::wstring sel = g_view.SelectedText();
        if (!sel.empty() && sel.size() < 200 && sel.find(L'\n') == std::wstring::npos) SetWindowTextW(g_findEdit, sel.c_str());
        LayoutFrame();
        SetFocus(g_findEdit);
        SendMessageW(g_findEdit, EM_SETSEL, 0, -1);
        RefreshFind();
    } else {
        g_view.ClearFind();
        LayoutFrame();
        SetFocus(g_view.Hwnd());
    }
}

LRESULT CALLBACK FindProc(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR) {
    if (m == WM_KEYDOWN && w == VK_RETURN) { FindStep(GetKeyState(VK_SHIFT) < 0 ? -1 : 1); return 0; }
    if (m == WM_KEYDOWN && w == VK_ESCAPE) { ShowFind(false); return 0; }
    if (m == WM_CHAR && (w == L'\r' || w == L'\n' || w == 0x1B)) return 0;
    if (m == WM_CHAR && w == 1) { SendMessageW(h, EM_SETSEL, 0, -1); return 0; }
    return DefSubclassProc(h, m, w, l);
}

// ---------------- Sag tik menusu & Uygulama Menusu ----------------

void CopyToClipboard(const std::wstring& t) {
    if (t.empty() || !OpenClipboard(g_frame)) return;
    EmptyClipboard();
    if (HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, (t.size() + 1) * sizeof(wchar_t))) {
        if (void* mem = GlobalLock(g)) {
            memcpy(mem, t.c_str(), (t.size() + 1) * sizeof(wchar_t));
            GlobalUnlock(g);
            if (!SetClipboardData(CF_UNICODETEXT, g)) GlobalFree(g);
        } else GlobalFree(g);
    }
    CloseClipboard();
}

void SaveScreenshot();
void ToggleConsole();

void ShowAppMenu() {
    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING, CM_NEW_TAB, T(L"Yeni Sekme\tCtrl+T", L"New Tab\tCtrl+T"));
    AppendMenuW(menu, MF_STRING, 2003, T(L"Ana Sayfa\tAlt+Home", L"Home\tAlt+Home"));
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, CM_FIND, T(L"Sayfada Bul…\tCtrl+F", L"Find in Page…\tCtrl+F"));
    AppendMenuW(menu, MF_STRING, CM_SHOT, T(L"Ekran Görüntüsü Kaydet\tCtrl+Shift+S", L"Save Screenshot\tCtrl+Shift+S"));
    AppendMenuW(menu, MF_STRING, CM_SOURCE, T(L"Sayfa Kaynağını Görüntüle\tCtrl+U", L"View Page Source\tCtrl+U"));
    AppendMenuW(menu, MF_STRING | (g_consoleVisible ? MF_CHECKED : 0), CM_CONSOLE, T(L"Geliştirici Konsolu\tF12", L"Developer Console\tF12"));
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, 2001, T(L"Motor Bilgisi (MerEngine + merJS)", L"Engine Info (MerEngine + merJS)"));
    {
        bool yeni = upd::Get().state == upd::State::Available || upd::Get().state == upd::State::Ready;
        std::wstring t = yeni ? T(L"merOS Shield Hakkında  ●  Güncelleme var", L"About merOS Shield  ●  Update available")
                              : T(L"merOS Shield Hakkında / Güncelleme", L"About merOS Shield / Updates");
        AppendMenuW(menu, MF_STRING, 2004, t.c_str());
    }
    AppendMenuW(menu, MF_STRING, 2002, T(L"Dil: English / Türkçe Değiştir", L"Language: Switch English / Türkçe"));
    RECT br{};
    GetWindowRect(g_menuBtn ? g_menuBtn : g_frame, &br);
    int cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN | TPM_NONOTIFY, br.left, br.bottom + 6, 0, g_frame, nullptr);
    DestroyMenu(menu);
    switch (cmd) {
    case CM_NEW_TAB: NewTab(); break;
    case CM_FIND: ShowFind(true); break;
    case CM_SHOT: SaveScreenshot(); break;
    case CM_SOURCE: ViewSource(); break;
    case CM_CONSOLE: ToggleConsole(); break;
    case 2001: Navigate(L"about:engine", NavPush); break;
    case 2004: Navigate(L"about:update", NavPush, nullptr, true); break;
    case 2003: Navigate(L"about:home", NavPush); break;
    case 2002:
        i18n::SetCurrentLanguage(i18n::GetCurrentLanguage() == i18n::Language::English ? i18n::Language::Turkish : i18n::Language::English);
        InvalidateRect(g_addr, nullptr, TRUE);
        InvalidateRect(g_frame, nullptr, FALSE);
        Reload();
        break;
    }
}

void ShowContextMenu(int link, POINT pt) {
    HMENU menu = CreatePopupMenu();
    std::wstring href;
    if (link >= 0 && size_t(link) < g_view.Layout().links.size()) {
        std::wstring raw = Trim(g_view.Layout().links[size_t(link)]);
        std::wstring lower = ToLower(raw);
        if (!raw.empty() && raw[0] != L'#' && !StartsWith(lower, L"javascript:") && !StartsWith(lower, L"meros-"))
            href = ResolveUrl(CurPage() ? CurPage()->base : L"", raw);
    }
    std::wstring sel = g_view.SelectedText();
    if (!href.empty()) {
        AppendMenuW(menu, MF_STRING, CM_OPEN_TAB, T(L"Bağlantıyı yeni sekmede aç", L"Open link in new tab"));
        AppendMenuW(menu, MF_STRING, CM_OPEN_BG, T(L"Bağlantıyı arka planda aç\tCtrl+Tık", L"Open link in background\tCtrl+Click"));
        AppendMenuW(menu, MF_STRING, CM_COPY_LINK, T(L"Bağlantı adresini kopyala", L"Copy link address"));
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    }
    if (!sel.empty()) {
        AppendMenuW(menu, MF_STRING, CM_COPY, T(L"Kopyala\tCtrl+C", L"Copy\tCtrl+C"));
        std::wstring shortSel = sel.size() > 24 ? sel.substr(0, 24) + L"…" : sel;
        for (auto& c : shortSel) if (c == L'\r' || c == L'\n' || c == L'\t') c = L' ';
        std::wstring item = std::wstring(T(L"Web'de ara: “", L"Search the web for “")) + shortSel + L"”";
        AppendMenuW(menu, MF_STRING, CM_SEARCH, item.c_str());
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    }
    AppendMenuW(menu, MF_STRING | (CurTab().histIdx > 0 ? 0 : MF_GRAYED), CM_BACK, T(L"Geri\tAlt+Sol", L"Back\tAlt+Left"));
    AppendMenuW(menu, MF_STRING | (CurTab().histIdx + 1 < int(CurTab().history.size()) ? 0 : MF_GRAYED), CM_FWD, T(L"İleri\tAlt+Sağ", L"Forward\tAlt+Right"));
    AppendMenuW(menu, MF_STRING, CM_RELOAD, T(L"Yeniden yükle\tCtrl+R", L"Reload\tCtrl+R"));
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, CM_NEW_TAB, T(L"Yeni sekme\tCtrl+T", L"New tab\tCtrl+T"));
    AppendMenuW(menu, MF_STRING, CM_SELECT_ALL, T(L"Tümünü seç\tCtrl+A", L"Select all\tCtrl+A"));
    AppendMenuW(menu, MF_STRING, CM_FIND, T(L"Sayfada bul…\tCtrl+F", L"Find in page…\tCtrl+F"));
    AppendMenuW(menu, MF_STRING, CM_SOURCE, T(L"Sayfa kaynağını görüntüle\tCtrl+U", L"View page source\tCtrl+U"));
    AppendMenuW(menu, MF_STRING, CM_SHOT, T(L"Ekran görüntüsü kaydet\tCtrl+Shift+S", L"Save screenshot\tCtrl+Shift+S"));
    AppendMenuW(menu, MF_STRING, CM_CONSOLE, T(L"Geliştirici konsolu\tF12", L"Developer console\tF12"));
    int cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY, pt.x, pt.y, 0, g_frame, nullptr);
    DestroyMenu(menu);
    switch (cmd) {
    case CM_OPEN_TAB: OpenTab(href, true, false); break;
    case CM_OPEN_BG: OpenTab(href, false, false); break;
    case CM_COPY_LINK: CopyToClipboard(href); break;
    case CM_COPY: CopyToClipboard(sel); break;
    case CM_SEARCH: OpenTab(L"https://html.duckduckgo.com/html/?q=" + UrlEncodeComponent(sel.substr(0, 400)), true, false); break;
    case CM_BACK: GoBack(); break;
    case CM_FWD: GoForward(); break;
    case CM_RELOAD: Reload(); break;
    case CM_NEW_TAB: NewTab(); break;
    case CM_SELECT_ALL: g_view.SelectAll(); break;
    case CM_FIND: ShowFind(true); break;
    case CM_SOURCE: ViewSource(); break;
    case CM_SHOT: SaveScreenshot(); break;
    case CM_CONSOLE: ToggleConsole(); break;
    }
}

LRESULT CALLBACK AddrProc(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR) {
    if (m == WM_KEYDOWN && w == VK_RETURN) {
        int n = GetWindowTextLengthW(h);
        std::wstring t(size_t(n) + 1, L'\0');
        GetWindowTextW(h, &t[0], n + 1);
        t.resize(size_t(n));
        Navigate(t, NavPush, nullptr, true);
        SetFocus(g_view.Hwnd());
        return 0;
    }
    if (m == WM_KEYDOWN && w == VK_ESCAPE) { SetWindowTextW(h, CurPage() ? CurPage()->Url().c_str() : L""); SendMessageW(h, EM_SETSEL, 0, -1); return 0; }
    if (m == WM_CHAR && (w == L'\r' || w == L'\n' || w == 0x1B)) return 0;
    if (m == WM_CHAR && w == 1) { SendMessageW(h, EM_SETSEL, 0, -1); return 0; }
    if (m == WM_SETFOCUS) { g_addrFocused = true; InvalidateRect(h, nullptr, TRUE); InvalidateRect(g_frame, &g_urlPillRect, FALSE); PostMessageW(h, EM_SETSEL, 0, -1); }
    if (m == WM_KILLFOCUS) { g_addrFocused = false; InvalidateRect(h, nullptr, TRUE); InvalidateRect(g_frame, &g_urlPillRect, FALSE); }
    if (m == WM_PAINT && !g_addrFocused && GetWindowTextLengthW(h) == 0) {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT rc;
        GetClientRect(h, &rc);
        FillRect(dc, &rc, g_brUrlBg);
        HGDIOBJ of = SelectObject(dc, g_uiFont);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, Cr(g_th.muted));
        const wchar_t* cue = i18n::Get(i18n::StringId::SearchOrAddress);
        DrawTextW(dc, cue, -1, &rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(dc, of);
        EndPaint(h, &ps);
        return 0;
    }
    return DefSubclassProc(h, m, w, l);
}

int CurBlocked() {
    PagePtr p = CurPage();
    return p ? int(p->blocked.load()) : 0;
}

void PaintFrameChrome(HWND h) {
    PAINTSTRUCT ps;
    HDC wdc = BeginPaint(h, &ps);
    RECT rc;
    GetClientRect(h, &rc);
    float s = Scale();
    const ChromeTheme& th = g_th;
    ChromeGeo g = Geo();
    bool showSb = ShouldShowStatusBar();
    int sb = showSb ? int(24 * s) : 0;
    int barBottom = BarBottom();

    if (ps.rcPaint.top < barBottom) {
        HDC dc = CreateCompatibleDC(wdc);
        HBITMAP bmp = CreateCompatibleBitmap(wdc, rc.right, barBottom);
        HGDIOBJ oldBmp = SelectObject(dc, bmp);
        RECT bandRc{0, 0, rc.right, barBottom};
        if (ID2D1DCRenderTarget* rt = BindChromeDC(dc, bandRc)) {
            rt->BeginDraw();
            rt->Clear(D2DCol(th.bg));

            // gezinme kapsulu
            D2D1_RECT_F cap = RF(g_navCapsule);
            FillRR(rt, cap, (cap.bottom - cap.top) / 2, th.surface);
            StrokeRR(rt, D2D1::RectF(cap.left + 0.5f, cap.top + 0.5f, cap.right - 0.5f, cap.bottom - 0.5f), (cap.bottom - cap.top) / 2, th.line, 1.f);

            // adres alani
            D2D1_RECT_F pf = RF(g_urlPillRect);
            float prad = 12.f * s;
            FillRR(rt, pf, prad, th.surface);
            if (g_addrFocused) StrokeRR(rt, D2D1::RectF(pf.left + 1, pf.top + 1, pf.right - 1, pf.bottom - 1), prad - 1, th.accent, 2.f * s);
            else StrokeRR(rt, D2D1::RectF(pf.left + 0.5f, pf.top + 0.5f, pf.right - 0.5f, pf.bottom - 0.5f), prad, th.line, 1.f);

            // guvenlik simgesi: merOS (dahili) / kilit (HTTPS) / uyari (HTTP) / dosya
            std::wstring secTxt(32, L'\0');
            secTxt.resize(size_t(GetWindowTextW(g_sec, &secTxt[0], 32)));
            float scx = (g_secIconRect.left + g_secIconRect.right) / 2.f + 2.f * s, scy = (pf.top + pf.bottom) / 2;
            if (secTxt.find(L"HTTPS") != std::wstring::npos) PaintIcon(rt, CiLock, scx, scy, 17.f * s, th.ok, 2.f);
            else if (secTxt.find(L"HTTP") != std::wstring::npos) PaintIcon(rt, CiWarn, scx, scy, 18.f * s, th.danger, 2.f);
            else if (secTxt.find(L"merOS") != std::wstring::npos || secTxt.empty()) DrawLogo(rt, scx - 9.f * s, scy - 9.f * s, 18.f * s);
            else PaintIcon(rt, CiFile, scx, scy, 17.f * s, th.muted, 1.8f);

            // Kalkan sayaci: bu sayfada engellenen izleyici/reklam istekleri
            int blocked = CurBlocked();
            g_shownBlocked = blocked;
            D2D1_RECT_F chip = RF(g_shieldChip);
            float crad = (chip.bottom - chip.top) / 2;
            FillRR(rt, chip, crad, blocked > 0 ? th.accentSoft : th.hover);
            uint32_t chipFg = blocked > 0 ? th.accent : th.muted;
            PaintIcon(rt, CiShield, chip.left + 14.f * s, (chip.top + chip.bottom) / 2, 15.f * s, chipFg, 2.f);
            std::wstring num = blocked > 999 ? L"999+" : std::to_wstring(blocked);
            DrawD2DText(rt, num, D2D1::RectF(chip.left + 24.f * s, chip.top, chip.right - 6.f * s, chip.bottom), 12.f * s, D2DCol(chipFg),
                        DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER, false);

            // pencere dugmeleri
            auto capBtn = [&](const RECT& r, int id, int icon) {
                D2D1_RECT_F f = RF(r);
                bool hov = g_capHover == id;
                if (hov) {
                    D2Brush hb(rt, id == 3 ? 0xE81123 : th.hover);
                    if (hb.b) rt->FillRectangle(f, hb.b);
                }
                PaintIcon(rt, icon, (f.left + f.right) / 2, (f.top + f.bottom) / 2, 16.f * s, hov && id == 3 ? 0xFFFFFF : th.icon, 1.6f);
            };
            capBtn(g_capMin, 1, CiMin);
            capBtn(g_capMax, 2, IsZoomed(h) ? CiRestore : CiMax);
            capBtn(g_capClose, 3, CiClose);

            int yCur = g.navH + g.tabsH;
            if (g_findVisible) {
                int findH = int(42 * s);
                D2Brush fb(rt, th.bg);
                RECT feRc{};
                GetWindowRect(g_findEdit, &feRc);
                MapWindowPoints(nullptr, h, reinterpret_cast<LPPOINT>(&feRc), 2);
                D2D1_RECT_F fef = D2D1::RectF(float(feRc.left) - 12.f * s, float(yCur) + 6.f * s, float(feRc.right) + 12.f * s, float(yCur) + 36.f * s);
                FillRR(rt, fef, (fef.bottom - fef.top) / 2, th.surface);
                StrokeRR(rt, fef, (fef.bottom - fef.top) / 2, th.line, 1.f);
                D2Brush ln(rt, th.line);
                if (ln.b) rt->DrawLine(D2D1::Point2F(0, float(yCur + findH) - 0.5f), D2D1::Point2F(float(rc.right), float(yCur + findH) - 0.5f), ln.b, 1.f);
                yCur += findH;
            }
            if (g_hangVisible) {
                int hangH = int(44 * s);
                D2Brush hb(rt, th.hangBg);
                if (hb.b) rt->FillRectangle(D2D1::RectF(0, float(yCur), float(rc.right), float(yCur + hangH)), hb.b);
                PaintIcon(rt, CiWarn, float(g.pad) + 14.f * s, float(yCur) + hangH / 2.f, 18.f * s, th.warn, 2.f);
                yCur += hangH;
            }
            rt->EndDraw();
        }
        BitBlt(wdc, 0, 0, rc.right, g.navH, dc, 0, 0, SRCCOPY);
        int below = g.navH + g.tabsH;
        if (barBottom > below) BitBlt(wdc, 0, below, rc.right, barBottom - below, dc, 0, below, SRCCOPY);
        SelectObject(dc, oldBmp);
        DeleteObject(bmp);
        DeleteDC(dc);
    }
    if (showSb) {
        RECT sbRc{0, rc.bottom - sb, rc.right, rc.bottom};
        FillRect(wdc, &sbRc, g_brStatusBg);
    }
    EndPaint(h, &ps);
}

void DrawModernButton(const DRAWITEMSTRUCT* dis) {
    HDC dc = dis->hDC;
    RECT rc = dis->rcItem;
    float s = Scale();
    const ChromeTheme& th = g_th;
    bool disabled = (dis->itemState & ODS_DISABLED) != 0;
    bool pressed = (dis->itemState & ODS_SELECTED) != 0;
    bool hovered = GetPropW(dis->hwndItem, L"merHover") != nullptr;
    int id = int(dis->CtlID);
    ID2D1DCRenderTarget* rt = BindChromeDC(dc, rc);
    if (!rt) return;
    rt->BeginDraw();
    bool inCapsule = id == ID_BACK || id == ID_FWD || id == ID_RELOAD || id == ID_HOME;
    bool hangBtn = id == ID_HANG_WAIT || id == ID_HANG_STOP;
    rt->Clear(D2DCol(inCapsule ? th.surface : hangBtn ? th.hangBg : th.bg));
    D2D1_RECT_F f = D2D1::RectF(0, 0, float(rc.right - rc.left), float(rc.bottom - rc.top));
    float cx = (f.left + f.right) / 2, cy = (f.top + f.bottom) / 2;
    uint32_t fg = disabled ? th.muted : th.icon;
    float fgA = disabled ? 0.45f : 1.f;
    auto hoverDisc = [&](float inset) {
        if (disabled || !(hovered || pressed)) return;
        D2D1_RECT_F r = D2D1::RectF(f.left + inset, f.top + inset, f.right - inset, f.bottom - inset);
        FillRR(rt, r, (r.bottom - r.top) / 2, pressed ? th.press : th.hover);
    };

    if (id == ID_MENU) {
        // merOS logosu: uygulama menusu
        float sz = f.bottom - f.top - (hovered || pressed ? 2.f : 4.f) * s;
        DrawLogo(rt, cx - sz / 2, cy - sz / 2, sz);
    } else if (inCapsule) {
        hoverDisc(3.f * s);
        int icon = id == ID_BACK ? CiBack : id == ID_FWD ? CiFwd : id == ID_RELOAD ? CiReload : CiHome;
        PaintIcon(rt, icon, cx, cy, 19.f * s, fg, 1.9f, fgA);
    } else if (id == ID_JS) {
        // JS anahtari: acikken vurgu rengi, kapaliyken cizgili
        D2D1_RECT_F r = D2D1::RectF(f.left + 2.f * s, f.top + 4.f * s, f.right - 2.f * s, f.bottom - 4.f * s);
        float rad = (r.bottom - r.top) / 2;
        if (g_jsEnabled) FillRR(rt, r, rad, hovered ? th.press : th.accentSoft);
        else {
            if (hovered) FillRR(rt, r, rad, th.hover);
            StrokeRR(rt, r, rad, th.line, 1.2f * s);
        }
        uint32_t c = g_jsEnabled ? th.accent : th.muted;
        D2Brush dot(rt, g_jsEnabled ? th.ok : th.danger);
        if (dot.b) rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(r.left + 13.f * s, cy), 3.5f * s, 3.5f * s), dot.b);
        DrawD2DText(rt, L"JS", D2D1::RectF(r.left + 18.f * s, r.top, r.right - 6.f * s, r.bottom), 12.f * s, D2DCol(c), DWRITE_FONT_WEIGHT_SEMI_BOLD,
                    DWRITE_TEXT_ALIGNMENT_CENTER, false);
    } else if (id == ID_CONSOLE_BTN) {
        if (g_consoleVisible.load()) FillRR(rt, D2D1::RectF(f.left + 2.f * s, f.top + 2.f * s, f.right - 2.f * s, f.bottom - 2.f * s), (f.bottom - f.top) / 2 - 2.f * s, th.accentSoft);
        hoverDisc(2.f * s);
        PaintIcon(rt, CiConsole, cx, cy, 19.f * s, g_consoleVisible.load() ? th.accent : fg, 1.7f);
    } else if (id == ID_FIND_PREV || id == ID_FIND_NEXT || id == ID_FIND_CLOSE) {
        hoverDisc(2.f * s);
        PaintIcon(rt, id == ID_FIND_PREV ? CiUp : id == ID_FIND_NEXT ? CiDown : CiClose, cx, cy, 16.f * s, fg, 2.f);
    } else if (hangBtn) {
        D2D1_RECT_F r = D2D1::RectF(f.left + 1, f.top + 1, f.right - 1, f.bottom - 1);
        float rad = (r.bottom - r.top) / 2;
        bool stop = id == ID_HANG_STOP;
        if (stop) FillRR(rt, r, rad, th.danger, hovered ? 0.9f : 1.f);
        else {
            FillRR(rt, r, rad, hovered ? th.hover : th.surface);
            StrokeRR(rt, r, rad, th.line, 1.f);
        }
        DrawD2DText(rt, WindowText(dis->hwndItem), r, 12.5f * s, D2DCol(stop ? 0xFFFFFF : th.text), DWRITE_FONT_WEIGHT_SEMI_BOLD,
                    DWRITE_TEXT_ALIGNMENT_CENTER, false);
    } else {
        hoverDisc(1.f);
        DrawD2DText(rt, WindowText(dis->hwndItem), f, 12.f * s, D2DCol(th.text), DWRITE_FONT_WEIGHT_MEDIUM, DWRITE_TEXT_ALIGNMENT_CENTER, false);
    }
    rt->EndDraw();
}

int CaptionHit(int x, int y) {
    POINT pt{x, y};
    if (PtInRect(&g_capMin, pt)) return 1;
    if (PtInRect(&g_capMax, pt)) return 2;
    if (PtInRect(&g_capClose, pt)) return 3;
    return 0;
}

LRESULT CALLBACK FrameProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_NCCALCSIZE: {
        if (w == TRUE) {
            NCCALCSIZE_PARAMS* p = reinterpret_cast<NCCALCSIZE_PARAMS*>(l);
            if (IsZoomed(h)) {
                int frame = GetSystemMetrics(SM_CXSIZEFRAME) + GetSystemMetrics(SM_CXPADDEDBORDER);
                p->rgrc[0].left   += frame;
                p->rgrc[0].top    += frame;
                p->rgrc[0].right  -= frame;
                p->rgrc[0].bottom -= frame;
            }
            return 0;
        }
        break;
    }
    case WM_NCACTIVATE:
        return TRUE;
    case WM_NCHITTEST: {
        POINT pt{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
        RECT wr;
        GetWindowRect(h, &wr);
        float s = Scale();
        int border = int(6 * s);
        bool zoomed = IsZoomed(h) != FALSE;
        if (!zoomed) {
            bool left   = pt.x < wr.left + border;
            bool right  = pt.x >= wr.right - border;
            bool top    = pt.y < wr.top + border;
            bool bottom = pt.y >= wr.bottom - border;
            if (top && left)     return HTTOPLEFT;
            if (top && right)    return HTTOPRIGHT;
            if (bottom && left)  return HTBOTTOMLEFT;
            if (bottom && right) return HTBOTTOMRIGHT;
            if (left)   return HTLEFT;
            if (right)  return HTRIGHT;
            if (top)    return HTTOP;
            if (bottom) return HTBOTTOM;
        }
        POINT cpt = pt;
        ScreenToClient(h, &cpt);
        if (CaptionHit(cpt.x, cpt.y)) return HTCLIENT;
        ChromeGeo g = Geo();
        if (cpt.y >= 0 && cpt.y < g.navH + g.tabsH) return HTCAPTION;   // bos cerceve alani: surukle / cift tikla buyut
        return HTCLIENT;
    }
    case WM_MOUSEMOVE: {
        int c = CaptionHit(GET_X_LPARAM(l), GET_Y_LPARAM(l));
        if (c != g_capHover) {
            g_capHover = c;
            InvalidateRect(h, nullptr, FALSE);
            TRACKMOUSEEVENT te{sizeof(te), TME_LEAVE, h, 0};
            TrackMouseEvent(&te);
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        if (g_capHover) { g_capHover = 0; InvalidateRect(h, nullptr, FALSE); }
        return 0;
    case WM_LBUTTONUP: {
        int c = CaptionHit(GET_X_LPARAM(l), GET_Y_LPARAM(l));
        if (c == 1) { ShowWindow(h, SW_MINIMIZE); return 0; }
        if (c == 2) { ShowWindow(h, IsZoomed(h) ? SW_RESTORE : SW_MAXIMIZE); return 0; }
        if (c == 3) { PostMessageW(h, WM_CLOSE, 0, 0); return 0; }
        break;
    }
    case WM_SETTINGCHANGE:
        // Windows acik/koyu tema degisti
        if (l && lstrcmpiW(reinterpret_cast<const wchar_t*>(l), L"ImmersiveColorSet") == 0) {
            bool dark = SystemPrefersDark();
            if (dark != g_darkUi) {
                ApplyChromeTheme(dark);
                if (CurPage() && StartsWith(ToLower(CurPage()->Url()), L"about:")) Reload();   // dahili sayfa yeni temayla
            }
        }
        break;
    case WM_CREATE: {
        g_frame = h;
        MARGINS margins{0, 0, 1, 0};
        DwmExtendFrameIntoClientArea(h, &margins);
        ApplyChromeTheme(SystemPrefersDark());

        auto btn = [&](const wchar_t* t, int id) {
            HWND b = CreateWindowExW(0, L"BUTTON", t, WS_CHILD | WS_VISIBLE | BS_OWNERDRAW, 0, 0, 10, 10, h, HMENU(INT_PTR(id)), g_inst, nullptr);
            SetWindowSubclass(b, ModernBtnProc, 3, 0);
            return b;
        };
        g_back = btn(L"", ID_BACK);
        g_fwd = btn(L"", ID_FWD);
        g_reload = btn(L"", ID_RELOAD);
        g_home = btn(L"", ID_HOME);
        g_js = btn(L"", ID_JS);
        g_consoleBtn = btn(L"", ID_CONSOLE_BTN);
        g_menuBtn = btn(L"", ID_MENU);
        g_sec = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | SS_CENTER, 0, 0, 10, 10, h, HMENU(INT_PTR(ID_SEC)), g_inst, nullptr);
        g_addr = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 0, 0, 10, 10, h, HMENU(INT_PTR(ID_ADDR)), g_inst, nullptr);
        SendMessageW(g_addr, EM_SETLIMITTEXT, 8192, 0);
        g_status = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | SS_LEFTNOWORDWRAP | SS_ENDELLIPSIS, 0, 0, 10, 10, h, HMENU(INT_PTR(ID_STATUS)), g_inst, nullptr);
        g_console = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | WS_VSCROLL, 0, 0, 10, 10, h, HMENU(INT_PTR(ID_CONSOLE)), g_inst, nullptr);
        SendMessageW(g_console, EM_SETLIMITTEXT, 0, 0);
        SendMessageW(g_console, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(10, 10));
        SetWindowSubclass(g_addr, AddrProc, 1, 0);
        g_tabsWnd = CreateWindowExW(0, L"merOSTabStrip", L"", WS_CHILD | WS_VISIBLE, 0, 0, 10, 10, h, nullptr, g_inst, nullptr);
        g_findEdit = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | ES_AUTOHSCROLL, 0, 0, 10, 10, h, HMENU(INT_PTR(ID_FIND_EDIT)), g_inst, nullptr);
        SendMessageW(g_findEdit, EM_SETCUEBANNER, TRUE, LPARAM(T(L"Sayfada bul", L"Find in page")));
        SetWindowSubclass(g_findEdit, FindProc, 2, 0);
        g_findInfo = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | SS_LEFT, 0, 0, 10, 10, h, HMENU(INT_PTR(ID_FIND_INFO)), g_inst, nullptr);
        g_findPrev = btn(L"", ID_FIND_PREV);
        g_findNext = btn(L"", ID_FIND_NEXT);
        g_findClose = btn(L"", ID_FIND_CLOSE);
        for (HWND f : {g_findPrev, g_findNext, g_findClose}) ShowWindow(f, SW_HIDE);
        g_hangText = CreateWindowExW(0, L"STATIC", T(L"Bu sayfa yanıt vermiyor. Bekleyebilir ya da sayfanın betiklerini durdurabilirsiniz; diğer sekmeler etkilenmez.",
                                                    L"This page isn't responding. You can wait or stop its scripts; other tabs are not affected."),
                                     WS_CHILD | SS_LEFTNOWORDWRAP | SS_ENDELLIPSIS, 0, 0, 10, 10, h, HMENU(INT_PTR(ID_HANG_TEXT)), g_inst, nullptr);
        g_hangWait = btn(T(L"Bekle", L"Wait"), ID_HANG_WAIT);
        g_hangStop = btn(T(L"Sayfayı durdur", L"Stop page"), ID_HANG_STOP);
        for (HWND f : {g_hangText, g_hangWait, g_hangStop}) ShowWindow(f, SW_HIDE);
        g_view.Create(h, g_inst);
        g_measurer = g_view.Measurer();
        g_view.onRelayout = RequestViewLayout;
        g_view.onScrolled = [](float y) { if (CurPage()) CurPage()->scrollY = y; };
        SetTimer(h, T_WATCHDOG, 1000, nullptr);
        g_view.onMiddleClick = [](int link) {
            if (link >= 0 && size_t(link) < g_view.Layout().links.size()) {
                std::wstring raw = Trim(g_view.Layout().links[size_t(link)]);
                std::wstring lower = ToLower(raw);
                if (raw.empty() || raw[0] == L'#' || StartsWith(lower, L"javascript:") || StartsWith(lower, L"meros-")) return;
                OpenTab(ResolveUrl(CurPage() ? CurPage()->base : L"", raw), false, false);
            }
        };
        g_view.onContext = [](int link, int, POINT pt) { ShowContextMenu(link, pt); };
        g_view.onClick = OnViewClick;
        g_view.onChar = OnViewChar;
        g_view.onKey = OnViewKey;
        g_view.onHover = [](const std::wstring& href) {
            bool before = ShouldShowStatusBar();
            SetStatus(href.empty() ? L"" : ResolveUrl(CurPage() ? CurPage()->base : L"", href));
            if (ShouldShowStatusBar() != before) LayoutFrame();
        };
        MakeFonts();
        UpdateButtons();
        SetWindowPos(h, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        PaintFrameChrome(h);
        return 0;
    case WM_DRAWITEM: {
        const DRAWITEMSTRUCT* dis = reinterpret_cast<const DRAWITEMSTRUCT*>(l);
        if (dis && dis->CtlType == ODT_BUTTON) {
            DrawModernButton(dis);
            return TRUE;
        }
        break;
    }
    case WM_SIZE:
        LayoutFrame();
        return 0;
    case WM_DPICHANGED: {
        RECT* r = reinterpret_cast<RECT*>(l);
        SetWindowPos(h, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        MakeFonts();
        LayoutFrame();
        return 0;
    }
    case WM_CTLCOLOREDIT: {
        HDC dc = HDC(w);
        if (HWND(l) == g_addr || HWND(l) == g_findEdit) {
            SetTextColor(dc, Cr(g_th.text));
            SetBkColor(dc, Cr(g_th.surface));
            return LRESULT(g_brUrlBg);
        }
        if (HWND(l) == g_console) {
            SetTextColor(dc, Cr(g_th.consoleText));
            SetBkColor(dc, Cr(g_th.consoleBg));
            return LRESULT(g_brConBg);
        }
        break;
    }
    case WM_CTLCOLORSTATIC: {
        HDC dc = HDC(w);
        if (HWND(l) == g_console) {
            SetTextColor(dc, Cr(g_th.consoleText));
            SetBkColor(dc, Cr(g_th.consoleBg));
            return LRESULT(g_brConBg);
        }
        if (HWND(l) == g_hangText) {
            SetTextColor(dc, Cr(g_th.hangText));
            SetBkColor(dc, Cr(g_th.hangBg));
            return LRESULT(g_brHang);
        }
        SetTextColor(dc, Cr(g_th.muted));
        SetBkColor(dc, Cr(g_th.bg));
        return LRESULT(g_brNavBg);
    }
    case WM_COMMAND:
        if (LOWORD(w) == ID_FIND_EDIT && HIWORD(w) == EN_CHANGE) { RefreshFind(); return 0; }
        switch (LOWORD(w)) {
        case ID_FIND_PREV: FindStep(-1); SetFocus(g_findEdit); return 0;
        case ID_FIND_NEXT: FindStep(1); SetFocus(g_findEdit); return 0;
        case ID_FIND_CLOSE: ShowFind(false); return 0;
        case ID_HANG_WAIT: HangWait(); SetFocus(g_view.Hwnd()); return 0;
        case ID_HANG_STOP: StopPageScripts(); SetFocus(g_view.Hwnd()); return 0;
        case ID_BACK: GoBack(); return 0;
        case ID_FWD: GoForward(); return 0;
        case ID_RELOAD: Reload(); return 0;
        case ID_HOME: Navigate(L"about:home", NavPush); return 0;
        case ID_CONSOLE_BTN: ToggleConsole(); return 0;
        case ID_MENU: ShowAppMenu(); return 0;
        case ID_JS:
            g_jsEnabled = !g_jsEnabled;
            InvalidateRect(g_js, nullptr, FALSE);
            Reload();
            SetFocus(g_view.Hwnd());
            return 0;
        }
        break;
    case WM_TIMER:
        if (w == T_WATCHDOG) {
            UpdateHangBar();
            bool changed = false;
            for (auto& t : g_tabs) {
                bool hung = t->page && t->page->Hung();
                if (!hung && t->loading) { PagePtr lp = FindPage(t->nav->load()); hung = lp && !lp->ready && lp->Hung(); }
                if (hung != t->hungShown) { t->hungShown = hung; changed = true; }
            }
            if (changed) InvalidateTabs();
            if (CurBlocked() != g_shownBlocked) InvalidateRect(h, &g_urlPillRect, FALSE);
            return 0;
        }
        KillTimer(h, w);
        if (w == T_REPAINT) {
            InvalidateRect(g_view.Hwnd(), nullptr, FALSE);
            InvalidateTabs();
        } else if (w == T_SNAPSHOT) {
            g_view.SaveSnapshot(g_snapshotPath);
            if (!g_logPath.empty() && CurPage()) {
                std::wstring all = L"URL: " + CurPage()->Url() + L"\r\n";
                for (auto& ln : CurPage()->Log()) all += ln + L"\r\n";
                WriteUtf8File(g_logPath, all);
            }
            DestroyWindow(h);
        } else if (w == T_REFRESH && CurPage() && !CurPage()->refreshUrl.empty()) {
            if (CurPage()->internal && CurPage()->refreshUrl == L"about:update") Navigate(L"about:update", NavReload, nullptr, true);
            else Navigate(CurPage()->refreshUrl, NavPush);
        }
        return 0;
    case WM_APP_UI:
        DrainUi();
        return 0;
    case WM_APP_VIDEO: {
        std::map<std::pair<int, std::wstring>, VideoMail> mail;
        {
            std::lock_guard<std::mutex> g(g_vmMu);
            mail.swap(g_vmLatest);
            g_vmPosted = false;
        }
        for (auto& kv : mail) {
            PageState* pp = PageById(kv.first.first);
            if (!pp || !kv.second.px) continue;
            bool resized = pp->images->UpdateVideo(kv.first.second, UINT(kv.second.w), UINT(kv.second.h), *kv.second.px, !g_snapshotPath.empty());
            bool cur = CurPage().get() == pp;
            if (resized) {
                pp->Post([pp, cur]() { if (cur) pp->layoutQueued = true; else pp->needRestyle = true; });
            }
            if (cur) g_view.InvalidateImageKey(kv.first.second);
        }
        return 0;
    }
    case WM_SETFOCUS:
        SetFocus(g_view.Hwnd());
        return 0;
    case WM_DESTROY: {
        KillTimer(h, T_WATCHDOG);
        g_shuttingDown = true;
        for (auto& t : g_tabs) {
            t->nav->store(0);
            if (t->page) t->page->Stop();
        }
        {
            std::lock_guard<std::mutex> g(g_pagesMu);
            for (auto& kv : g_pages) if (PagePtr p = kv.second.lock()) p->Stop();
        }
        g_view.SetPage(ViewPage());
        g_tabs.clear();
        if (g_chromeRT) { g_chromeRT->Release(); g_chromeRT = nullptr; }
        if (g_roundStroke) { g_roundStroke->Release(); g_roundStroke = nullptr; }
        if (g_chromeDW) { g_chromeDW->Release(); g_chromeDW = nullptr; }
        if (g_chromeD2D) { g_chromeD2D->Release(); g_chromeD2D = nullptr; }
        PostQuitMessage(0);
        return 0;
    }
    }
    return DefWindowProcW(h, m, w, l);
}

// Isletim sistemi seviyesinde ek korumalar
void HardenProcess() {
    HeapSetInformation(nullptr, HeapEnableTerminationOnCorruption, nullptr, 0);
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32); // DLL ele gecirme (hijacking) onlemi

    PROCESS_MITIGATION_IMAGE_LOAD_POLICY il{};
    il.NoRemoteImages = 1;
    il.NoLowMandatoryLabelImages = 1;
    il.PreferSystem32Images = 1;
    SetProcessMitigationPolicy(ProcessImageLoadPolicy, &il, sizeof(il));

    PROCESS_MITIGATION_EXTENSION_POINT_DISABLE_POLICY ep{};
    ep.DisableExtensionPoints = 1; // eski AppInit/hook DLL enjeksiyonlarini kapat
    SetProcessMitigationPolicy(ProcessExtensionPointDisablePolicy, &ep, sizeof(ep));

    PROCESS_MITIGATION_STRICT_HANDLE_CHECK_POLICY hc{};
    hc.RaiseExceptionOnInvalidHandleReference = 1;
    hc.HandleExceptionsPermanentlyEnabled = 1;
    SetProcessMitigationPolicy(ProcessStrictHandleCheckPolicy, &hc, sizeof(hc));

    PROCESS_MITIGATION_FONT_DISABLE_POLICY fp{};
    fp.DisableNonSystemFonts = 1; // yalnizca sistem fontlari (font ayristirici saldirilarina karsi)
    SetProcessMitigationPolicy(ProcessFontDisablePolicy, &fp, sizeof(fp));
}

} // namespace

// ---------------- Cokme kaydi ----------------
// Islenmemis istisnada exe'nin yanina merOS_cokme.txt (istisna kodu, adres, yigin: modul+ofset) ve
// merOS_cokme.dmp (kucuk bellek dokumu) yazar. Gelistirici PDB ile tam yeri bulur.
static wchar_t g_crashDir[MAX_PATH];
static LONG WINAPI CrashFilter(EXCEPTION_POINTERS* ep) {
    static volatile LONG once = 0;
    if (InterlockedExchange(&once, 1)) return EXCEPTION_EXECUTE_HANDLER;
    wchar_t path[MAX_PATH + 32];
    swprintf(path, MAX_PATH + 32, L"%smerOS_cokme.txt", g_crashDir);
    HANDLE f = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f != INVALID_HANDLE_VALUE) {
        char buf[512];
        DWORD wr;
        auto put = [&](const char* s) { WriteFile(f, s, DWORD(strlen(s)), &wr, nullptr); };
        SYSTEMTIME t; GetLocalTime(&t);
        snprintf(buf, sizeof buf, "merOS Shield cokme kaydi %04d-%02d-%02d %02d:%02d:%02d\r\nistisna: 0x%08lX  adres: %p  is parcacigi: %lu\r\n",
                 t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond,
                 (unsigned long)ep->ExceptionRecord->ExceptionCode, ep->ExceptionRecord->ExceptionAddress, (unsigned long)GetCurrentThreadId());
        put(buf);
        if (ep->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && ep->ExceptionRecord->NumberParameters >= 2) {
            snprintf(buf, sizeof buf, "erisim: %s 0x%llX\r\n", ep->ExceptionRecord->ExceptionInformation[0] ? "yazma" : "okuma",
                     (unsigned long long)ep->ExceptionRecord->ExceptionInformation[1]);
            put(buf);
        }
        put("yigin (modul+ofset):\r\n");
        HANDLE proc = GetCurrentProcess(), th = GetCurrentThread();
        SymInitialize(proc, nullptr, TRUE);
        CONTEXT ctx = *ep->ContextRecord;
        STACKFRAME64 sf = {};
#if defined(_M_X64) || defined(__x86_64__)
        DWORD mach = IMAGE_FILE_MACHINE_AMD64;
        sf.AddrPC.Offset = ctx.Rip; sf.AddrFrame.Offset = ctx.Rbp; sf.AddrStack.Offset = ctx.Rsp;
#else
        DWORD mach = IMAGE_FILE_MACHINE_I386;
        sf.AddrPC.Offset = ctx.Eip; sf.AddrFrame.Offset = ctx.Ebp; sf.AddrStack.Offset = ctx.Esp;
#endif
        sf.AddrPC.Mode = sf.AddrFrame.Mode = sf.AddrStack.Mode = AddrModeFlat;
        for (int i = 0; i < 48; i++) {
            if (!StackWalk64(mach, proc, th, &sf, &ctx, nullptr, SymFunctionTableAccess64, SymGetModuleBase64, nullptr)) break;
            DWORD64 pc = sf.AddrPC.Offset;
            if (!pc) break;
            HMODULE mod = nullptr;
            char mname[MAX_PATH] = "?";
            if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)pc, &mod) && mod) {
                char full[MAX_PATH];
                if (GetModuleFileNameA(mod, full, MAX_PATH)) { const char* b = strrchr(full, '\\'); snprintf(mname, sizeof mname, "%s", b ? b + 1 : full); }
            }
            char symtxt[300] = "";
            alignas(SYMBOL_INFO) char symbuf[sizeof(SYMBOL_INFO) + 256];
            SYMBOL_INFO* si = reinterpret_cast<SYMBOL_INFO*>(symbuf);
            si->SizeOfStruct = sizeof(SYMBOL_INFO); si->MaxNameLen = 255;
            DWORD64 disp = 0;
            if (SymFromAddr(proc, pc, &disp, si)) snprintf(symtxt, sizeof symtxt, "  %s+0x%llX", si->Name, (unsigned long long)disp);
            IMAGEHLP_LINE64 ln = {}; ln.SizeOfStruct = sizeof ln; DWORD ldisp = 0;
            char lntxt[300] = "";
            if (SymGetLineFromAddr64(proc, pc, &ldisp, &ln)) snprintf(lntxt, sizeof lntxt, "  (%s:%lu)", ln.FileName, (unsigned long)ln.LineNumber);
            snprintf(buf, sizeof buf, "  #%02d %s+0x%llX%s%s\r\n", i, mname, (unsigned long long)(mod ? pc - DWORD64(mod) : pc), symtxt, lntxt);
            put(buf);
        }
        CloseHandle(f);
    }
    swprintf(path, MAX_PATH + 32, L"%smerOS_cokme.dmp", g_crashDir);
    HANDLE d = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (d != INVALID_HANDLE_VALUE) {
        MINIDUMP_EXCEPTION_INFORMATION mi = {GetCurrentThreadId(), ep, FALSE};
        MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), d, MINIDUMP_TYPE(MiniDumpWithThreadInfo | MiniDumpWithIndirectlyReferencedMemory), &mi, nullptr, nullptr);
        CloseHandle(d);
    }
    // koyu, sakin bir bildirim (parlak hata ekrani yerine)
    MessageBoxW(nullptr, L"merOS Shield beklenmedik bir hatayla kapandı.\n\nAyrıntılar exe'nin yanındaki merOS_cokme.txt dosyasına yazıldı.", L"merOS Shield", MB_OK | MB_ICONWARNING);
    return EXCEPTION_EXECUTE_HANDLER;
}
static void InstallCrashHandler() {
    DWORD n = GetModuleFileNameW(nullptr, g_crashDir, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) { g_crashDir[0] = 0; }
    else { wchar_t* s = wcsrchr(g_crashDir, L'\\'); if (s) s[1] = 0; else g_crashDir[0] = 0; }
    SetUnhandledExceptionFilter(CrashFilter);
    // yakalanmamis C++ istisnasi / abort da kayda dussun
    std::set_terminate([]() { RaiseException(0xE0000ABCu, EXCEPTION_NONCONTINUABLE, 0, nullptr); std::abort(); });
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR cmd, int show) {
    InstallCrashHandler();
    upd::Init();
    HardenProcess();
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED); if (PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_TURKISH || PRIMARYLANGID(GetUserDefaultLangID()) == LANG_TURKISH) i18n::SetCurrentLanguage(i18n::Language::Turkish);
    g_inst = inst;
    INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&icc);
    if (!NetInit()) {
        MessageBoxW(nullptr, i18n::Get(i18n::StringId::NetInitFailed), kAppName, MB_ICONERROR);
        return 1;
    }
    PageView::Register(inst);

    WNDCLASSEXW wc{sizeof(wc)};
    wc.lpfnWndProc = FrameProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = GetSysColorBrush(COLOR_BTNFACE);
    wc.lpszClassName = L"merOSShieldFrame";
    wc.hIcon = LoadIcon(nullptr, IDI_SHIELD);
    RegisterClassExW(&wc);

    WNDCLASSEXW tc{sizeof(tc)};
    tc.style = CS_DBLCLKS | CS_HREDRAW;
    tc.lpfnWndProc = TabsProc;
    tc.hInstance = inst;
    tc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    tc.lpszClassName = L"merOSTabStrip";
    RegisterClassExW(&tc);

    InsertTab(0);   // ilk sekme (pencere olusturulmadan once: arayuz CurTab() kullanir)

    // Komut satiri: [--snapshot <png>] [--window <G>x<Y>] [adres veya dosya]
    //   --snapshot: sayfayi yukle, goruntusunu kaydet ve kapan (test/otomasyon icin)
    std::wstring start = (cmd && *cmd) ? Trim(cmd) : L"";
    int winW = 1280, winH = 860;
    auto nextToken = [&]() {
        std::wstring tok;
        start = Trim(start);
        if (!start.empty() && start[0] == L'"') {
            size_t e = start.find(L'"', 1);
            tok = start.substr(1, e == std::wstring::npos ? std::wstring::npos : e - 1);
            start = e == std::wstring::npos ? L"" : start.substr(e + 1);
        } else {
            size_t e = start.find(L' ');
            tok = start.substr(0, e);
            start = e == std::wstring::npos ? L"" : start.substr(e + 1);
        }
        return tok;
    };
    std::vector<std::wstring> extraTabs;   // --newtab <adres>: ek sekmeler
    while (StartsWith(Trim(start), L"--")) {
        std::wstring flag = nextToken();
        if (flag == L"--snapshot") g_snapshotPath = nextToken();
        else if (flag == L"--log") g_logPath = nextToken();
        else if (flag == L"--wait") g_snapshotWait = UINT(std::max(500, std::min(_wtoi(nextToken().c_str()), 600000)));
        else if (flag == L"--newtab") { std::wstring u = nextToken(); if (!u.empty() && extraTabs.size() < 20) extraTabs.push_back(u); }
        else if (flag == L"--window") {
            std::wstring v = nextToken();
            size_t x = v.find(L'x');
            if (x != std::wstring::npos) {
                winW = std::max(400, std::min(_wtoi(v.c_str()), 7680));
                winH = std::max(300, std::min(_wtoi(v.c_str() + x + 1), 4320));
            }
        }
    }
    start = Trim(start);
    if (!start.empty() && start[0] == L'"') { start.erase(0, 1); if (!start.empty() && start.back() == L'"') start.pop_back(); }
    if (start.empty()) start = L"about:home";

    HWND h = CreateWindowExW(0, wc.lpszClassName, kAppName, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                             CW_USEDEFAULT, CW_USEDEFAULT, winW, winH, nullptr, nullptr, inst, nullptr);
    if (!h) return 1;
    ShowWindow(h, show);
    upd::CheckAsync(true);   // arka planda sessiz denetim: yeni surum varsa menude isaret
    UpdateWindow(h);
    Navigate(start, NavPush, nullptr, true);
    for (auto& u : extraTabs) OpenTab(u, false, true);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        if (msg.message == WM_KEYDOWN || msg.message == WM_SYSKEYDOWN) {
            bool ctrl = GetKeyState(VK_CONTROL) < 0, alt = GetKeyState(VK_MENU) < 0;
            WPARAM k = msg.wParam;
            bool shift = GetKeyState(VK_SHIFT) < 0;
            if (k == VK_F5 || (ctrl && k == 'R')) { Reload(); continue; }
            if (ctrl && k == 'T' && !shift) { NewTab(); continue; }
            if (ctrl && shift && k == 'T') { ReopenClosedTab(); continue; }
            if ((ctrl && k == 'W') || (ctrl && k == VK_F4)) { CloseTab(g_cur); continue; }
            if (ctrl && k == VK_TAB) { if (g_tabs.size() > 1) ActivateTab((g_cur + (shift ? g_tabs.size() - 1 : 1)) % g_tabs.size()); continue; }
            if (ctrl && (k == VK_NEXT || k == VK_PRIOR)) { if (g_tabs.size() > 1) ActivateTab((g_cur + (k == VK_PRIOR ? g_tabs.size() - 1 : 1)) % g_tabs.size()); continue; }
            if (ctrl && !shift && k >= '1' && k <= '9') { ActivateTab(k == '9' ? g_tabs.size() - 1 : size_t(k - '1')); continue; }
            if ((ctrl && k == 'F') || k == VK_F3) {
                if (k == VK_F3 && g_findVisible) FindStep(shift ? -1 : 1);
                else ShowFind(true);
                continue;
            }
            if (k == VK_ESCAPE && g_findVisible && msg.hwnd != g_addr) { ShowFind(false); continue; }
            if (ctrl && k == 'U') { ViewSource(); continue; }
            if (k == VK_F12 || (ctrl && GetKeyState(VK_SHIFT) < 0 && k == 'J')) { ToggleConsole(); continue; }
            if (ctrl && shift && k == 'S') { SaveScreenshot(); continue; }
            if (ctrl && GetKeyState(VK_SHIFT) < 0 && k == 'D') { SavePageDump(); continue; }
            if ((ctrl && k == 'L') || k == VK_F6 || (alt && k == 'D')) { SetFocus(g_addr); SendMessageW(g_addr, EM_SETSEL, 0, -1); continue; }
            if ((alt && k == VK_LEFT) || k == VK_BROWSER_BACK) { GoBack(); continue; }
            if ((alt && k == VK_RIGHT) || k == VK_BROWSER_FORWARD) { GoForward(); continue; }
            if (alt && k == VK_HOME) { Navigate(L"about:home", NavPush); continue; }
            if (ctrl && (k == VK_OEM_PLUS || k == VK_ADD)) { g_view.SetZoom(g_view.Zoom() * 1.1f); continue; }
            if (ctrl && (k == VK_OEM_MINUS || k == VK_SUBTRACT)) { g_view.SetZoom(g_view.Zoom() / 1.1f); continue; }
            if (ctrl && (k == '0' || k == VK_NUMPAD0)) { g_view.SetZoom(1.f); continue; }
            if (k == VK_BACK && msg.hwnd == g_view.Hwnd() && g_view.FocusNode() < 0) { GoBack(); continue; }
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    // sekme is parcaciklarinin kapanmasini kisa sure bekle (ag istegi bekleyen varsa birakilir)
    for (int i = 0; i < 100 && g_pageThreads.load() > 0; i++) Sleep(20);
    {
        std::lock_guard<std::mutex> g(g_uiMu);
        g_uiQ.clear();
    }
    bool threadsLeft = g_pageThreads.load() > 0;
    if (!threadsLeft) g_measurer.reset();
    NetShutdown();
    CoUninitialize();
    // hala calisan bir sekme is parcacigi varsa (orn. yanit bekleyen ag istegi) statik nesneler onun
    // altindan yok edilmesin: sureci dogrudan sonlandir
    if (threadsLeft) ExitProcess(UINT(msg.wParam));
    return int(msg.wParam);
}
