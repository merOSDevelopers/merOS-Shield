// merOS Shield - ağ katmanı (WinHTTP + Windows SChannel TLS)
#pragma once
#include <windows.h>
#include <atomic>
#include <functional>
#include <memory>
#include <string>

namespace mer {

struct FetchResult {
    bool ok = false;
    DWORD status = 0;          // HTTP durum kodu
    DWORD error = 0;           // WinHTTP hata kodu
    std::string body;
    std::wstring contentType;
    std::wstring finalUrl;     // yonlendirmelerden sonraki adres
    bool truncated = false;
    std::wstring rawHeaders;   // CRLF ile ayrilmis yanit basliklari
    std::wstring statusText;   // HTTP durum metni (orn. OK)
};

struct FetchOptions {
    std::wstring method = L"GET";
    std::string body;                 // POST govdesi
    std::wstring contentType;         // POST icerik turu
    bool cookies = false;             // yalnizca birinci taraf belge istekleri (oturumluk, diske yazilmaz)
    std::wstring referer;             // bos = gonderme
    std::wstring extraHeaders;        // CRLF ile ayrilmis ek basliklar
    std::wstring userAgent;           // bos = varsayilan merOS kimligi
    std::function<void(uint64_t got, uint64_t total)> progress;   // indirme ilerlemesi (total 0: bilinmiyor)
};

// Referer politikasi (Chrome varsayilani "strict-origin-when-cross-origin"):
// ayni koken -> tam adres (parca haric), baska koken -> yalnizca koken + "/", HTTPS'ten HTTP'ye -> hic.
// YouTube gomulu oynaticisi Referer olmadan "Video player configuration error" (hata 153) verir.
std::wstring ReferrerFor(const std::wstring& docUrl, const std::wstring& target);
FetchOptions SubresourceOpts(const std::wstring& docUrl, const std::wstring& target);

bool NetInit();
void NetShutdown();

// Is parcaciginda cagrilir. cancel != expected olursa indirme yarida kesilir.
FetchResult Fetch(const std::wstring& url, size_t maxBytes, const std::atomic<int>* cancel = nullptr, int expected = 0,
                  const FetchOptions* opt = nullptr);

std::wstring DecodeBody(const std::string& body, const std::wstring& contentType);

// WebSocket (RFC 6455). WsOpen ve WsReceive engelleyicidir: is parcaciginda cagrilir.
struct WsConn;   // opak baglanti
struct WsOpenResult {
    std::shared_ptr<WsConn> conn;   // bos: basarisiz
    std::wstring protocol;          // sunucunun sectigi alt protokol
    DWORD status = 0, error = 0;
};
WsOpenResult WsOpen(const std::wstring& url, const std::wstring& protocols, const std::wstring& origin, const std::wstring& extraHeaders);
// Bir tam ileti alir (parcalar birlestirilir). 0: ileti, 1: karsi taraf kapatti (code/reason), -1: hata/iptal
int WsReceive(WsConn& c, std::string& data, bool& binary, int& code, std::string& reason);
bool WsSend(WsConn& c, const std::string& data, bool binary);
void WsClose(WsConn& c, int code, const std::string& reason);   // kapatma el sikismasini baslatir
void WsAbort(WsConn& c);                                         // hemen kes (sayfa kapandi)
std::wstring NetErrorText(DWORD err);

} // namespace mer
