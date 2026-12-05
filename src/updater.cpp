// merOS Shield - GitHub Releases ile guncelleme (Windows)
#include "updater.h"
#include <windows.h>
#include <bcrypt.h>
#include <algorithm>
#include <cwctype>
#include <mutex>
#include <thread>
#include <vector>
#include "json.h"
#include "net.h"
#include "url.h"
#include "util.h"
#include "version.h"
#pragma comment(lib, "bcrypt.lib")

namespace mer {
namespace upd {

namespace {

std::mutex g_mu;
Status g_st;
bool g_busy = false;
std::string g_digest;      // "sha256:..." (GitHub asset digest alani; varsa dogrulanir)
std::wstring g_assetUrl;

std::wstring ExePath() {
    wchar_t buf[MAX_PATH * 2];
    DWORD n = GetModuleFileNameW(nullptr, buf, DWORD(sizeof(buf) / sizeof(buf[0])));
    return (n == 0 || n >= sizeof(buf) / sizeof(buf[0])) ? std::wstring() : std::wstring(buf, n);
}
std::wstring ExeDir() {
    std::wstring p = ExePath();
    size_t s = p.find_last_of(L"\\/");
    return s == std::wstring::npos ? std::wstring() : p.substr(0, s + 1);
}

bool ValidRepo(const std::wstring& r) {
    size_t sl = r.find(L'/');
    if (sl == std::wstring::npos || sl == 0 || sl + 1 >= r.size() || r.find(L'/', sl + 1) != std::wstring::npos || r.size() > 140) return false;
    for (wchar_t c : r) if (!(iswalnum(c) || c == L'-' || c == L'_' || c == L'.' || c == L'/')) return false;
    return r.find(L"..") == std::wstring::npos;
}

std::wstring ReadRepoSetting() {
    std::wstring path = ExeDir() + L"merOS_guncelleme.txt";
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return kUpdateRepo;
    char buf[512] = {};
    DWORD got = 0;
    ReadFile(f, buf, sizeof(buf) - 1, &got, nullptr);
    CloseHandle(f);
    std::string s(buf, got);
    size_t e = s.find_first_of("\r\n");
    if (e != std::string::npos) s.resize(e);
    std::wstring w = Trim(FromUtf8(reinterpret_cast<const uint8_t*>(s.data()), s.size()));
    // tam adres de kabul: https://github.com/sahip/depo
    const std::wstring gh = L"github.com/";
    size_t p = ToLower(w).find(gh);
    if (p != std::wstring::npos) {
        w = w.substr(p + gh.size());
        size_t a = w.find(L'/');
        if (a != std::wstring::npos) { size_t b = w.find_first_of(L"/?#", a + 1); if (b != std::wstring::npos) w.resize(b); }
    }
    if (w.size() > 4 && ToLower(w.substr(w.size() - 4)) == L".git") w.resize(w.size() - 4);
    return ValidRepo(w) ? w : std::wstring(kUpdateRepo);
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

std::string Sha256Hex(const std::string& data) {
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE h = nullptr;
    unsigned char out[32];
    std::string hex;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) return hex;
    if (BCryptCreateHash(alg, &h, nullptr, 0, nullptr, 0, 0) == 0) {
        size_t off = 0;
        while (off < data.size()) {
            ULONG n = ULONG(std::min<size_t>(data.size() - off, 1 << 20));
            BCryptHashData(h, (PUCHAR)(data.data() + off), n, 0);
            off += n;
        }
        if (BCryptFinishHash(h, out, 32, 0) == 0) {
            static const char* d = "0123456789abcdef";
            for (unsigned char c : out) { hex += d[c >> 4]; hex += d[c & 15]; }
        }
        BCryptDestroyHash(h);
    }
    BCryptCloseAlgorithmProvider(alg, 0);
    return hex;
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
        SetState(State::Error, L"Güncelleme deposu ayarlanmamış. src\\version.h içindeki kUpdateRepo değerine ya da exe'nin yanındaki merOS_guncelleme.txt dosyasına GitHub deponu yaz (örnek: mert/merOSShield).");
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
    // uygun dosya: once "merOSShield*.exe", yoksa ilk .exe
    std::wstring aName, aUrl;
    uint64_t aSize = 0;
    std::string digest;
    if (const JsonValue* as = j.Get(L"assets")) {
        for (int pass = 0; pass < 2 && aUrl.empty(); pass++) {
            for (auto& a : as->a) {
                std::wstring n = str(a.Get(L"name")), ln = ToLower(n);
                bool exe = ln.size() > 4 && ln.substr(ln.size() - 4) == L".exe";
                if (!exe || (pass == 0 && ln.find(L"meros") == std::wstring::npos)) continue;
                aName = n;
                aUrl = str(a.Get(L"browser_download_url"));
                const JsonValue* sz = a.Get(L"size");
                aSize = sz && sz->t == JsonValue::Num ? uint64_t(sz->n) : 0;
                std::wstring dg = str(a.Get(L"digest"));
                digest = ToUtf8(ToLower(dg));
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
    g_st.checkedAt = double(GetTickCount64());
    g_assetUrl = aUrl;
    g_digest = digest;
    if (tag.empty()) { g_st.state = quiet ? State::Idle : State::Error; g_st.error = L"Sürüm etiketi (tag) yok."; return; }
    if (CompareVersions(tag, g_st.current) > 0) {
        g_st.state = State::Available;
        g_st.error = aUrl.empty() ? L"Bu sürümde merOSShield.exe dosyası yok; sürüm sayfasından elle indirin." : L"";
    } else {
        g_st.state = State::UpToDate;
        g_st.error.clear();
    }
}

void DoInstall() {
    std::wstring url, name;
    std::string digest;
    {
        std::lock_guard<std::mutex> lk(g_mu);
        url = g_assetUrl; digest = g_digest; name = g_st.assetName;
        g_st.state = State::Downloading; g_st.got = 0; g_st.total = g_st.assetSize; g_st.error.clear();
    }
    // yalnizca GitHub'in kendi indirme adresleri (yonlendirme objects.githubusercontent.com'a gider)
    Url u = ParseUrl(url);
    if (!u.ok || u.scheme != L"https" || (u.host != L"github.com" && u.host != L"objects.githubusercontent.com" && u.host != L"release-assets.githubusercontent.com")) {
        SetState(State::Error, L"Güvenilmeyen indirme adresi.");
        return;
    }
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
    if (!fu.ok || fu.scheme != L"https" || !(fu.host == L"github.com" || EndsWith(fu.host, L".githubusercontent.com"))) {
        SetState(State::Error, L"İndirme beklenmeyen bir adrese yönlendirildi.");
        return;
    }
    // dogrulama: Windows calistirilabilir dosyasi + (varsa) GitHub SHA-256 ozeti
    if (r.body.size() < 64 * 1024 || r.body[0] != 'M' || r.body[1] != 'Z') { SetState(State::Error, L"İndirilen dosya geçerli bir Windows programı değil."); return; }
    if (!digest.empty()) {
        std::string want = digest.rfind("sha256:", 0) == 0 ? digest.substr(7) : digest;
        if (Sha256Hex(r.body) != want) { SetState(State::Error, L"Doğrulama başarısız: SHA-256 özeti GitHub'daki ile eşleşmiyor. Dosya kullanılmadı."); return; }
    }
    // yerine koy: calisan exe -> .old, yeni -> exe
    std::wstring exe = ExePath();
    if (exe.empty()) { SetState(State::Error, L"Program yolu alınamadı."); return; }
    std::wstring tmp = exe + L".new", old = exe + L".old";
    HANDLE f = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) {
        SetState(State::Error, L"Program klasörüne yazılamıyor (izin yok). merOS Shield'ı yazılabilir bir klasöre taşıyın ya da yönetici olarak çalıştırın.");
        return;
    }
    DWORD wr = 0;
    bool ok = WriteFile(f, r.body.data(), DWORD(r.body.size()), &wr, nullptr) && wr == r.body.size();
    FlushFileBuffers(f);
    CloseHandle(f);
    if (!ok) { DeleteFileW(tmp.c_str()); SetState(State::Error, L"Yeni dosya yazılamadı (disk dolu olabilir)."); return; }
    DeleteFileW(old.c_str());
    if (!MoveFileExW(exe.c_str(), old.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileW(tmp.c_str());
        SetState(State::Error, L"Çalışan program yeniden adlandırılamadı (hata " + std::to_wstring(GetLastError()) + L").");
        return;
    }
    if (!MoveFileExW(tmp.c_str(), exe.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DWORD e = GetLastError();
        MoveFileExW(old.c_str(), exe.c_str(), MOVEFILE_REPLACE_EXISTING);   // geri al
        DeleteFileW(tmp.c_str());
        SetState(State::Error, L"Yeni sürüm yerine konamadı (hata " + std::to_wstring(e) + L"); eski sürüm korundu.");
        return;
    }
    (void)name;
    SetState(State::Ready);
}

} // namespace

int CompareVersions(const std::wstring& a, const std::wstring& b) {
    auto x = VerParts(a), y = VerParts(b);
    size_t n = std::max(x.size(), y.size());
    x.resize(n, 0); y.resize(n, 0);
    for (size_t i = 0; i < n; i++) if (x[i] != y[i]) return x[i] < y[i] ? -1 : 1;
    return 0;
}

void Init() {
    std::wstring exe = ExePath();
    if (!exe.empty()) { DeleteFileW((exe + L".old").c_str()); DeleteFileW((exe + L".new").c_str()); }
    std::lock_guard<std::mutex> lk(g_mu);
    g_st.current = kAppVersion;
    g_st.repo = ReadRepoSetting();
}

Status Get() {
    std::lock_guard<std::mutex> lk(g_mu);
    return g_st;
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

bool Restart() {
    std::wstring exe = ExePath();
    if (exe.empty()) return false;
    STARTUPINFOW si = {sizeof(si)};
    PROCESS_INFORMATION pi = {};
    std::wstring cmd = L"\"" + exe + L"\"";
    if (!CreateProcessW(exe.c_str(), &cmd[0], nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) return false;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}

} // namespace upd
} // namespace mer
