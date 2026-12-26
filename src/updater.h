// merOS Shield - GitHub Releases ile guncelleme (Windows + Android)
// Akis: Denetle -> (guncel | yeni surum var) -> Simdi guncelle (indir + SHA-256 dogrula) -> Yeniden baslat / Yukleyiciyi ac.
// Ortak kisim: updater_common.cpp (denetleme, indirme, dogrulama, about:update sayfasi).
// Platform kismi: Windows -> updater.cpp (exe degistirme), Android -> android/jni/meros_android.cpp (APK yukleyici).
#pragma once
#include <cstdint>
#include <string>

namespace mer {
namespace upd {

enum class State { Idle, Checking, UpToDate, Available, Downloading, Ready, Error };

struct Status {
    State state = State::Idle;
    std::wstring current;      // bu surum
    std::wstring latest;       // GitHub'daki son surum etiketi
    std::wstring releaseName;  // surum basligi
    std::wstring notes;        // surum notlari (duz metin / markdown)
    std::wstring releaseUrl;   // github.com surum sayfasi
    std::wstring published;    // yayin tarihi (YYYY-AA-GG)
    std::wstring assetName;
    uint64_t assetSize = 0;
    uint64_t got = 0, total = 0;   // indirme ilerlemesi
    std::wstring error;
    std::wstring repo;
    double checkedAt = 0;      // ms (steady_clock)
};

void Init();                       // acilista: eski dosyalari temizle, depo ayarini oku
Status Get();                      // anlik durum (is parcacigi guvenli)
void CheckAsync(bool quiet);       // arka planda denetle (quiet: hata durumunda Idle'a don)
void InstallAsync();               // yeni surumu indir, dogrula, platforma ver
bool Restart();                    // Windows: yeni exe'yi baslat. Android: APK yukleyicisini yeniden ac
int CompareVersions(const std::wstring& a, const std::wstring& b);   // -1, 0, 1

// about:update sayfasi: sorgudaki eylemi (check / install) uygular, ilk ziyarette denetler.
// "restart" eylemini cagiran yapar (pencereyi kapatma platforma ozgu).
void HandleQuery(const std::wstring& query);
// Sayfanin HTML'i. mobile: dar ekran duzeni ve Android metinleri.
std::wstring PageHtml(bool turkish, bool mobile);
bool IsLive();                     // denetleniyor / indiriliyor (sayfa kendini yenilemeli)

// ---- platform kancalari (updater.cpp / Android) ----
namespace platform {
std::wstring RepoSetting(const std::wstring& fallback);       // depo ayari (ornek: sahip/depo)
void Cleanup();                                               // acilis temizligi
const wchar_t* AssetSuffix();                                 // ".exe" / ".apk"
bool ValidPackage(const std::string& body, std::wstring& err);
bool Install(const std::string& body, const std::wstring& name, std::wstring& err);
bool Restart();
} // namespace platform

} // namespace upd
} // namespace mer
