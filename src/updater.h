// merOS Shield - GitHub Releases ile guncelleme (Windows)
// Akis: Denetle -> (guncel | yeni surum var) -> Simdi guncelle (indir + SHA-256 dogrula) -> Yeniden baslat.
// Calisan exe yeniden adlandirilir (merOSShield.exe.old), yenisi yerine konur; eski dosya sonraki acilista silinir.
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
    double checkedAt = 0;      // GetTickCount64 (ms)
};

void Init();                       // acilista: eski .old dosyasini temizle, depo ayarini oku
Status Get();                      // anlik durum (is parcacigi guvenli)
void CheckAsync(bool quiet);       // arka planda denetle (quiet: hata durumunda Idle'a don)
void InstallAsync();               // yeni surumu indir, dogrula, yerine koy
bool Restart();                    // yeni exe'yi baslat (cagiran uygulamayi kapatir)
int CompareVersions(const std::wstring& a, const std::wstring& b);   // -1, 0, 1

} // namespace upd
} // namespace mer
