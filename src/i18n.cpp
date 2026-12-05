// merOS Shield - Uluslararasılaştırma ve Yerelleştirme (i18n) Katmanı
#include "i18n.h"
#include <windows.h>
#include <winhttp.h>
#include <atomic>
#include <cstdio>

namespace mer {
namespace i18n {

namespace {

std::atomic<Language> g_currentLanguage{Language::English};

std::atomic<bool> g_darkTheme{false};

// Dahili sayfa stilleri: Android surumuyle ayni renkler; $XX belirtecleri temaya gore doldurulur
const wchar_t* kPageCssTpl =
    L"<style>"
    L"body{margin:0;background:$BG;color:$FG;font-family:'Segoe UI',sans-serif}"
    L".w{max-width:760px;margin:0 auto;padding:56px 28px 36px}"
    L".logo{width:72px;height:72px;border-radius:22px;background:linear-gradient(135deg,#2856ff,#7c3aed);margin:0 auto 16px;"
    L"box-shadow:0 10px 28px rgba(60,70,240,.30);color:#fff;font-size:42px;font-weight:700;text-align:center;line-height:66px}"
    L"h1{font-size:30px;font-weight:700;margin:0}"
    L".bas{text-align:center}.bas h1{text-align:center}"
    L".alt{color:$MU;font-size:15px;margin:6px 0 30px;line-height:1.5}.bas .alt{text-align:center}"
    L".ara{display:flex;align-items:center;gap:10px;max-width:600px;margin:0 auto 36px;background:$CA;border:1px solid $LI;"
    L"border-radius:28px;padding:6px 6px 6px 22px;box-shadow:0 4px 18px rgba(0,0,0,.06)}"
    L".ara input[name=q]{flex:1;height:38px;border:none;font-size:16px;background:$CA;color:$FG}"
    L".ara button{border:none;border-radius:22px;background:$AC;color:$BG;font-size:14px;font-weight:600;padding:11px 22px}"
    L".kis{display:flex;flex-wrap:wrap;max-width:640px;margin:0 auto 26px}"
    L".k{display:block;width:25%;text-align:center;margin:0 0 22px;color:$FG;font-size:13px;text-decoration:none;white-space:nowrap;overflow:hidden;text-overflow:ellipsis}"
    L".i{display:block;width:58px;height:58px;border-radius:19px;margin:0 auto 8px;color:#fff;font-size:24px;font-weight:700;line-height:58px;text-align:center}"
    L".kart{background:$CA;border:1px solid $LI;border-radius:22px;padding:20px 22px;margin:0 auto 16px;max-width:600px}"
    L".kart b{display:block;font-size:16px;margin-bottom:4px}.kart p{color:$MU;font-size:13px;margin:0 0 10px;line-height:1.5}"
    L".cip{display:inline-block;background:$CH;color:$AC;border-radius:999px;padding:7px 13px;font-size:12px;font-weight:600;margin:6px 6px 0 0}"
    L".dip{text-align:center;color:$MU;font-size:12px;margin-top:26px}"
    L".hata{width:76px;height:76px;border-radius:38px;background:$CH;color:$AC;font-size:40px;font-weight:700;line-height:76px;text-align:center;margin:0 0 22px}"
    L".u{word-wrap:break-word;color:$MU;font-size:13px}"
    L".dugme{display:inline-block;margin-top:18px;background:$AC;color:$BG;border-radius:22px;padding:11px 24px;font-size:14px;font-weight:600;text-decoration:none}"
    L"a{color:$AC;text-decoration:none}"
    L"ol{margin:0;padding-left:22px;line-height:1.7}"
    L".kart h3{margin:0 0 10px;font-size:16px}"
    L"code{background:$CH;border-radius:6px;padding:2px 6px;font-family:Consolas,monospace;font-size:13px}"
    L"</style>";

// Metin Tablosu - İngilizce (Varsayılan)
const wchar_t* const kStringsEn[] = {
    // UI & Durum çubuğu
    /* AppName */               L"merOS Shield",
    /* SearchOrAddress */       L"Search with DuckDuckGo or enter web address",
    /* NewTab */               L"New Tab",
    /* Loading */               L"Loading: ",
    /* LoadingImages */         L"Loading images (%d)   ",
    /* BlockedTrackers */       L"Blocked trackers: %d   ",
    /* JsErrors */              L"JS: %d error(s) (F12)",
    /* JsOk */                  L"JS \x2714",
    /* JsDisabled */            L"JS disabled",
    /* SnapshotSaved */         L"Page snapshot saved: ",
    /* SnapshotFailed */        L"Failed to save page snapshot.",
    /* ScriptLoadFailed */      L"Failed to load script: ",
    /* NetInitFailed */         L"Failed to initialize network layer.",
    /* PageTruncated */         L"<p><i>[Page truncated at 24 MB limit]</i></p>",
    /* InlineScript */          L"inline",

    // Dahili Sayfalar - Giriş (Home)
    /* HomeTitle */             L"New Tab",
    /* HomeTagline */           L"A fast, security-focused browser powered by custom engines <b>MerEngine</b> and <b>merJS</b>.",
    /* HomeSearchPlaceholder */ L"Search with DuckDuckGo or enter web address",
    /* HomeSearchButton */      L"Search",
    /* HomeSecurityTitle */     L"Security",
    /* HomeSecItem1 */          L"HTTPS only (TLS 1.2 / 1.3), certificate errors are never bypassed",
    /* HomeSecItem2 */          L"Tracker and ad servers blocked, no third-party cookies, Referer trimmed to origin",
    /* HomeSecItem3 */          L"Sandboxed JavaScript: step, memory, and recursion limits, no popups",
    /* HomeSecItem4 */          L"No automatic downloads, mixed content blocked",
    /* HomeShortcuts */         L"Shortcuts: Ctrl+L address, F5 reload, F12 console, Alt+\x2190/\x2192 back/forward, Ctrl+T new tab, Ctrl+W close, Ctrl+Tab switch, Ctrl+F find, Ctrl+U source, Ctrl +/- zoom. Engine info: <a href='about:engine'>about:engine</a>",

    // Dahili Sayfalar - Motor (Engine)
    /* EngineTitle */           L"MerEngine 0.2 + merJS 0.1",
    /* EngineSubtitle */        L"Engines built from scratch for merOS Shield.",
    /* EnginePipelineTitle */   L"Pipeline",
    /* EnginePipeline1 */       L"Network: WinHTTP + SChannel (HTTP/2, gzip, TLS 1.3), parallel subresource download",
    /* EnginePipeline2 */       L"HTML parser \x2192 DOM (node and depth bounded)",
    /* EnginePipeline3 */       L"CSS: selectors (attribute, :not, :first-child, +, ~), <code>var()</code>, <code>@media</code>, flexbox, grid",
    /* EnginePipeline4 */       L"merJS: ES2020+, classes, Promise, async/await, Map/Set, RegExp, JSON, DOM API, TypedArrays, TextEncoder/Decoder, MSE, Intl",
    /* EnginePipeline5 */       L"Layout: block, inline, list, table, flex, grid, images, form fields",
    /* EnginePipeline6 */       L"Rendering: Direct2D + DirectWrite (GPU), WIC images, Windows Media Foundation Video Decoder",
    /* EngineTestTitle */       L"JS Test",
    /* EngineTestFail */        L"JavaScript is disabled or failed to run.",
    /* EngineTestOk */          L"merJS is running \x2714  ",

    // Uyarı & Hata Sayfaları
    /* InsecureWarningTitle */   L"No secure connection",
    /* InsecureWarningBody */    L"This site does not seem to support HTTPS. Everything sent via HTTP (search queries, login credentials) can be intercepted and modified by others on the network.",
    /* InsecureWarningAction */  L"I understand the risk, open this site with insecure HTTP",
    /* InvalidAddressTitle */    L"Invalid address",
    /* InvalidAddressBody */     L"Could not understand this address.",
    /* BlockedSchemeTitle */     L"Blocked",
    /* BlockedSchemeBody */      L"\"%s:\" addresses are not opened for security reasons.",
    /* SuspiciousAddressTitle */ L"Suspicious address",
    /* SuspiciousAddressBody */  L"This address contains the \"user@server\" deception used to hide the actual host. Destination host: %s",
    /* SuspiciousAddressAction */L"Continue to %s anyway",
    /* PageNotFoundTitle */      L"Page not found",
    /* PageNotFoundBody */       L"This internal page does not exist.",
    /* UnsupportedFileTitle */   L"File not opened",
    /* UnsupportedFileBody */    L"This content type (%s) cannot be displayed by the engine. Automatic downloads are disabled for your safety.",
    /* PageLoadFailedTitle */    L"Could not load page",

    // Ağ Hataları
    /* NetErrTlsFailure */       L"Could not establish a secure connection. The site's certificate is invalid, expired, or uses an unsupported TLS version. merOS Shield blocked this page for your security.",
    /* NetErrNameNotResolved */  L"Server not found. The address may be misspelled, or you may not have an internet connection.",
    /* NetErrCannotConnect */    L"Could not connect to the server.",
    /* NetErrTimeout */          L"The server did not respond in time.",
    /* NetErrRedirectFailed */   L"The site tried to redirect from a secure (HTTPS) connection to an insecure (HTTP) address. This was blocked.",
    /* NetErrUnrecognizedScheme*/L"This address type is not supported.",
    /* NetErrOperationCancelled*/L"The request was cancelled.",
    /* NetErrGeneric */          L"Network error (code %u)."
};

// Metin Tablosu - Türkçe (Alternatif)
const wchar_t* const kStringsTr[] = {
    // UI & Durum çubuğu
    /* AppName */               L"merOS Shield",
    /* SearchOrAddress */       L"DuckDuckGo ile ara veya web adresi yaz",
    /* NewTab */               L"Yeni Sekme",
    /* Loading */               L"Y\u00FCkleniyor: ",
    /* LoadingImages */         L"Resimler y\u00FCkleniyor (%d)   ",
    /* BlockedTrackers */       L"Engellenen izleyici: %d   ",
    /* JsErrors */              L"JS: %d hata (F12)",
    /* JsOk */                  L"JS \x2714",
    /* JsDisabled */            L"JS kapal\u0131",
    /* SnapshotSaved */         L"Sayfa g\u00F6r\u00FCnt\u00FCs\u00FC kaydedildi: ",
    /* SnapshotFailed */        L"Sayfa g\u00F6r\u00FCnt\u00FCs\u00FC kaydedilemedi.",
    /* ScriptLoadFailed */      L"Betik y\u00FCklenemedi: ",
    /* NetInitFailed */         L"A\u011F katman\u0131 ba\u015Flat\u0131lamad\u0131.",
    /* PageTruncated */         L"<p><i>[Sayfa 24 MB s\u0131n\u0131r\u0131nda kesildi]</i></p>",
    /* InlineScript */          L"sat\u0131r i\u00E7i",

    // Dahili Sayfalar - Giriş (Home)
    /* HomeTitle */             L"Yeni Sekme",
    /* HomeTagline */           L"Kendi motorumuz <b>MerEngine</b> ve JavaScript motorumuz <b>merJS</b> ile \u00E7al\u0131\u015Fan, g\u00FCvenlik ve h\u0131z odakl\u0131 taray\u0131c\u0131.",
    /* HomeSearchPlaceholder */ L"DuckDuckGo ile ara veya web adresi yaz",
    /* HomeSearchButton */      L"Ara",
    /* HomeSecurityTitle */     L"G\u00FCvenlik",
    /* HomeSecItem1 */          L"Yaln\u0131zca HTTPS (TLS 1.2 / 1.3), sertifika hatalar\u0131 asla atlanmaz",
    /* HomeSecItem2 */          L"\u0130zleyici ve reklam sunucular\u0131 engellenir, \u00FC\u00E7\u00FCnc\u00FC taraf \u00E7erez yok, Referer yaln\u0131zca k\u00F6ken",
    /* HomeSecItem3 */          L"JavaScript korumal\u0131 \u00E7al\u0131\u015F\u0131r: ad\u0131m, bellek ve \u00F6zyineleme s\u0131n\u0131rlar\u0131, a\u00E7\u0131l\u0131r pencere yok",
    /* HomeSecItem4 */          L"Otomatik indirme yok, kar\u0131\u015F\u0131k i\u00E7erik engelli",
    /* HomeShortcuts */         L"K\u0131sayollar: Ctrl+L adres, F5 yenile, F12 konsol, Alt+\x2190/\x2192 geri/ileri, Ctrl+T yeni sekme, Ctrl+W kapat, Ctrl+Tab sekme de\u011Fi\u015Ftir, Ctrl+F bul, Ctrl+U kaynak, Ctrl +/- yak\u0131nla\u015Ft\u0131r. Motor bilgisi: <a href='about:motor'>about:motor</a>",

    // Dahili Sayfalar - Motor (Engine)
    /* EngineTitle */           L"MerEngine 0.2 + merJS 0.1",
    /* EngineSubtitle */        L"merOS Shield'\u0131n s\u0131f\u0131rdan yaz\u0131lm\u0131\u015F motorlar\u0131.",
    /* EnginePipelineTitle */   L"Boru hatt\u0131",
    /* EnginePipeline1 */       L"A\u011F: WinHTTP + SChannel (HTTP/2, gzip, TLS 1.3), paralel alt kaynak indirme",
    /* EnginePipeline2 */       L"HTML ayr\u0131\u015Ft\u0131r\u0131c\u0131 \x2192 DOM (d\u00FC\u011F\u00FCm ve derinlik s\u0131n\u0131rl\u0131)",
    /* EnginePipeline3 */       L"CSS: se\u00E7iciler (\u00F6znitelik, :not, :first-child, +, ~), <code>var()</code>, <code>@media</code>, flexbox, grid",
    /* EnginePipeline4 */       L"merJS: ES2020+, s\u0131n\u0131flar, Promise, async/await, Map/Set, RegExp, JSON, DOM API, TypedArrays, TextEncoder/Decoder, MSE, Intl",
    /* EnginePipeline5 */       L"Yerle\u015Fim: blok, sat\u0131r i\u00E7i, liste, tablo, flex, grid, resim, form alanlar\u0131",
    /* EnginePipeline6 */       L"\u00C7izim: Direct2D + DirectWrite (GPU), resimler WIC ile, Windows Media Foundation Video Decoder",
    /* EngineTestTitle */       L"JS testi",
    /* EngineTestFail */        L"JavaScript kapal\u0131 ya da \u00E7al\u0131\u015Fmad\u0131.",
    /* EngineTestOk */          L"merJS \u00E7al\u0131\u015F\u0131yor \x2714  ",

    // Uyarı & Hata Sayfaları
    /* InsecureWarningTitle */   L"G\u00FCvenli ba\u011Flant\u0131 yok",
    /* InsecureWarningBody */    L"Bu site HTTPS desteklemiyor gibi g\u00F6r\u00FCn\u00FCyor. HTTP ile g\u00F6nderilen her \u015Fey (aranan kelimeler, girilen bilgiler) a\u011Fdaki ba\u015Fkalar\u0131 taraf\u0131ndan okunabilir ve de\u011Fi\u015Ftirilebilir.",
    /* InsecureWarningAction */  L"Riski anl\u0131yorum, bu siteyi g\u00FCvensiz HTTP ile a\u00E7",
    /* InvalidAddressTitle */    L"Ge\u00E7ersiz adres",
    /* InvalidAddressBody */     L"Bu adres anla\u015F\u0131lamad\u0131.",
    /* BlockedSchemeTitle */     L"Engellendi",
    /* BlockedSchemeBody */      L"\"%s:\" adresleri g\u00FCvenlik nedeniyle a\u00E7\u0131lmaz.",
    /* SuspiciousAddressTitle */ L"\u015E\u00FCpheli adres",
    /* SuspiciousAddressBody */  L"Bu adres, ger\u00E7ek sunucu ad\u0131n\u0131 gizlemek i\u00E7in kullan\u0131lan \"kullan\u0131c\u0131@sunucu\" hilesini i\u00E7eriyor. As\u0131l gidilecek sunucu: %s",
    /* SuspiciousAddressAction */L"Yine de %s adresine git",
    /* PageNotFoundTitle */      L"Sayfa bulunamad\u0131",
    /* PageNotFoundBody */       L"Bu dahili sayfa yok.",
    /* UnsupportedFileTitle */   L"Dosya a\u00E7\u0131lmad\u0131",
    /* UnsupportedFileBody */    L"Bu i\u00E7erik t\u00FCr\u00FC (%s) motor taraf\u0131ndan g\u00F6sterilemiyor. G\u00FCvenli\u011Fin i\u00E7in otomatik indirme yap\u0131lmaz.",
    /* PageLoadFailedTitle */    L"Sayfa a\u00E7\u0131lamad\u0131",

    // Ağ Hataları
    /* NetErrTlsFailure */       L"G\u00FCvenli ba\u011Flant\u0131 kurulamad\u0131. Sitenin sertifikas\u0131 ge\u00E7ersiz, s\u00FCresi dolmu\u015F veya bu site eski bir TLS s\u00FCr\u00FCm\u00FC kullan\u0131yor. merOS Shield bu sayfay\u0131 g\u00FCvenli\u011Fin i\u00E7in a\u00E7mad\u0131.",
    /* NetErrNameNotResolved */  L"Sunucu bulunamad\u0131. Adres yanl\u0131\u015F yaz\u0131lm\u0131\u015F olabilir ya da internet ba\u011Flant\u0131n yok.",
    /* NetErrCannotConnect */    L"Sunucuya ba\u011Flan\u0131lamad\u0131.",
    /* NetErrTimeout */          L"Sunucu zaman\u0131nda yan\u0131t vermedi.",
    /* NetErrRedirectFailed */   L"Site, g\u00FCvenli (HTTPS) ba\u011Flant\u0131dan g\u00FCvensiz (HTTP) adrese y\u00F6nlendirmeye \u00E7al\u0131\u015Ft\u0131. Bu engellendi.",
    /* NetErrUnrecognizedScheme*/L"Bu adres t\u00FCr\u00FC desteklenmiyor.",
    /* NetErrOperationCancelled*/L"\u0130stek iptal edildi.",
    /* NetErrGeneric */          L"A\u011F hatas\u0131 (kod %u)."
};

} // namespace

Language GetCurrentLanguage() {
    return g_currentLanguage.load();
}

void SetCurrentLanguage(Language lang) {
    g_currentLanguage.store(lang);
}

const wchar_t* GetLanguageCode() {
    return (GetCurrentLanguage() == Language::English) ? L"en-US" : L"tr-TR";
}

const wchar_t* GetLanguageCodeShort() {
    return (GetCurrentLanguage() == Language::English) ? L"en" : L"tr";
}

std::vector<std::wstring> GetLanguageList() {
    if (GetCurrentLanguage() == Language::English) {
        return { L"en-US", L"en", L"tr-TR", L"tr" };
    } else {
        return { L"tr-TR", L"tr", L"en-US", L"en" };
    }
}

std::wstring GetAcceptLanguageHeader() {
    if (GetCurrentLanguage() == Language::English) {
        return L"Accept-Language: en-US,en;q=0.9,tr-TR;q=0.8,tr;q=0.7\r\n";
    } else {
        return L"Accept-Language: tr-TR,tr;q=0.9,en-US;q=0.8,en;q=0.7\r\n";
    }
}

const wchar_t* Get(StringId id) {
    return Get(id, GetCurrentLanguage());
}

const wchar_t* Get(StringId id, Language lang) {
    size_t idx = static_cast<size_t>(id);
    if (idx >= static_cast<size_t>(StringId::Count_)) return L"";
    if (lang == Language::English) {
        return kStringsEn[idx];
    } else {
        return kStringsTr[idx];
    }
}

std::wstring NetErrorText(DWORD e) {
    Language lang = GetCurrentLanguage();
    switch (e) {
    case ERROR_WINHTTP_SECURE_FAILURE:
    case ERROR_WINHTTP_SECURE_CERT_DATE_INVALID:
    case ERROR_WINHTTP_SECURE_CERT_CN_INVALID:
    case ERROR_WINHTTP_SECURE_INVALID_CA:
    case ERROR_WINHTTP_SECURE_CERT_REV_FAILED:
    case ERROR_WINHTTP_SECURE_CERT_REVOKED:
    case ERROR_WINHTTP_SECURE_INVALID_CERT:
    case ERROR_WINHTTP_SECURE_CHANNEL_ERROR:
        return Get(StringId::NetErrTlsFailure, lang);
    case ERROR_WINHTTP_NAME_NOT_RESOLVED:
        return Get(StringId::NetErrNameNotResolved, lang);
    case ERROR_WINHTTP_CANNOT_CONNECT:
    case ERROR_WINHTTP_CONNECTION_ERROR:
        return Get(StringId::NetErrCannotConnect, lang);
    case ERROR_WINHTTP_TIMEOUT:
        return Get(StringId::NetErrTimeout, lang);
    case ERROR_WINHTTP_REDIRECT_FAILED:
        return Get(StringId::NetErrRedirectFailed, lang);
    case ERROR_WINHTTP_UNRECOGNIZED_SCHEME:
        return Get(StringId::NetErrUnrecognizedScheme, lang);
    case ERROR_WINHTTP_OPERATION_CANCELLED:
        return Get(StringId::NetErrOperationCancelled, lang);
    case ERROR_FILE_NOT_FOUND:
    case ERROR_PATH_NOT_FOUND:
        return lang == Language::Turkish ? L"Dosya bulunamad\u0131. Ta\u015F\u0131nm\u0131\u015F, silinmi\u015F ya da ad\u0131 de\u011Fi\u015Fmi\u015F olabilir."
                                         : L"File not found. It may have been moved, deleted or renamed.";
    case ERROR_ACCESS_DENIED:
        return lang == Language::Turkish ? L"Bu dosyay\u0131 okuma izni yok." : L"Access to this file was denied.";
    default: {
        wchar_t buf[128];
        const wchar_t* fmt = Get(StringId::NetErrGeneric, lang);
        swprintf(buf, 128, fmt, e);
        return buf;
    }
    }
}

void SetDarkTheme(bool dark) { g_darkTheme = dark; }
bool IsDarkTheme() { return g_darkTheme; }

std::wstring PageCss() {
    bool d = g_darkTheme;
    std::wstring css = kPageCssTpl;
    const wchar_t* map[][2] = {{L"$BG", d ? L"#0d0f14" : L"#f5f6fa"}, {L"$FG", d ? L"#e8eaf0" : L"#171a21"}, {L"$MU", d ? L"#9aa1ad" : L"#6b7280"},
                               {L"$CA", d ? L"#181b22" : L"#ffffff"}, {L"$LI", d ? L"#262a33" : L"#e4e7ee"}, {L"$CH", d ? L"#1f2a4d" : L"#e8edff"},
                               {L"$AC", d ? L"#8ea6ff" : L"#3550f0"}};
    for (auto& m : map) {
        size_t at;
        while ((at = css.find(m[0])) != std::wstring::npos) css.replace(at, 3, m[1]);
    }
    return css;
}

std::wstring GetHomePageHtml() {
    Language lang = GetCurrentLanguage();
    bool en = lang == Language::English;
    struct Tile { const wchar_t *tr, *en, *letter, *color, *urlTr, *urlEn; };
    static const Tile tiles[] = {
        {L"YouTube", L"YouTube", L"Y", L"#ff2741", L"https://www.youtube.com/", L"https://www.youtube.com/"},
        {L"Vikipedi", L"Wikipedia", L"V", L"#4b5563", L"https://tr.wikipedia.org/", L"https://en.wikipedia.org/"},
        {L"DuckDuckGo", L"DuckDuckGo", L"D", L"#de5833", L"https://html.duckduckgo.com/html/", L"https://html.duckduckgo.com/html/"},
        {L"GitHub", L"GitHub", L"G", L"#24292f", L"https://github.com/", L"https://github.com/"},
        {L"Ekşi Sözlük", L"Ekşi Sözlük", L"E", L"#5aa02c", L"https://eksisozluk.com/", L"https://eksisozluk.com/"},
        {L"BBC Türkçe", L"BBC News", L"B", L"#b80000", L"https://www.bbc.com/turkce", L"https://www.bbc.com/news"},
        {L"Hacker News", L"Hacker News", L"H", L"#ff6600", L"https://news.ycombinator.com/", L"https://news.ycombinator.com/"},
        {L"Stack Overflow", L"Stack Overflow", L"S", L"#f48024", L"https://stackoverflow.com/", L"https://stackoverflow.com/"},
    };
    std::wstring html = L"<!doctype html><html><head><title>";
    html += Get(StringId::HomeTitle, lang);
    html += L"</title>" + PageCss() + L"</head><body><div class=w><div class=bas><div class=logo>m</div><h1>merOS Shield</h1><p class=alt>";
    html += en ? L"Light. Fast. Its own engine." : L"Hafif. Hızlı. Kendi motoru.";
    html += L"</p></div><form class=ara action='https://html.duckduckgo.com/html/' method=get><input name=q placeholder='";
    html += Get(StringId::HomeSearchPlaceholder, lang);
    html += L"'><button>";
    html += en ? L"Search" : L"Ara";
    html += L"</button></form><div class=kis>";
    for (const Tile& t : tiles)
        html += std::wstring(L"<a class=k href='") + (en ? t.urlEn : t.urlTr) + L"'><span class=i style='background:" + t.color + L"'>" + t.letter +
                L"</span>" + (en ? t.en : t.tr) + L"</a>";
    html += L"</div><div class=kart><b>";
    if (en) {
        html += L"Shield is on</b><p>Tracker and ad domains are blocked before they load; the counter in the address bar shows how many on this page.</p>"
                L"<span class=cip>Tracker blocking</span><span class=cip>No third-party cookies</span><span class=cip>Cookies never written to disk</span>"
                L"<span class=cip>Each tab isolated</span>";
    } else {
        html += L"Kalkan açık</b><p>İzleyici ve reklam alan adları yüklenmeden engellenir; adres satırındaki sayacı bu sayfada kaç tanesinin "
                L"engellendiğini gösterir.</p><span class=cip>İzleyici engelleme</span><span class=cip>Üçüncü taraf çerez yok</span>"
                L"<span class=cip>Çerezler diske yazılmaz</span><span class=cip>Her sekme yalıtılmış</span>";
    }
    html += L"</div><p class=dip>MerEngine + merJS &nbsp;·&nbsp; <a href='about:engine'>";
    html += en ? L"Engine info" : L"Motor bilgisi";
    html += L"</a> &nbsp;·&nbsp; ";
    html += en ? L"<b>EN</b> | <a href='about:lang?tr'>TR</a>" : L"<a href='about:lang?en'>EN</a> | <b>TR</b>";
    html += L"</p></div></body></html>";
    return html;
}

std::wstring GetEnginePageHtml() {
    Language lang = GetCurrentLanguage();

    std::wstring html;
    html += L"<!doctype html><html><head><title>MerEngine</title>";
    html += PageCss();
    html += L"</head><body><div class=w><h1>";
    html += Get(StringId::EngineTitle, lang);
    html += L"</h1><p class=alt>";
    html += Get(StringId::EngineSubtitle, lang);
    html += L"</p>";

    html += L"<div class=kart><h3>";
    html += Get(StringId::EnginePipelineTitle, lang);
    html += L"</h3><ol>";
    html += L"<li>"; html += Get(StringId::EnginePipeline1, lang); html += L"</li>";
    html += L"<li>"; html += Get(StringId::EnginePipeline2, lang); html += L"</li>";
    html += L"<li>"; html += Get(StringId::EnginePipeline3, lang); html += L"</li>";
    html += L"<li>"; html += Get(StringId::EnginePipeline4, lang); html += L"</li>";
    html += L"<li>"; html += Get(StringId::EnginePipeline5, lang); html += L"</li>";
    html += L"<li>"; html += Get(StringId::EnginePipeline6, lang); html += L"</li>";
    html += L"</ol></div>";

    html += L"<div class=kart><h3>";
    html += Get(StringId::EngineTestTitle, lang);
    html += L"</h3><p id=jt>";
    html += Get(StringId::EngineTestFail, lang);
    html += L"</p>";
    html += L"<script>document.getElementById('jt').textContent = '";
    html += Get(StringId::EngineTestOk, lang);
    html += L"' + [1,2,3].map(x => x * x).join(' \x00B7 ') + '  \x00B7  ' + new Date().toLocaleDateString();</script></div>";

    html += L"<p class=alt><a href='about:home'>&#x2190; ";
    html += (lang == Language::English) ? L"Back to New Tab" : L"Yeni Sekmeye D\u00F6n";
    html += L"</a></p>";

    html += L"</div></body></html>";
    return html;
}

} // namespace i18n
} // namespace mer
