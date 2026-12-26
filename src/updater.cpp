// merOS Shield - GitHub Releases guncellemesi: Windows platform kismi
// Calisan exe yeniden adlandirilir (merOSShield.exe.old), yenisi yerine konur; eski dosya sonraki acilista silinir.
#include "updater.h"
#include <windows.h>
#include "util.h"

namespace mer {
namespace upd {
namespace platform {

namespace {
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
} // namespace

// exe'nin yanindaki merOS_guncelleme.txt (ilk satir: sahip/depo ya da https://github.com/sahip/depo)
std::wstring RepoSetting(const std::wstring& fallback) {
    std::wstring path = ExeDir() + L"merOS_guncelleme.txt";
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return fallback;
    char buf[512] = {};
    DWORD got = 0;
    ReadFile(f, buf, sizeof(buf) - 1, &got, nullptr);
    CloseHandle(f);
    std::string s(buf, got);
    size_t e = s.find_first_of("\r\n");
    if (e != std::string::npos) s.resize(e);
    std::wstring w = Trim(FromUtf8(reinterpret_cast<const uint8_t*>(s.data()), s.size()));
    const std::wstring gh = L"github.com/";
    size_t p = ToLower(w).find(gh);
    if (p != std::wstring::npos) {
        w = w.substr(p + gh.size());
        size_t a = w.find(L'/');
        if (a != std::wstring::npos) { size_t b = w.find_first_of(L"/?#", a + 1); if (b != std::wstring::npos) w.resize(b); }
    }
    if (w.size() > 4 && ToLower(w.substr(w.size() - 4)) == L".git") w.resize(w.size() - 4);
    return w.empty() ? fallback : w;
}

void Cleanup() {
    std::wstring exe = ExePath();
    if (!exe.empty()) { DeleteFileW((exe + L".old").c_str()); DeleteFileW((exe + L".new").c_str()); }
}

const wchar_t* AssetSuffix() { return L".exe"; }

bool ValidPackage(const std::string& body, std::wstring& err) {
    if (body.size() < 64 * 1024 || body[0] != 'M' || body[1] != 'Z') { err = L"İndirilen dosya geçerli bir Windows programı değil."; return false; }
    return true;
}

bool Install(const std::string& body, const std::wstring&, std::wstring& err) {
    std::wstring exe = ExePath();
    if (exe.empty()) { err = L"Program yolu alınamadı."; return false; }
    std::wstring tmp = exe + L".new", old = exe + L".old";
    HANDLE f = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) {
        err = L"Program klasörüne yazılamıyor (izin yok). merOS Shield'ı yazılabilir bir klasöre taşıyın ya da yönetici olarak çalıştırın.";
        return false;
    }
    DWORD wr = 0;
    bool ok = WriteFile(f, body.data(), DWORD(body.size()), &wr, nullptr) && wr == body.size();
    FlushFileBuffers(f);
    CloseHandle(f);
    if (!ok) { DeleteFileW(tmp.c_str()); err = L"Yeni dosya yazılamadı (disk dolu olabilir)."; return false; }
    DeleteFileW(old.c_str());
    if (!MoveFileExW(exe.c_str(), old.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileW(tmp.c_str());
        err = L"Çalışan program yeniden adlandırılamadı (hata " + std::to_wstring(GetLastError()) + L").";
        return false;
    }
    if (!MoveFileExW(tmp.c_str(), exe.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DWORD e = GetLastError();
        MoveFileExW(old.c_str(), exe.c_str(), MOVEFILE_REPLACE_EXISTING);   // geri al
        DeleteFileW(tmp.c_str());
        err = L"Yeni sürüm yerine konamadı (hata " + std::to_wstring(e) + L"); eski sürüm korundu.";
        return false;
    }
    return true;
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

} // namespace platform
} // namespace upd
} // namespace mer
